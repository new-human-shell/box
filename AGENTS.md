# Box

Keep Box a small, rebaseable Toybox fork. `master` tracks the New Human Shell
fork at `origin`. `upstream` fetches from `https://codeberg.org/landley/toybox.git`.
For a new clone, run `git remote add upstream https://codeberg.org/landley/toybox.git`
and `git remote set-url --push upstream DISABLED`.

To try an upstream update, run `git fetch upstream` and
`git switch -c update/toybox master && git rebase upstream/master`. Resolve
conflicts and test on that branch. Coordinate any published history rewrite.
ix pins a source revision in `logos`. Keep revisions used by ix reachable
from tags so they survive upstream rebases.

`make defconfig && make` gives you `./box`. Run `./box sh` on a tty and
`make test_sh` to exercise the shell. Keep the `toybox` invocation working
for compatibility. Put shared terminal code in `lib` and keep shell-only
code next to `toys/pending/sh.c`. Keep the shell usable with static musl
and verify changes with ix's TinyCC rebuild path.
