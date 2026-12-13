# box

Box is the set-theoretic intersection of `{busy,toy}box`. A relaxed but
useful box. The Hebrew word for Noah's ark is *tevah* (תֵּבָה), a box or
chest. [Genesis 6:14](https://www.sefaria.org/Genesis.6.14?lang=bi)

Box is a Toybox fork from New World Shell for [ix](https://new-human-shell.org/ix/).
Build it from source and try the shell.

    make defconfig
    make
    ./box sh

The interactive prompt supports cursor editing and session history. Press
Ctrl-L to clear the screen and redraw the line you're editing.

The shell supports indexed and associative arrays and Bash-style completion
builtins. Here is a small completion you can type at the prompt.

    complete -W 'hello world' echo
    echo he<Tab>

Use `source` to load completion files and `complete -p` to inspect the
registrations. Completion scripts can also use `complete -F`, `COMP_WORDS`,
`COMP_CWORD`, and `COMPREPLY`. Box implements a subset of Bash, so a script
that relies on additional Bash features may need adapting.

On a glibc host, install the development package that provides `libcrypt`
for the default applets. ix builds Box with static musl.

The [upstream Toybox README](README) covers applet and build options.
See [AGENTS.md](AGENTS.md) for the upstream rebase and test commands.
