# Bridge examples

These recipes create their own temporary folders and use only short
synthetic files. Run the blocks in order in a POSIX shell, using a built
Bridge 1.0.0 binary. To use another binary, set `BRIDGE` to its absolute
path first. Do not substitute irreplaceable folders for the examples.

```sh
set -eu
BRIDGE=${BRIDGE:-"$PWD/build/bridge"}
test -x "$BRIDGE"
test "$("$BRIDGE" --version)" = 'bridge 1.0.0'
demo=$(mktemp -d "${TMPDIR:-/tmp}/bridge-demo.XXXXXXXX")
printf 'Synthetic fixtures: %s\n' "$demo"

expect_exit() {
    want=$1
    shift
    got=0
    "$@" || got=$?
    if [ "$got" -ne "$want" ]; then
        printf 'Expected exit %s, got %s\n' "$want" "$got" >&2
        return 1
    fi
}
```

These recipes leave their fixtures in the printed folder so you can inspect
the results. They do not edit an existing project or backup.
