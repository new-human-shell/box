/* Programmable completion, included in the shell's variable and function scope. */

#include <glob.h>

static const char completion_breaks[] = " \t\n\"'@><=;|&(:";
static const char completion_values[] = "FCGWXPSV";
static const char completion_shortcuts[] = "abcdefgjksuv";
enum { C_FN, C_CMD, C_GLOB, C_WORDS, C_FILTER, C_PREFIX, C_SUFFIX, C_VAR };

static const char *const completion_actions[] = {
  "alias", "arrayvar", "builtin", "command", "directory", "export",
  "file", "function", "group", "job", "keyword", "running", "service", "signal",
  "stopped", "user", "variable"
};
enum {
  C_ALIAS, C_ARRAYVAR, C_BUILTIN, C_COMMAND, C_DIRECTORY, C_EXPORT,
  C_FILE, C_FUNCTION, C_GROUP, C_JOB, C_KEYWORD, C_RUNNING, C_SERVICE, C_SIGNAL,
  C_STOPPED, C_USER, C_VARIABLE
};

static const char *const completion_options[] = {
  "bashdefault", "default", "dirnames", "filenames", "noquote",
  "nosort", "nospace", "plusdirs"
};
enum {
  C_BASHDEFAULT = 1, C_DEFAULT = 2, C_DIRNAMES = 4, C_FILENAMES = 8,
  C_NOQUOTE = 16, C_NOSORT = 32, C_NOSPACE = 64, C_PLUSDIRS = 128
};

struct comp_rules {
  unsigned actions, options, clear_options;
  char *value[sizeof(completion_values)-1];
};

struct sh_compspec {
  struct sh_compspec *next;
  struct comp_rules rules;
  char *name;
};

static int completion_index(const char *const *list, int len, char *name)
{
  int i;

  for (i = 0; i<len; i++) if (!strcmp(name, list[i])) return i;

  return -1;
}

static char **completion_parse(char **arg, struct comp_rules *rules,
  char *builtin, char **special, int *mode)
{
  char *word, *s, *value, *opt;
  int action, neg;

  while ((word = *arg) && (*word=='-' || *word=='+') && word[1]) {
    arg++;
    if (!strcmp(word, "--")) break;
    neg = *word=='+';
    for (s = word+1; *s; s++) {
      int c = *s;

      if (neg && (strcmp(builtin, "compopt") || c!='o')) goto bad;
      if (strchr("DEI", c) && strcmp(builtin, "compgen")) {
        if (!*special || c<(*special)[1])
          *special = c=='D' ? "-D" : c=='E' ? "-E" : "-I";
      } else if ((c=='p' || c=='r') && !strcmp(builtin, "complete")) {
        if (*mode && *mode!=c) goto bad;
        *mode = c;
      } else if ((opt = strchr(completion_shortcuts, c)) &&
                 strcmp(builtin, "compopt")) {
        // A shortcut uses the first action with that initial.
        for (action = 0; completion_actions[action][0]!=c; action++);
        rules->actions |= 1U<<action;
      } else {
        opt = strchr(completion_values, c);
        if (c!='o' && (!strcmp(builtin, "compopt") || (!opt && c!='A')))
          goto bad;
        if (c=='V' && strcmp(builtin, "compgen")) goto bad;
        if (!(value = s[1] ? s+1 : *arg++)) goto bad;
        if (opt) rules->value[opt-completion_values] = value;
        else if (c=='A') {
          action = completion_index(completion_actions,
                                    ARRAY_LEN(completion_actions), value);
          if (action<0) goto bad;
          rules->actions |= 1U<<action;
        } else {
          action = completion_index(completion_options,
                                    ARRAY_LEN(completion_options), value);
          if (action<0) goto bad;
          if (neg) {
            rules->options &= ~(1U<<action);
            rules->clear_options |= 1U<<action;
          } else {
            rules->options |= 1U<<action;
            rules->clear_options &= ~(1U<<action);
          }
        }
        break;
      }
    }
  }

  return arg;

bad:
  error_msg("invalid completion option: %s", word);
  return 0;
}

static void completion_free_rules(struct comp_rules *rules)
{
  int i;

  for (i = 0; i<ARRAY_LEN(rules->value); i++) free(rules->value[i]);
}

static struct comp_rules completion_copy_rules(struct comp_rules *rules)
{
  struct comp_rules copy = *rules;
  int i;

  for (i = 0; i<ARRAY_LEN(rules->value); i++)
    if (rules->value[i]) copy.value[i] = xstrdup(rules->value[i]);

  return copy;
}

static struct sh_compspec **completion_find(char *name)
{
  struct sh_compspec **spec;

  for (spec = &TT.completions; *spec; spec = &(*spec)->next)
    if (!strcmp(name, (*spec)->name)) break;

  return spec;
}

static void completion_remove(struct sh_compspec **spec)
{
  struct sh_compspec *old = *spec;

  *spec = old->next;
  completion_free_rules(&old->rules);
  free(old->name);
  free(old);
}

static void completion_save(char *name, struct comp_rules *rules)
{
  struct sh_compspec **spec = completion_find(name);

  if (!*spec) {
    *spec = xzalloc(sizeof(**spec));
    (*spec)->name = xstrdup(name);
  } else completion_free_rules(&(*spec)->rules);

  (*spec)->rules = completion_copy_rules(rules);
}

// Single-quote a reusable shell word.
static char *completion_quote(char *word)
{
  char *p = word, *out, *q;
  size_t len = strlen(word)+3;

  for (; *p; p++) if (*p=='\'') len += 3;
  q = out = xmalloc(len);
  *q++ = '\'';
  for (p = word; *p; p++) {
    if (*p=='\'') q = stpcpy(q, "'\\''");
    else *q++ = *p;
  }
  *q++ = '\'';
  *q = 0;

  return out;
}

static void completion_print(struct sh_compspec *spec)
{
  int i;
  char *s;

  printf("complete");
  if (spec->name[0]=='-') printf(" %s", spec->name);
  for (i = 0; i<ARRAY_LEN(completion_options); i++)
    if (spec->rules.options&(1U<<i)) printf(" -o %s", completion_options[i]);
  for (i = 0; i<ARRAY_LEN(completion_actions); i++)
    if (spec->rules.actions&(1U<<i)) printf(" -A %s", completion_actions[i]);
  for (i = 0; i<ARRAY_LEN(spec->rules.value); i++)
    if (spec->rules.value[i]) {
      printf(" -%c %s", completion_values[i],
             s = completion_quote(spec->rules.value[i]));
      free(s);
    }
  if (spec->name[0]!='-') {
    printf(" -- %s", s = completion_quote(spec->name));
    free(s);
  }
  xputc('\n');
}

void complete_main(void)
{
  struct comp_rules rules = {0};
  struct sh_compspec **spec, *item;
  char *special = 0, **names, *name;
  int mode = 0;

  names = completion_parse(toys.optargs, &rules, "complete", &special, &mode);
  if (!names) return;
  if (!mode && !rules.options && !rules.actions) {
    int i;

    for (i = 0; i<ARRAY_LEN(rules.value) && !rules.value[i]; i++);
    if (i==ARRAY_LEN(rules.value)) mode = 'p';
  }
  if (!*names && !special) {
    if (mode=='r') while (TT.completions) completion_remove(&TT.completions);
    else if (mode=='p')
      for (item = TT.completions; item; item = item->next)
        completion_print(item);
    else error_msg("missing command name");

    return;
  }

  do {
    if ((name = special)) special = 0;
    else name = *names++;
    spec = completion_find(name);

    if (!mode) completion_save(name, &rules);
    else if (!*spec) error_msg("%s: no completion specification", name);
    else if (mode=='r') completion_remove(spec);
    else completion_print(*spec);
  } while (*names && !(name[0]=='-' && strchr("DEI", name[1]) && !name[2]));
}

void compopt_main(void)
{
  char *special = 0, **names, *name;
  int unused = 0;
  struct comp_rules rules = {0};

  names = completion_parse(toys.optargs, &rules, "compopt", &special, &unused);
  if (!names) return;

  do {
    unsigned *options = TT.completion_options;
    int i;

    if ((name = special)) special = 0;
    else if (*names) name = *names++;
    if (name) {
      struct sh_compspec *spec = *completion_find(name);

      if (!spec) {
        error_msg("%s: no completion specification", name);
        continue;
      }
      options = &spec->rules.options;
    }
    if (!options) return error_msg("not in a completion function");

    if (rules.options || rules.clear_options)
      *options = (*options | rules.options) & ~rules.clear_options;
    else {
      printf("compopt");
      for (i = 0; i<ARRAY_LEN(completion_options); i++)
        printf(" %co %s", (*options&(1U<<i)) ? '-' : '+',
               completion_options[i]);
      if (name) printf(" %s", name);
      xputc('\n');
    }
  } while (*names && !(name[0]=='-' && strchr("DEI", name[1]) && !name[2]));
}

struct comp_input {
  struct sh_arg words;
  char *line, *current, *previous;
  size_t cursor;
  int cword, list;
};

static void completion_free_args(struct sh_arg *arg)
{
  while (arg->c) free(arg->v[--arg->c]);
  free(arg->v);
  arg->v = 0;
}

static void completion_add(struct sh_arg *matches, char *s, size_t len,
  char *prefix)
{
  int i;
  size_t plen = prefix ? strlen(prefix) : 0;

  if (plen>len || (plen && strncmp(s, prefix, plen))) return;
  for (i = 0; i<matches->c; i++)
    if (!strncmp(matches->v[i], s, len) && !matches->v[i][len]) return;

  arg_add(matches, xstrndup(s, len));
}

// Quote removal for a partly typed word. Completion never expands it.
static char *completion_unquote(char *word)
{
  char *end, *out = xmalloc(strlen(word)+1);
  int quote = 0;

  for (end = out; *word; word++) {
    if (*word=='\\' && quote!='\'' && word[1] &&
        (!quote || strchr("\"\\$", word[1]))) *end++ = *++word;
    else if (quote && *word==quote) quote = 0;
    else if (!quote && (*word=='\'' || *word=='"')) quote = *word;
    else *end++ = *word;
  }
  *end = 0;

  return out;
}

static void completion_paths(struct sh_arg *matches, char *prefix,
  char *directory, int dirs, int executable, int slash)
{
  char *base = directory, *split, *name, *suffix;
  int len = 0;
  DIR *dir;
  struct dirent *entry;
  struct stat st;

  if (!base) {
    split = strrchr(prefix, '/');
    len = split ? split-prefix+1 : 0;
    base = len ? xstrndup(prefix, len) : xstrdup(".");
    if (*base=='~' && base[1]=='/' && (name = getvar("HOME"))) {
      suffix = xmprintf("%s/%s", name, base+2);
      free(base);
      base = suffix;
    }
  }
  if ((dir = opendir(*base ? base : "."))) {
    while ((entry = readdir(dir))) {
      name = entry->d_name;
      if (strncmp(name, prefix+len, strlen(prefix+len))) continue;
      if (*name=='.' && prefix[len]!='.') continue;
      if (fstatat(dirfd(dir), name, &st, 0)) {
        if (dirs || executable) continue;
        st.st_mode = 0;
      }
      if (dirs && !S_ISDIR(st.st_mode)) continue;
      if (executable && (!S_ISREG(st.st_mode) ||
          faccessat(dirfd(dir), name, X_OK, 0))) continue;
      suffix = xmprintf("%.*s%s%s", len, prefix, name,
                        slash && S_ISDIR(st.st_mode) ? "/" : "");
      completion_add(matches, suffix, strlen(suffix), 0);
      free(suffix);
    }
    closedir(dir);
  }
  if (!directory) free(base);
}

#undef NEWTOY
#undef OLDTOY
#define NEWTOY(name, opts, flags) +1
#define OLDTOY(name, oldname, flags) +1
enum { completion_toy_count = 0
#include "generated/newtoys.h"
};
#undef NEWTOY
#undef OLDTOY

static void completion_action(struct sh_arg *matches, unsigned action,
  char *prefix, int interactive)
{
  char *s, *path, *next;
  long i;
  struct sh_vars **variables;
  struct passwd *pw;
  struct group *gr;
  struct servent *service;

  switch (action) {
    case C_COMMAND:
      if (strchr(prefix, '/')) {
        completion_paths(matches, prefix, 0, 0, 1, 0);
        break;
      }
      if ((s = getvar("PATH"))) {
        path = xstrdup(s);
        s = path;
        while ((next = strsep(&s, ":")))
          completion_paths(matches, prefix, next, 0, 1, 0);
        free(path);
      }
      completion_action(matches, C_ALIAS, prefix, interactive);
      completion_action(matches, C_FUNCTION, prefix, interactive);
      completion_action(matches, C_KEYWORD, prefix, interactive);
      // FALLTHROUGH
    case C_BUILTIN:
      for (i = 1; i<completion_toy_count; i++) {
        s = toy_list[i].name;
        if (*s!='-' && (action==C_COMMAND || toy_list[i].flags&TOYFLAG_NOFORK))
          completion_add(matches, s, strlen(s), prefix);
      }
      break;
    case C_ALIAS:
      for (i = 0; i<TT.alias.c; i++) {
        s = TT.alias.v[i];
        completion_add(matches, s, strcspn(s, "="), prefix);
      }
      break;
    case C_FUNCTION:
      for (i = 0; i<TT.funcslen; i++) {
        s = TT.functions[i]->name;
        completion_add(matches, s, strlen(s), prefix);
      }
      break;
    case C_KEYWORD:
      for (s = (char *)keywords; *s; s += strlen(s)+1)
        completion_add(matches, s, strlen(s), prefix);
      break;
    case C_ARRAYVAR:
    case C_EXPORT:
    case C_VARIABLE:
      variables = visible_vars(action==C_EXPORT);
      if (!variables) break;
      for (i = 0; variables[i]; i++) {
        if (action==C_ARRAYVAR && !(variables[i]->flags&(VAR_ARRAY|VAR_DICT)))
          continue;
        if (variables[i]->flags&VAR_WHITEOUT) continue;
        s = variables[i]->str;
        completion_add(matches, s, varend(s)-s, prefix);
      }
      free(variables);
      break;
    case C_DIRECTORY:
    case C_FILE:
      completion_paths(matches, prefix, 0, action==C_DIRECTORY, 0,
                       interactive);
      break;
    case C_USER:
      setpwent();
      while ((pw = getpwent()))
        completion_add(matches, pw->pw_name, strlen(pw->pw_name), prefix);
      endpwent();
      break;
    case C_GROUP:
      setgrent();
      while ((gr = getgrent()))
        completion_add(matches, gr->gr_name, strlen(gr->gr_name), prefix);
      endgrent();
      break;
    case C_SERVICE:
      setservent(1);
      while ((service = getservent()))
        completion_add(matches, service->s_name, strlen(service->s_name),
                       prefix);
      endservent();
      break;
    case C_SIGNAL:
      for (i = 1; i<NSIG; i++)
        if ((s = num_to_sig(i))) {
          char *name = xmprintf("SIG%s", s);

          completion_add(matches, name, strlen(name), prefix);
          free(name);
        }
      break;
    case C_JOB:
    case C_RUNNING:
    case C_STOPPED:
      for (i = 0; i<TT.jobs.c; i++) {
        struct sh_process *pp = (void *)TT.jobs.v[i];

        // The job list currently tracks background commands only.
        if (action==C_STOPPED) continue;
        s = xmprintf("%%%d", pp->job);
        completion_add(matches, s, strlen(s), prefix);
        free(s);
      }
      break;
  }
}

static int completion_store_array(char *name, struct sh_fcall *frame,
  struct sh_arg *items)
{
  struct sh_vars *var = array_var(name, frame, VAR_ARRAY);
  int i;
  char index[32];

  if (!var) return 1;
  array_clear(var);
  for (i = 0; i<items->c; i++) {
    snprintf(index, sizeof(index), "%d", i);
    if (array_set(var, index, items->v[i], 0)) return 1;
  }

  return 0;
}

static void completion_export(struct comp_input *input,
  struct sh_fcall *frame, int env)
{
  char *s = getvar("COMP_WORDBREAKS");
  unsigned flags = env ? VAR_EXPORT : 0;

  // The callback can update these without changing any pre-existing variables.
  addvar(xmprintf("COMP_LINE=%s", input->line), frame)->flags = flags;
  addvar(xmprintf("COMP_POINT=%zu", input->cursor), frame)->flags = flags;
  addvar(xmprintf("COMP_KEY=9"), frame)->flags = flags;
  addvar(xmprintf("COMP_TYPE=%d", input->list ? '?' : '\t'), frame)->flags = flags;
  if (!env) {
    addvar(xmprintf("COMP_WORDBREAKS=%s", s ? s : completion_breaks), frame);
    addvar(xmprintf("COMP_CWORD=%d", input->cword), frame);
    completion_store_array("COMP_WORDS", frame, &input->words);
  }
}

static int completion_call_function(struct sh_arg *matches, char *name,
  struct comp_input *input, unsigned *options)
{
  char *argv[4] = {input->words.c ? *input->words.v : "",
                  input->current, input->previous, 0};
  struct sh_fcall *parent, *scope, *call;
  struct sh_vars *reply;
  struct sh_arg values = {0};
  struct arg_list *delete = 0;
  struct sh_function *function = 0;
  unsigned *old_options = TT.completion_options;
  int rc, i;

  for (i = 0; i<TT.funcslen; i++)
    if (!strcmp(TT.functions[i]->name, name)) {
      function = TT.functions[i];
      break;
    }
  if (!function) {
    error_msg("%s: completion function not found", name);

    return 1;
  }

  parent = TT.ff;
  scope = add_fcall();
  scope->completion_scope = 1;
  if (input->line) completion_export(input, scope, 0);
  completion_store_array("COMPREPLY", scope, &values);
  call = add_fcall();
  (call->function = function)->refcount++;
  call->arg = (struct sh_arg){.v = argv, .c = 3};
  // The function's head is a sentinel normally skipped by run_command().
  call->pl = function->pipeline->next;
  TT.completion_options = options;
  run_script_until(scope);
  rc = toys.exitval;
  TT.completion_options = old_options;
  while (TT.ff!=scope && TT.ff!=parent) end_fcall();
  if (TT.ff==scope) {
    if ((reply = findvar("COMPREPLY", 0))) {
      if (reply->flags&(VAR_ARRAY|VAR_DICT)) {
        array_collect(reply, &values, 0, &delete);
        for (i = 0; i<values.c; i++)
          completion_add(matches, values.v[i], strlen(values.v[i]), 0);
        llist_traverse(delete, llist_free_arg);
      } else if (*getvar("COMPREPLY"))
        completion_add(matches, getvar("COMPREPLY"), strlen(getvar("COMPREPLY")),
                       0);
    }
    end_fcall();
  }

  return rc;
}

static void completion_call_command(struct sh_arg *matches, char *command,
  struct comp_input *input)
{
  int pipes[2], *redirect = 0, pid;
  char *argv[3] = {input->words.c ? *input->words.v : "",
                  input->current, input->previous}, *q[3], *line = 0, *s;
  FILE *fp;
  size_t cap = 0;
  ssize_t len;

  q[0] = completion_quote(argv[0]);
  q[1] = completion_quote(argv[1]);
  q[2] = completion_quote(argv[2]);
  s = xmprintf("%s %s %s %s\n", command, q[0], q[1], q[2]);
  free(q[0]);
  free(q[1]);
  free(q[2]);

  if (!pipe(pipes)) {
    fcntl(pipes[0], F_SETFD, FD_CLOEXEC);
    if (!save_redirect(&redirect, pipes[1], 1)) {
      close(pipes[1]);
      if (input->line) completion_export(input, add_fcall(), 1);
      pid = run_subshell(s, strlen(s));
      if (input->line) end_fcall();
      unredirect(&redirect);
      fp = xfdopen(pipes[0], "r");
      while ((len = getline(&line, &cap, fp))>0) {
        if (line[len-1]=='\n') len--;
        completion_add(matches, line, len, 0);
      }
      free(line);
      fclose(fp);
      if (pid>0) xwaitpid(pid);
    } else {
      close(pipes[0]);
      close(pipes[1]);
    }
  }
  free(s);
}

static void completion_wordlist(struct sh_arg *matches, char *list, char *prefix)
{
  char *copy = xstrdup(list), *word = copy, *end;
  struct sh_arg words = {0};
  struct arg_list *delete = 0;
  int i;

  for (; *word; word = end) {
    while (isspace((unsigned char)*word)) word++;
    if (!*word || !(end = parse_word(word, 0)) || end==(void *)1) break;

    if (end==word) end++;
    if (expand_arg(&words, push_arg(&delete, xstrndup(word, end-word)),
                   NO_PATH, &delete)) break;
  }
  for (i = 0; i<words.c; i++)
    completion_add(matches, words.v[i], strlen(words.v[i]), prefix);
  free(words.v);
  llist_traverse(delete, llist_free_arg);
}

static void completion_filter(struct sh_arg *matches, struct comp_rules *rules,
  char *typed)
{
  char *filter = rules->value[C_FILTER], *pattern = 0, *p, *q, *s;
  char *prefix = rules->value[C_PREFIX] ? : "",
       *suffix = rules->value[C_SUFFIX] ? : "";
  int i, keep = 0;
  size_t size;

  if (filter) {
    keep = *filter=='!';
    filter += keep;
    size = strlen(filter)+1;
    for (p = filter; *p; p++)
      if (*p=='\\' && p[1]) p++;
      else if (*p=='&') size += strlen(typed);
    q = pattern = xmalloc(size);
    for (p = filter; *p; p++) {
      if (*p=='\\' && p[1]) {
        *q++ = *p++;
        *q++ = *p;
      } else if (*p=='&') q = stpcpy(q, typed);
      else *q++ = *p;
    }
    *q = 0;
  }

  for (i = 0; i<matches->c;) {
    s = matches->v[i];
    if (pattern && (!fnmatch(pattern, s, 0))!=keep) {
      free(s);
      memmove(matches->v+i, matches->v+i+1,
              (matches->c-- -i)*sizeof(*matches->v));
      continue;
    }
    if (*prefix || *suffix) {
      matches->v[i] = xmprintf("%s%s%s", prefix, s, suffix);
      free(s);
    }
    i++;
  }
  free(pattern);
}

static int completion_generate(struct sh_arg *matches, struct comp_rules *rules,
  struct comp_input *input)
{
  char *typed = input->line ? completion_unquote(input->current)
                            : xstrdup(input->current);
  int i, rc = 0, interactive = !!input->line && dashi();
  glob_t paths = {0};

  for (i = 0; i<ARRAY_LEN(completion_actions); i++)
    if (rules->actions&(1U<<i))
      completion_action(matches, i, typed, interactive);
  if (rules->actions&((1U<<C_DIRECTORY)|(1U<<C_FILE)|(1U<<C_COMMAND)))
    rules->options |= C_FILENAMES;

  if (rules->value[C_GLOB]) {
    if (!glob(rules->value[C_GLOB], 0, 0, &paths))
      for (i = 0; i<paths.gl_pathc; i++)
        completion_add(matches, paths.gl_pathv[i], strlen(paths.gl_pathv[i]), 0);
    globfree(&paths);
  }

  if (rules->value[C_WORDS])
    completion_wordlist(matches, rules->value[C_WORDS], typed);
  if (rules->value[C_FN])
    rc = completion_call_function(matches, rules->value[C_FN], input,
                                  &rules->options);
  if (rules->value[C_CMD])
    completion_call_command(matches, rules->value[C_CMD], input);
  completion_filter(matches, rules, typed);

  if ((rules->options&C_PLUSDIRS) ||
      (!matches->c && (rules->options&C_DIRNAMES))) {
    completion_action(matches, C_DIRECTORY, typed, interactive);
    rules->options |= C_FILENAMES;
  }
  if (!matches->c && rules->options&(C_BASHDEFAULT|C_DEFAULT)) {
    completion_action(matches, C_FILE, typed, interactive);
    rules->options |= C_FILENAMES;
  }

  if (interactive && (rules->options&C_FILENAMES)) {
    struct stat st;

    for (i = 0; i<matches->c; i++) {
      char *name = matches->v[i];
      size_t len = strlen(name);

      if (len && name[len-1]!='/' && !stat(name, &st) && S_ISDIR(st.st_mode)) {
        matches->v[i] = xmprintf("%s/", name);
        free(name);
      }
    }
  }
  if (interactive && !(rules->options&C_NOSORT) && matches->c>1)
    qsort(matches->v, matches->c, sizeof(*matches->v), qstrcmp);

  free(typed);

  return rc;
}

void compgen_main(void)
{
  struct sh_arg matches = {0};
  struct comp_rules rules = {0};
  struct comp_input input = {.previous = ""};
  char *special = 0, **words;
  int unused = 0, i;

  words = completion_parse(toys.optargs, &rules, "compgen", &special, &unused);
  if (!words) return;
  if (*words && words[1]) return error_msg("too many arguments");
  input.current = *words ? : "";
  completion_generate(&matches, &rules, &input);

  toys.exitval = !matches.c;
  if (rules.value[C_VAR])
    toys.exitval |= completion_store_array(rules.value[C_VAR], 0, &matches);
  else for (i = 0; i<matches.c; i++) puts(matches.v[i]);
  completion_free_args(&matches);
}

// Find the simple command containing the cursor, keeping the quoting of $COMP_WORDS.
static void completion_input(struct comp_input *input, size_t *start)
{
  size_t i = 0, end, offset = 0, len = strlen(input->line);
  char *line = input->line, *breaks = getvar("COMP_WORDBREAKS");
  size_t cursor = input->cursor;
  int quote, broken, c;

  if (!breaks) breaks = (char *)completion_breaks;
  input->cword = -1;
  while (i<len) {
    c = line[i];
    if (strchr(";|&()", c)) {
      if (i>=cursor) break;
      completion_free_args(&input->words);
      input->cword = -1;
      free(input->current);
      input->current = 0;
      for (++i; isspace((unsigned char)line[i]) && i<cursor; i++);
      offset = i;
      continue;
    }
    if (isspace((unsigned char)c)) {
      i++;
      continue;
    }
    if (i>cursor && input->cword<0) {
      input->cword = input->words.c;
      *start = cursor;
      arg_add(&input->words, xstrdup(""));
    }
    broken = strchr(breaks, c) && c!='\'' && c!='"';
    quote = 0;
    if (broken) end = i+1;
    else for (end = i; end<len; end++) {
      c = (unsigned char)line[end];
      if (c=='\\' && quote!='\'' && line[end+1]) end++;
      else if (quote && c==quote) quote = 0;
      else if (!quote && (c=='\'' || c=='"')) quote = c;
      else if (!quote && (isspace(c) || strchr(breaks, c) ||
                          strchr(";|&()", c))) break;
    }

    if (input->cword<0 && cursor>=i && cursor<=end) {
      size_t begin = broken ? cursor : i;

      if (!broken && quote && begin<cursor && line[begin]==quote) begin++;
      input->cword = input->words.c;
      input->current = xstrndup(line+begin, cursor-begin);
      *start = begin;
    }

    arg_add(&input->words, xstrndup(line+i, end-i));
    i = end;
  }
  if (input->cword<0) {
    input->cword = input->words.c;
    *start = cursor;
    arg_add(&input->words, xstrdup(""));
  }
  if (!input->current) input->current = xstrdup("");
  input->previous = input->cword ? input->words.v[input->cword-1] : "";
  input->line += offset;
  input->cursor -= offset;
}

static struct sh_compspec *completion_spec_for(struct comp_input *input)
{
  struct sh_compspec *spec = 0;
  char *command, *s;

  if (!input->cword)
    return *completion_find(*input->current ? "-I" : "-E");

  command = completion_unquote(*input->words.v);
  spec = *completion_find(command);
  if (!spec && (s = strrchr(command, '/'))) spec = *completion_find(s+1);
  free(command);

  return spec ? : *completion_find("-D");
}

// The editor owns the returned vector and each candidate. Replace start..cursor.
static struct sh_arg sh_complete(char *line, size_t cursor, size_t *start,
  unsigned *flags, int list)
{
  struct comp_input input = {.line = line, .cursor = cursor, .list = list};
  struct sh_compspec *spec;
  struct comp_rules rules;
  struct sh_arg matches = {0};
  int status = toys.exitval, attempt, rc, specified;

  completion_input(&input, start);
  for (attempt = 0; attempt<2; attempt++) {
    spec = completion_spec_for(&input);
    specified = !!spec;
    if (spec) rules = completion_copy_rules(&spec->rules);
    else {
      rules = (struct comp_rules){0};
      rules.actions = 1U<<(input.cword ? C_FILE : C_COMMAND);
    }

    rc = completion_generate(&matches, &rules, &input);
    *flags = 0;
    if (rules.options&C_NOSPACE) *flags |= SH_COMPLETE_NOSPACE;
    if ((rules.options&C_NOQUOTE) ||
        (specified && !(rules.options&C_FILENAMES)))
      *flags |= SH_COMPLETE_NOQUOTE;
    completion_free_rules(&rules);
    if (rc!=124 || attempt) break;
    completion_free_args(&matches);
  }
  if (matches.c==1) {
    char *name = *matches.v;
    size_t len = strlen(name);

    if (len && name[len-1]=='/') *flags |= SH_COMPLETE_NOSPACE;
  }
  completion_free_args(&input.words);
  free(input.current);
  toys.exitval = status;

  return matches;
}
