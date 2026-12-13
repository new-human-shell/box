// Interactive command input. The tty is restored before the parser runs.

struct edit_line {
  char *text;
  size_t len, cursor, capacity;
};

static void edit_replace(struct edit_line *line, size_t start, size_t end,
  const char *text, size_t len)
{
  size_t size = line->len-(end-start)+len;

  if (size+2>line->capacity)
    line->text = xrealloc(line->text, line->capacity = size+64);
  memmove(line->text+start+len, line->text+end, line->len-end+1);
  if (len) memcpy(line->text+start, text, len);
  line->len = size;
  line->cursor = start+len;
}

static size_t edit_prev(char *text, size_t pos)
{
  while (pos && (text[--pos]&0xc0)==0x80);

  return pos;
}

static size_t edit_next(char *text, size_t pos)
{
  if (text[pos]) while ((text[++pos]&0xc0)==0x80);

  return pos;
}

static int edit_width(char *start, char *end)
{
  char saved = *end;
  int width;

  *end = 0;
  width = utf8len(start);
  *end = saved;

  return width;
}

static int edit_prompt_width(char *prompt)
{
  char *start = prompt;
  int width = 0;

  while (*prompt) {
    if (prompt[0]==27 && prompt[1]=='[') {
      width += edit_width(start, prompt);
      prompt += 2;
      while (*prompt && (*prompt<0x40 || *prompt>0x7e)) ++prompt;
      start = prompt += !!*prompt;
    } else ++prompt;
  }

  return width+utf8len(start);
}

static void edit_draw(struct edit_line *line, char *prompt, int prompt_width)
{
  unsigned cols = 80;
  char *cursor = line->text+line->cursor, *start = line->text;
  int room, width, right;

  terminal_size(&cols, 0);
  room = maxof(1, (int)cols-1-prompt_width%(int)cols);
  width = edit_width(start, cursor);
  while (width>room && start<cursor) {
    char *next = line->text+edit_next(line->text, start-line->text);

    width -= edit_width(start, next);
    start = next;
  }

  fprintf(stderr, "\r%s", prompt);
  right = crunch_str(&start, room, stderr, 0, crunch_escape)-width;
  fputs("\e[K", stderr);
  if (right>0) fprintf(stderr, "\e[%dD", right);
  fflush(stderr);
}

static void edit_remember(char *line)
{
  struct sh_arg *history = &TT.edit_history;

  if (!*line || strspn(line, " \t")==strlen(line)) return;
  if (history->c && !strcmp(line, history->v[history->c-1])) return;
  if (history->c==100) {
    free(history->v[0]);
    memmove(history->v, history->v+1, --history->c*sizeof(char *));
  }
  arg_add(history, xstrdup(line));
}

static char *edit_quote(char *word, size_t len, int quote, int finish,
  int noquote)
{
  char *text = xmalloc(4*len+3), *out = text;
  size_t i;

  for (i = 0; i<len; i++) {
    char c = word[i];

    if (!quote && noquote) *out++ = c;
    else if (quote=='\'' && c=='\'') out = stpcpy(out, "'\\''");
    else if (!quote && c=='\n') out = stpcpy(out, "'\n'");
    else {
      if ((quote=='"' && strchr("\"\\$`", c)) ||
          (!quote && strchr(" \t\r\\\"'`$&;|<>()*?[]{}#!", c))) *out++ = '\\';
      *out++ = c;
    }
  }
  if (finish) {
    if (quote) *out++ = quote;
    *out++ = ' ';
  }
  *out = 0;

  return text;
}

static void edit_complete(struct edit_line *line, int list)
{
  size_t start = line->cursor, len, common;
  int i, quote = 0;
  unsigned flags;
  struct sh_arg matches = sh_complete(line->text, line->cursor, &start,
                                      &flags, list);

  if (matches.c) {
    char *first = *matches.v, *text;
    int finish = matches.c==1 && !(flags&SH_COMPLETE_NOSPACE)
      && line->cursor==line->len;

    common = strlen(first);
    for (i = 1; i<matches.c; i++) {
      for (len = 0; len<common && first[len]==matches.v[i][len]; len++);
      common = len;
    }
    while ((first[common]&0xc0)==0x80) --common;
    if (start && (line->text[start-1]=='\'' || line->text[start-1]=='"'))
      quote = line->text[start-1];
    text = edit_quote(first, common, quote, finish, flags&SH_COMPLETE_NOQUOTE);
    len = strlen(text);

    if (len>line->cursor-start || matches.c==1)
      edit_replace(line, start, line->cursor, text, len);
    else if (list) {
      fputc('\n', stderr);
      for (i = 0; i<matches.c; i++) {
        char *name = matches.v[i];

        crunch_str(&name, INT_MAX, stderr, 0, crunch_escape);
        fputc('\n', stderr);
      }
    } else fputc('\a', stderr);
    free(text);
  } else fputc('\a', stderr);

  for (i = 0; i<matches.c; i++) free(matches.v[i]);
  free(matches.v);
}

// Return 0 to use the ordinary stdio path when editing is unavailable.
static int sh_read_line(char *prompt, char **result, int *interrupted)
{
  struct termios normal, editing;
  struct edit_line line = {0};
  struct sh_arg *history = &TT.edit_history;
  char keys[16] = {0}, ps[4097], *last, *draft = 0, *term = getvar("TERM");
  int key, len, prompt_width, index = history->c, tab = 0;

  if ((term && !strcmp(term, "dumb")) || !isatty(2) || tcgetattr(0, &normal))
    return 0;
  editing = normal;
  editing.c_lflag &= ~(ECHO|ICANON|IEXTEN|ISIG);
  editing.c_iflag &= ~(IXON|IXOFF);
  editing.c_cc[VMIN] = 1;
  editing.c_cc[VTIME] = 0;
  if (tcsetattr(0, TCSANOW, &editing)) return 0;

  line.text = xzalloc(line.capacity = 64);
  len = get_prompt(ps, sizeof(ps)-1, prompt);
  ps[minof(len, sizeof(ps)-1)] = 0;
  last = strrchr(ps, '\n');
  last = last ? last+1 : ps;
  if (last!=ps) fwrite(ps, last-ps, 1, stderr);
  prompt_width = edit_prompt_width(last);

  for (;;) {
    edit_draw(&line, last, prompt_width);
    key = scan_key(keys, -1);
    if (key!='\t') tab = 0;
    if (key==-1 || key=='\n' || key=='\r' || (key==4 && !line.len)) break;
    if (key==3) {
      fputs("^C", stderr);
      *interrupted = 1;
      if (TT.traps[SIGINT]) raise(SIGINT);
      break;
    }
    if (key==12) {
      fputs("\e[H\e[2J", stderr);
      if (last!=ps) fwrite(ps, last-ps, 1, stderr);
    } else if (key=='\t') {
      tcsetattr(0, TCSANOW, &normal);
      edit_complete(&line, tab);
      tcsetattr(0, TCSANOW, &editing);
      tab = 1;
    } else if (key==1 || key==256+KEY_HOME) line.cursor = 0;
    else if (key==5 || key==256+KEY_END) line.cursor = line.len;
    else if (key==2 || key==256+KEY_LEFT) line.cursor = edit_prev(line.text, line.cursor);
    else if (key==6 || key==256+KEY_RIGHT) line.cursor = edit_next(line.text, line.cursor);
    else if (key==8 || key==127)
      edit_replace(&line, edit_prev(line.text, line.cursor), line.cursor, 0, 0);
    else if (key==4 || key==256+KEY_DELETE)
      edit_replace(&line, line.cursor, edit_next(line.text, line.cursor), 0, 0);
    else if (key==11) edit_replace(&line, line.cursor, line.len, 0, 0);
    else if (key==21) edit_replace(&line, 0, line.cursor, 0, 0);
    else if (key==16 || key==14 || key==256+KEY_UP || key==256+KEY_DOWN) {
      int next = index+((key==16 || key==256+KEY_UP) ? -1 : 1);
      char *entry;

      if (next<0 || next>history->c) continue;
      if (index==history->c) {
        free(draft);
        draft = xstrdup(line.text);
      }
      entry = (index = next)==history->c ? draft : history->v[index];
      edit_replace(&line, 0, line.len, entry, strlen(entry));
    } else if (key>=32 && key<256) {
      char c = key;

      edit_replace(&line, line.cursor, line.cursor, &c, 1);
    }
  }

  tcsetattr(0, TCSANOW, &normal);
  free(draft);
  fputc('\n', stderr);
  *result = 0;
  if (*interrupted || (key<0 && !line.len) || key==4) free(line.text);
  else {
    edit_remember(line.text);
    line.text[line.len++] = '\n';
    line.text[line.len] = 0;
    *result = line.text;
  }

  return 1;
}
