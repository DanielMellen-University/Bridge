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

## What each recipe shows

Run the setup block first, then the recipes in order: later ones reuse
the folders and state earlier ones created. Every recipe checks its own
result with `test` or `cmp`, so a silent run means the behavior matched.

| Recipe | Shows |
|---|---|
| Scan without changing files | A differing scan exits 1 and creates no state. |
| Preview a new destination | Preview does not create the destination. |
| Copy and update one way | Source wins on matching names, destination-only files stay. |
| Read a one-way deletion report | A source deletion is reported, not applied. |
| Exclude generated files | Ignore patterns and ignore files apply to both trees. |
| Copy ordinary file modes | Mode-only changes on supported POSIX builds. |
| Reconcile two folders | Two-way copies in both directions from a baseline. |
| Propagate a recorded deletion to private trash | Explicit `--delete` keeps a receipt and payload. |
| Keep both sides of a conflict | `--keep-conflicts` saves both versions, applies nothing else. |
| Record and undo a one-way sync | `--record-undo` makes one sync reversible, once. |
| Keep a later edit instead of forcing undo | Undo refuses when a folder moved on. |
| Undo an explicitly recorded two-way deletion | Undo restores the peer copy trash was holding. |
| View recent operations | The journal holds outcomes, not file contents. |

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

## Copy and update one way

One-way sync treats the source as authoritative for matching names, but
leaves destination-only files in place. It never copies back to the source.

```sh
left="$demo/one-way-left"
right="$demo/one-way-right"
mkdir "$left" "$right" "$left/empty"
printf '%s\n' 'incoming revision' > "$left/shared.txt"
printf '%s\n' 'previous destination' > "$right/shared.txt"
printf '%s\n' 'keep this' > "$right/local.txt"
"$BRIDGE" sync --preview "$left" "$right"
test "$(cat "$right/shared.txt")" = 'previous destination'
"$BRIDGE" sync "$left" "$right"
cmp "$left/shared.txt" "$right/shared.txt"
test -d "$right/empty"
test "$(cat "$right/local.txt")" = 'keep this'
test ! -e "$left/local.txt"
test -f "$right/.bridge/last-sync.txt"
```

## Read a one-way deletion report

Use the pair from the previous example. Removing a source file makes it a
reported deletion, not a request to delete the destination copy.

```sh
rm "$left/shared.txt"
"$BRIDGE" sync --preview "$left" "$right"
"$BRIDGE" sync "$left" "$right"
test "$(cat "$right/shared.txt")" = 'incoming revision'
```

The report identifies the source deletion. The destination remains intact.

## Exclude generated files

Quote globs so Bridge rather than the shell expands them. The same set of
rules applies to both trees.

```sh
left="$demo/ignore-left"
right="$demo/ignore-right"
rules="$demo/bridge.ignore"
mkdir "$left" "$right" "$left/cache"
printf '%s\n' 'cache/' > "$rules"
printf '%s\n' 'keep' > "$left/keep.txt"
printf '%s\n' 'skip' > "$left/cache/item"
printf '%s\n' 'discardable fixture' > "$left/skip.tmp"
"$BRIDGE" sync --preview --ignore-file "$rules" --ignore '*.tmp' "$left" "$right"
"$BRIDGE" sync --ignore-file "$rules" --ignore '*.tmp' "$left" "$right"
cmp "$left/keep.txt" "$right/keep.txt"
test ! -e "$right/cache"
test ! -e "$right/skip.tmp"
```

## Copy ordinary file modes (supported POSIX builds)

Run this example on a supported POSIX build, not a Windows runner. The
contents are already equal, so only the destination's ordinary mode changes.

```sh
left="$demo/modes-left"
right="$demo/modes-right"
mkdir "$left" "$right"
printf '%s\n' 'same bytes' > "$left/script.txt"
cp "$left/script.txt" "$right/script.txt"
chmod 0640 "$left/script.txt"
chmod 0600 "$right/script.txt"
expect_exit 1 "$BRIDGE" scan --permissions "$left" "$right"
"$BRIDGE" sync --preview --permissions "$left" "$right"
"$BRIDGE" sync --permissions "$left" "$right"
"$BRIDGE" scan --permissions "$left" "$right"
cmp "$left/script.txt" "$right/script.txt"
```

## Reconcile two folders

The remaining two-way examples need a build with a supported digest
provider. Both folders must already exist and must remain in the same order
on every invocation.

```sh
left="$demo/two-way-left"
right="$demo/two-way-right"
mkdir "$left" "$right"
printf '%s\n' 'left file' > "$left/from-left.txt"
printf '%s\n' 'right file' > "$right/from-right.txt"
"$BRIDGE" sync --two-way --preview "$left" "$right"
test ! -e "$right/.bridge"
"$BRIDGE" sync --two-way "$left" "$right"
cmp "$left/from-left.txt" "$right/from-left.txt"
cmp "$left/from-right.txt" "$right/from-right.txt"
printf '%s\n' 'right revision' > "$right/from-left.txt"
"$BRIDGE" sync --two-way "$left" "$right"
cmp "$left/from-left.txt" "$right/from-left.txt"
"$BRIDGE" scan "$left" "$right"
```

## Propagate a recorded deletion to private trash

Continue with the ordered pair above. Preview checks without moving the
surviving copy. The applied command saves its bytes and path before retiring
the live copy.

```sh
rm "$left/from-left.txt"
"$BRIDGE" sync --two-way --delete --preview "$left" "$right"
test -f "$right/from-left.txt"
test ! -e "$right/.bridge/log/trash"
"$BRIDGE" sync --two-way --delete "$left" "$right"
test ! -e "$right/from-left.txt"
set -- "$right"/.bridge/log/trash/*.payload
test "$#" -eq 1
test "$(cat "$1")" = 'right revision'
test -f "${1%.payload}.path"
```

The paired receipt and payload remain private in the folder where Bridge
retired the file. See [trash recovery](../README.md#recoverable-trash-for-explicit-two-way-deletions)
before attempting a manual restore.

## Keep both sides of a conflict

First establish a common version, then edit it differently on each side.
Preview and preservation both return 1 because the conflict remains
unresolved. Preservation does not apply the unrelated copy.

```sh
left="$demo/conflict-left"
right="$demo/conflict-right"
mkdir "$left" "$right"
printf '%s\n' 'common base' > "$left/shared.txt"
"$BRIDGE" sync --two-way "$left" "$right"
printf '%s\n' 'left edit' > "$left/shared.txt"
printf '%s\n' 'right edit' > "$right/shared.txt"
printf '%s\n' 'do not copy yet' > "$left/unrelated.txt"
expect_exit 1 "$BRIDGE" sync --two-way --keep-conflicts --preview "$left" "$right"
test ! -e "$right/.bridge/log/conflicts"
expect_exit 1 "$BRIDGE" sync --two-way --keep-conflicts "$left" "$right"
set -- "$right"/.bridge/log/conflicts/left-*.copy
cmp "$left/shared.txt" "$1"
set -- "$right"/.bridge/log/conflicts/right-*.copy
cmp "$right/shared.txt" "$1"
test ! -e "$right/unrelated.txt"
```

Review copies before choosing a shared result. Once both live versions
agree, a normal two-way preview can show the next plan.

## Record and undo a one-way sync

Create the destination first. A normal unrecorded sync is not reversible
with `undo`. After a recorded sync, preview before applying the inverse.

```sh
left="$demo/undo-left"
right="$demo/undo-right"
mkdir "$left" "$right"
printf '%s\n' 'incoming' > "$left/shared.txt"
printf '%s\n' 'original' > "$right/shared.txt"
printf '%s\n' 'new file' > "$left/new.txt"
"$BRIDGE" sync --record-undo "$left" "$right"
"$BRIDGE" undo --dry-run "$left" "$right"
test "$(cat "$right/shared.txt")" = 'incoming'
test -f "$right/new.txt"
"$BRIDGE" undo "$left" "$right"
test "$(cat "$right/shared.txt")" = 'original'
test ! -e "$right/new.txt"
test "$(cat "$left/shared.txt")" = 'incoming'
expect_exit 3 "$BRIDGE" undo "$left" "$right"
```

The second attempt refuses because the latest record has been used.

## Keep a later edit instead of forcing undo

An affected path edited after sync invalidates the inverse plan. The
example separately checks the exit status and the saved later bytes.

```sh
left="$demo/stale-undo-left"
right="$demo/stale-undo-right"
mkdir "$left" "$right"
printf '%s\n' 'forward bytes' > "$left/note.txt"
printf '%s\n' 'old bytes' > "$right/note.txt"
"$BRIDGE" sync --record-undo "$left" "$right"
printf '%s\n' 'keep my edit' > "$right/note.txt"
expect_exit 3 "$BRIDGE" undo --preview "$left" "$right"
expect_exit 3 "$BRIDGE" undo "$left" "$right"
test "$(cat "$right/note.txt")" = 'keep my edit'
```

Do not delete recovery metadata to force an inverse. Back up and reconcile
the live files by hand instead.

## Undo an explicitly recorded two-way deletion

Undo restores the surviving peer's pre-sync contents. It does not recreate
the copy the operator removed before starting that sync.

```sh
left="$demo/two-undo-left"
right="$demo/two-undo-right"
mkdir "$left" "$right"
printf '%s\n' 'restore this peer' > "$left/note.txt"
"$BRIDGE" sync --two-way "$left" "$right"
rm "$left/note.txt"
"$BRIDGE" sync --two-way --delete --record-undo "$left" "$right"
test ! -e "$right/note.txt"
"$BRIDGE" undo --preview "$left" "$right"
test ! -e "$right/note.txt"
"$BRIDGE" undo "$left" "$right"
test "$(cat "$right/note.txt")" = 'restore this peer'
test ! -e "$left/note.txt"
```

## View recent operations

The journal records confirmed operations, not copied contents. Paths in
the log can still be sensitive. This checks a journal produced by the
preceding synthetic undo.

```sh
"$BRIDGE" log --limit 1 "$right" > "$demo/latest.log"
grep -F 'mode undo' "$demo/latest.log"
grep -F 'outcome undone' "$demo/latest.log"
if grep -F 'restore this peer' "$demo/latest.log"; then
    printf '%s\n' 'The journal should not contain payload bytes.' >&2
    exit 1
fi
```

Preview and scan are not journaled. An interrupted run can finish some
writes before it has a chance to append a record.
