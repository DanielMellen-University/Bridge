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

## Scan without changing files

A differing scan exits 1. It does not create a last-sync record or a log.

```sh
left="$demo/scan-left"
right="$demo/scan-right"
mkdir "$left" "$right"
printf '%s\n' 'from left' > "$left/note.txt"
printf '%s\n' 'from right' > "$right/note.txt"
expect_exit 1 "$BRIDGE" scan "$left" "$right"
test ! -e "$left/.bridge"
test ! -e "$right/.bridge"
```

The report lists `changed` for `note.txt`. Use the exit status to distinguish
a difference (1) from an unreadable path (3).

## Preview a new destination

The destination does not have to exist for one-way preview. It is not
created by either spelling of the preview option.

```sh
left="$demo/preview-left"
right="$demo/preview-right"
mkdir "$left"
printf '%s\n' 'example only' > "$left/plan.txt"
"$BRIDGE" sync --preview "$left" "$right"
"$BRIDGE" sync --dry-run "$left" "$right"
test ! -e "$right"
```

Review the planned copies and updates before you drop the preview flag.
