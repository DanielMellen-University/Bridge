# Bridge

[![CI](https://github.com/DanielMellen-University/Bridge/actions/workflows/ci.yml/badge.svg)](https://github.com/DanielMellen-University/Bridge/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Bridge keeps two folders in step by comparing file contents, not dates.
Touching a file does not make it look changed, and a file copied with an
old timestamp does not look current. The default sync is one way: it
copies new and changed files from a source folder to a destination and
leaves destination-only files alone. Nothing is deleted unless you ask
for the explicit two-way delete mode, and even then the removed copy goes
to private trash first.

The interesting part is what Bridge refuses to guess. A preview shows the
exact plan before anything moves. Two-way sync compares both folders
against the last successful sync, so it can tell which side changed; if
both sides changed the same file, it stops instead of picking a winner.
You can keep both conflicting versions, record a sync so it can be undone
once, and read a private log of what each sync actually did.

Bridge is written in [Relic](https://github.com/DanielMellen-University/Relic),
a small programming language built from scratch in the same portfolio,
with a native C layer for the filesystem work that needs care: staged
atomic replacement, private state folders, trash, conflict copies, and
undo records. The commands are `scan` (list how two folders differ),
`sync` (copy one way, or reconcile both ways with `--two-way`), `undo`
(reverse the latest sync recorded with `--record-undo`), and `log` (show
the private sync journal). `sync --preview` prints the plan and changes
nothing.

## Demo

![Bridge demo: scan, preview, sync, and a destination-only file kept](docs/demo.gif)

Recorded from the real `bridge 1.0.0` binary on synthetic folders:
`scan` finds a changed file, a new file, and a destination-only file;
`sync --preview` shows the plan without touching anything; `sync`
copies and updates, and leaves `keep.txt` alone. The exact commands,
output, and exit codes are in
[docs/demo-transcript.txt](docs/demo-transcript.txt), and the
[guided examples](docs/EXAMPLES.md) reproduce every mode step by step.

## Contents

- [Demo](#demo)
- [What it does](#what-it-does)
- [Quick start](#quick-start)
- [Architecture](#architecture)
- [Try Bridge safely](#try-bridge-safely)
- [Which mode should I use?](#which-mode-should-i-use)
- [Command reference](#command-reference)
- [Scan, sync, and preview](#scan-two-folders)
- [The last-sync record](#the-last-sync-record)
- [Ignore rules](#ignore-files-and-folders)
- [Permissions](#sync-ordinary-file-permissions)
- [Interrupted syncs](#resume-an-interrupted-sync)
- [The sync log](#review-the-sync-log)
- [Two-way sync](#two-way-sync), [conflicts](#preserve-two-way-conflicts-without-resolving-them), [trash](#recoverable-trash-for-explicit-two-way-deletions), and [undo](#undo-the-last-recorded-sync)
- [Exit codes](#exit-codes)
- [Safety model](#safety-model)
- [Limits](#limits)
- [Development](#development)
- [Troubleshooting](#troubleshooting)
- [Guided examples](docs/EXAMPLES.md)

## What it does

| Task | Command | Notes |
|---|---|---|
| See how two folders differ | `bridge scan LEFT RIGHT` | Read-only. Compares bytes, lists `left-only`, `right-only`, `changed`, and `type-changed` paths. |
| Copy updates one way | `bridge sync SOURCE DEST` | Copies new and changed files. Destination-only files stay. A missing destination is created. |
| Check before copying | `bridge sync --preview SOURCE DEST` | Prints the same plan a sync would run, then stops. `--dry-run` means the same. |
| Reconcile both directions | `bridge sync --two-way LEFT RIGHT` | Uses the last successful sync as the baseline. Divergent edits stop the sync. |
| Keep both sides of a conflict | `bridge sync --two-way --keep-conflicts LEFT RIGHT` | Saves labelled copies of both versions and applies nothing else. |
| Propagate deletions | `bridge sync --two-way --delete LEFT RIGHT` | Only recorded deletions move, and the surviving copy goes to private trash with a receipt. |
| Reverse one recorded sync | `bridge undo SOURCE DEST` | Only for a sync run with `--record-undo`, and only while both folders still match its result. |
| Review past syncs | `bridge log DEST` | Newest journal entries first. The log holds paths and outcomes, not file contents. |
| Skip generated files | `--ignore PATTERN`, `--ignore-file FILE` | Same rules on both sides. No ignore file is loaded implicitly. |
| Copy file permissions | `--permissions` | Opt-in, ordinary read/write/execute bits, supported POSIX builds. |

Defaults are conservative on purpose: one-way sync never deletes,
two-way sync never resolves a conflict for you, and every destructive
step is a separate flag you have to type.

## Quick start

You need CMake 3.20 or newer, a C compiler (GCC, Clang, or MSVC), and
Git. On Linux, install the OpenSSL development headers and libcrypto if
you want two-way sync; without them one-way sync still builds and
two-way sync refuses to run. Windows uses its system cryptographic
provider. See [limits](#limits) before choosing a platform.

```sh
git clone https://github.com/DanielMellen-University/Bridge.git
cd Bridge
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./build/bridge --version
```

By default CMake fetches [Relic](https://github.com/DanielMellen-University/Relic)
at the commit pinned in [CMakeLists.txt](CMakeLists.txt), so the first
configure needs network access. The version check prints `bridge 1.0.0`.
On Windows with Visual Studio the binary is `build\Release\bridge.exe`;
run it as `& .\build\Release\bridge.exe --version` in PowerShell.

Then try a preview on two disposable folders before pointing Bridge at
anything you care about:

```sh
mkdir -p demo-left demo-right
printf 'hello\n' > demo-left/note.txt
./build/bridge sync --preview demo-left demo-right
./build/bridge sync demo-left demo-right
./build/bridge scan demo-left demo-right
```

The preview lists a `copy` line for `note.txt` and changes nothing. The sync copies
the file and writes its last-sync record under `demo-right/.bridge/`.
The scan then prints `no differences`.

For a network-free configure, point CMake at an existing checkout of Relic
at the pinned commit, `c0759ada29ecb3720e6f0d2469b5c3791b15d02a`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DRELIC_SOURCE_DIR=/path/to/Relic
```


## Architecture

Most of Bridge is Relic code in `src/`: it scans both trees, compares
them, builds a plan, and prints the report. The parts that touch the
filesystem in ways Relic cannot express safely (staged atomic
replacement, private state folders, digest checks, trash, conflict
copies, undo records) are a native C layer in the same folder, linked
into the one `bridge` binary. [DESIGN.md](DESIGN.md) goes into the
details and the recovery boundaries.

```mermaid
flowchart TD
    CLI["src/main.relic<br/>commands, exit codes"] --> SCAN["src/scan.relic + src/ignore.relic<br/>walk both trees, apply ignore rules"]
    SCAN --> CMP["src/compare.relic<br/>pair paths, compare bytes"]
    CMP --> PLAN["src/plan.relic<br/>turn differences into actions"]
    PLAN --> REPORT["src/report.relic<br/>scan lines, preview plan, summaries"]
    PLAN --> APPLY["src/apply.relic<br/>run the one-way plan"]
    CLI --> TW["src/two_way*.relic<br/>baseline, conflicts, trash, verify"]
    CLI --> UNDO["src/undo_*.relic<br/>record and reverse one sync"]
    APPLY --> NATIVE["native C layer<br/>atomic staging, private state, journal"]
    TW --> NATIVE
    UNDO --> NATIVE
    NATIVE --> STATE["DEST/.bridge/<br/>last-sync record, log, trash,<br/>conflict copies, undo data"]
    RECORD["src/record.relic<br/>last-sync fingerprints and labels"] --> PLAN
    STATE --> RECORD
```

Preview and sync share the same plan: preview prints it and stops,
sync applies it. That is why the preview can be trusted to show what a
sync would do, as long as neither folder changes in between.

## Try Bridge safely

Start with the [guided examples](docs/EXAMPLES.md), which create disposable
folders and demonstrate preview, one-way and two-way sync, conflict
preservation and undo. For your own folders, keep a separate backup and
preview first. One-way sync can replace a different destination file
with the source bytes. It is not equivalent to maintaining a versioned
backup or a read-only mirror.

Use the same pair and order for stateful operations. If changing to a
different source, start with a fresh destination or preserve the previous
pair and its state separately. Do not treat a one-way history as a complete
two-way baseline.

## Which mode should I use?

| Situation | Use | Why |
|---|---|---|
| You only want to know what differs | `scan` | Read-only, creates no state in either folder. |
| One folder is the source of truth | `sync SOURCE DEST` | Copies updates in, leaves destination-only files, never deletes. |
| You want to see the plan first | `sync --preview` | Same plan as sync, no writes, works when the destination does not exist yet. |
| Both folders get edited | `sync --two-way LEFT RIGHT` | The last successful sync says which side changed. Both sides changing one file stops the sync. |
| A two-way conflict needs both versions kept | `sync --two-way --keep-conflicts` | Saves labelled copies, chooses no winner, applies nothing else. |
| Deletions should spread, but recoverably | `sync --two-way --delete` | Only deletions Bridge recorded move, into private trash with a receipt. |
| A sync might need reversing | `sync --record-undo`, then `undo` | Records recovery data up front. Undo refuses if the folders moved on since. |
| Generated files should not travel | `--ignore` / `--ignore-file` | Excludes paths on both sides before anything is compared or copied. |

## Command reference

| Command | Options and effect |
|---|---|
| `scan LEFT RIGHT` | Read-only comparison. Accepts `--permissions`, repeated `--ignore PATTERN` and repeated `--ignore-file FILE` before the folders. |
| `sync SOURCE DEST` | Copy and update one way. Accepts the same ignore and permission options as scan; `--preview` or `--dry-run` prints the plan only. |
| `sync --two-way LEFT RIGHT` | Reconcile a fixed pair using the previous successful baseline. Content-only; accepts ignore options and preview. Opt in to either `--delete` or `--keep-conflicts`, not both. |
| `sync --record-undo SOURCE DEST` | Retain recovery for an applied content-only sync into an existing destination. Can be combined with `--two-way` and its optional `--delete`, but not `--permissions` or `--keep-conflicts`. |
| `undo SOURCE DEST` | Reverse the latest recorded sync for the same ordered pair. `--preview` or `--dry-run` lists the inverse without applying it. |
| `log DEST` | Show the newest 20 private journal entries. `--limit COUNT` (1 to 100) comes before the folder. |
| `--help`, `-h`, `help` | Print command help. No command also prints help. |
| `--version`, `version` | Print the binary version. |

Quote paths with spaces in your shell. Put all options before the folder
names and use `--` before a folder beginning with a dash.

## Scan two folders

```sh
bridge scan LEFT RIGHT
```

Each line is one path that differs:

| Status | Meaning |
|---|---|
| `left-only` | the path is only in LEFT |
| `right-only` | the path is only in RIGHT |
| `changed` | a file on both sides with different bytes |
| `type-changed` | a file on one side and a folder on the other |

Folders end in `/`. A folder that is only on one side is listed together with everything inside it. Paths are relative to the folder given and use `/` on every system. Lines are sorted by path, byte by byte. The last line counts the differences.

```
$ bridge scan photos photos-backup
changed       2026/trip.jpg
left-only     2026/new/
left-only     2026/new/a.jpg
right-only    old/scan.png
4 differences: 2 only in left, 1 only in right, 1 changed, 0 type changed
```

When the folders match it prints `no differences`.

## Sync one way

```sh
bridge sync SOURCE DEST
```

Copies every file that is only in SOURCE, and every file whose bytes differ, into DEST. New folders are made, including empty ones. Files that are only in DEST are left alone, and nothing in SOURCE is changed. If DEST does not exist it is created, with any missing parent folders.

Each line is one change:

```
$ bridge sync photos photos-backup
mkdir         2026/new/
copy          2026/new/a.jpg
update        2026/trip.jpg
synced: 1 copied, 1 updated, 1 folder created
```

When DEST already has everything, it prints `nothing to copy`. Running sync again after a successful sync changes nothing. Add `--preview` to see the plan first, as described below. Each successful sync also writes a last-sync record in DEST, described below.

If a path is a file on one side and a folder on the other, sync reports each such conflict, copies nothing and exits 1. If a path cannot be read, sync stops before writing anything and exits 3. If a file cannot be written to DEST, the other changes still run, the files that failed are listed and sync exits 3.

## Preview a sync

```sh
bridge sync --preview SOURCE DEST
```

Preview prints the same `mkdir`, `copy` and `update` lines a sync would print, then a summary of what would happen. Nothing is created, copied or changed, including when DEST does not exist yet; preview says the dest folder would be created and leaves it missing. `--dry-run` means the same as `--preview`.

```
$ bridge sync --preview photos photos-backup
mkdir         2026/new/
copy          2026/new/a.jpg
update        2026/trip.jpg
preview: 1 to copy, 1 to update, 1 folder to create (nothing changed)
```

A path that is a file on one side and a folder on the other is shown as a `conflict` line, the summary says the preview stopped, and preview exits 1. A path that cannot be read exits 3, as with sync.

## The last-sync record

After each successful sync, Bridge stores a record of what every path looked like on both sides in `DEST/.bridge/last-sync.txt`. The `.bridge` folder at the top of either folder is reserved for Bridge state, case variants included: it is never scanned, compared or copied, so do not keep your own files there. A `.bridge` folder deeper in the tree is ordinary data. This one-way record belongs to DEST and assumes the same SOURCE and DEST
pair each time. Use a fresh destination when switching sources. If you
must reuse DEST, back up the destination and preserve this one-way record
outside the sync roots first. With no sync running, set aside only that
record to start a new one-way baseline. Do not reset the two-way record,
journal, or recovery data using this procedure.

The next sync compares both folders against the record and labels each path that moved:

| Label | Meaning |
|---|---|
| `new-left` / `new-right` | the path appeared on that side since the last sync |
| `changed-left` / `changed-right` | only that side's contents changed |
| `changed-both` | both sides changed, including a deletion against a change |
| `deleted-left` / `deleted-right` | the path was deleted on that side |
| `deleted-both` | the path was deleted on both sides |

Labels ride along on the plan lines, and a labelled path with no action gets its own line:

```
$ bridge sync photos photos-backup
update        2026/trip.jpg (changed-left)
copy          old/scan.png (deleted-right)
deleted-left  notes.txt
new-right     scratch.txt
synced: 1 copied, 1 updated, 0 folders created
```

For the one-way default, the labels are detection only: SOURCE still wins. A file deleted in SOURCE is reported as `deleted-left` and its DEST copy is left alone, and it stays known as a dest-only file instead of looking new on later syncs. A file deleted in DEST is reported as `deleted-right` and restored from SOURCE, never mistaken for a new source file. A DEST edit is reported as `changed-right` or `changed-both` and then overwritten. The separate two-way mode can keep conflicting versions and uses private trash only with explicit `--delete`.

The first sync into a dest has no record to compare against, so it says `first sync: no last-sync record, so deletions cannot be detected yet` and writes the record at the end. Preview shows the same labels and the same first-sync note, and never writes the record. If the one-way record is damaged, sync and preview stop with exit 3 and
change nothing. Save a private copy of `DEST/.bridge/last-sync.txt` outside
the roots before setting the damaged record aside. The next one-way sync
will no longer compare against the old baseline. A sync that stops on a conflict or a failed write does not update the record, so the next sync still compares against the last successful baseline. Ignore rules apply to the record too: ignored paths are not recorded, and a recorded path that later rules skip is dropped rather than reported as deleted.

## Ignore files and folders

Put one or more ignore options **before** the two folders. Quote wildcard
patterns in shells that expand them. The same rules apply to both folders.

```sh
bridge scan --ignore '*.tmp' --ignore cache/ LEFT RIGHT
bridge sync --ignore-file bridge.ignore --ignore '/private/**' SOURCE DEST
```

An ignore file contains one pattern per line. Blank lines and lines starting
with `#` are ignored, and surrounding whitespace is stripped. CRLF and LF
line endings both work. A missing or unreadable file stops the command before
any changes. No ignore file is loaded implicitly.

- A bare name or pattern such as `cache` or `*.tmp` matches at any depth.
- A slash-containing pattern such as `docs/*.tmp` matches from the root.
  `/cache` matches only a root entry; a final slash is optional.
- `*` matches any number of characters in one name; `?` matches one.
  A whole `**` component matches zero or more folders, so
  `logs/**/*.log` includes both `logs/run.log` and `logs/a/run.log`.
- A matching directory and everything under it are skipped. If a path
  is a directory on one side and a file on the other, the same path rule
  skips both. Rules are case-sensitive; use either slash in a pattern.
  Rules only exclude; there is no negation. Paths are matched by their
  listed name, not by the target of a symbolic link.
- Options accumulate. Put patterns beginning with a dash in an ignore
  file, and prefix dash-leading ignore filenames with `./`. If a folder
  name starts with a dash, put `--` after the ignore options and before
  the two folders.

Ignored paths are not compared, copied or changed. Existing destination
files at those paths are left alone. With ignore rules active, sync and
preview stop before writing if a planned new destination path already
resolves on disk, such as through case-insensitive lookup. See
[Design](DESIGN.md#ignore-rules) for how the walk enforces this.

## Sync ordinary file permissions

Normal scan and sync compare/copy file contents, not permissions. Before the
folder names, add `--permissions` to include regular-file permissions:

```sh
bridge scan --permissions LEFT RIGHT
bridge sync --preview --permissions SOURCE DEST
bridge sync --permissions SOURCE DEST
```

On supported POSIX platforms this compares and copies only the nine
read/write/execute bits. A mode-only change leaves the bytes alone, and a
new or updated file receives the source's ordinary mode. The preview
shows whether bytes would be copied and the planned destination mode
(e.g. `0750 -> 0640`) without writing or creating anything. Ignore rules
work the same way and are applied before path inspection.

Bridge does not copy directory permissions, ownership, ACLs or special mode
bits. The permission-aware walk refuses symlinks that were not ignored.
Bridge refuses protected destination files instead of overwriting another
link or broadening access to the old bytes. A content update applies its
mode to the complete staged replacement, not to the old file. Windows
explains that ordinary POSIX modes are unsupported and keeps syncing file
contents when it can safely preserve the destination's access controls.

## Resume an interrupted sync

Run the same `bridge sync SOURCE DEST` command again, with the same ignore
and permission options. Bridge compares the live folders and skips work
that already landed. It writes each replacement beside its target, flushes
the bytes, then publishes it as one same-volume filesystem operation. An
interruption can leave some complete new files and some old ones, but never
a half-written file at its final name. A new name is never replaced if it
was occupied after planning. Bridge does not roll back completed copies.

The last-sync record is replaced only when all actions finish and the
resulting folders are checked. If a run stops early, the older record still
works; a retry can finish the data phase or refresh just the record. A
staged payload may remain under a reserved `.bridge-stage-` directory or
file with a 16-hex-digit suffix. Bridge never scans or copies names of that
form, or removes stale staging that might belong to another run. After
confirming no sync is active, you may remove abandoned staging yourself.
Preview never creates staging or state files.

Use one sync writer per destination and avoid editing either tree while it
runs. This is per-file process-interruption safety on a filesystem supporting
atomic renames, not a multi-file transaction, arbitrary shared-filesystem
race protection or a power-loss recovery guarantee. Link, reparse-point,
unsupported access-control or filesystem cases can fail safely rather than
using the old direct-write path. On Linux supported destination `user.*`
extended attributes are retained; other observed extended metadata must
match or the replacement is refused. Windows stages bytes with an
owner-only ACL, verifies the complete file's final owner, group and DACL
before it publishes, and refuses unsupported attributes, extended metadata
and named streams on the old file. It is not a general file-metadata backup.
A failure confirming directory durability after a record rename reports the
uncertainty, not that the old record necessarily remains. macOS behavior
has not been verified; its adapter refuses extended ACLs or unknown ACL status.

## Review the sync log

```sh
bridge log DEST
bridge log --limit 5 DEST
```

The log shows the newest 20 entries by default (1 to 100 with `--limit`).
Entries contain UTC time, the folder names you supplied, the effective
content-only or permission-aware mode, an outcome, and the paths and kinds
of actions Bridge knows finished. They do not contain file contents,
fingerprints, credentials or the process environment. Paths can reveal
sensitive names. Keep the log private and review it before sharing.

Every completed non-preview sync appends an immutable entry under
`DEST/.bridge/log`, including a successful no-op. Controlled failures
after apply can record an incomplete attempt with only the known completed
changes, or indicate that the baseline update failed or its durability is
uncertain. Preview, scan, and preflight rejections do not append. A process
that is abruptly terminated may have completed writes before it could append,
so the journal is **not a complete or tamper-evident audit**. A later retry
records only what the retry did; it never invents events for the stopped run.

The location and entries are checked for private access and redirects are
refused. Log display does not create files. Unsafe, damaged, oversized, or
partial entries in the selected view stop display without printing unverified
text. Log fields escape control and non-ASCII bytes, so a path cannot insert
terminal commands or fake another line. The view is also bounded by an
entry-size, directory-scan and combined output limit. Reduce `--limit` for
a large view or archive old entries when no sync is running. Bridge never
prunes or rewrites their history. Clock ties use the entry name as a
tiebreaker, and the system clock can move backward.

If an otherwise completed sync cannot append or confirm durability of its
log, Bridge reports this separately and exits 3; this does not undo copied
files or the baseline. Writing the log therefore requires access to its
private folder even when there is no data to copy.

## Two-way sync

Two-way sync is opt-in. Both folders must already exist, must not overlap or
use linked paths, and must be supplied in the same order each time.

```sh
bridge sync --two-way --preview left right
bridge sync --two-way left right
bridge sync --two-way --delete --preview left right
bridge sync --two-way --delete left right
bridge log right
```

The first run copies new paths in either direction without guessing which of
two different existing versions should win. On later runs, Bridge copies a
change to the side that still matches their last successful sync. If both
sides changed differently, Bridge reports the conflict and changes neither.
Resolve the differences yourself and preview again. A previous one-way record
is not enough to decide a conflict or deletion: reconcile any differing paths
that record tracked before adopting the two-way baseline.

Only `--two-way --delete` propagates recorded deletions. An unchanged
counterpart is moved out of the live tree only after Bridge verifies its
recoverable contents and original path in private trash. An empty directory
also gets a path receipt. Bridge refuses deletion against edited, excluded,
or unsafe paths. Preview first and keep a backup if needed; plain one-way
sync remains copy/update-only, and one-way `--delete` is not supported.
Ignore patterns apply to both roots. Two-way sync is content-only:
`--permissions` remains available for one-way sync and scan.

The pair-bound last-success record and directional operation entries live
under the right folder's private `.bridge/log/`. The default one-way sync
still uses its previous record. Preview does not create metadata. New copies
use atomic staging and prior bytes are checked before replacing existing
files. A failed or interrupted operation may have completed some individual
actions; Bridge advances the baseline only after it verifies both trees.
Do not run overlapping sync processes or edit the roots while Bridge applies
a plan. A blocked restoration can retain the displaced object in a private
`.bridge-stage-*` folder for manual recovery instead of discarding it.

Two-way sync uses the Windows system digest provider or OpenSSL's Crypto
library on supported POSIX builds. Without a provider, one-way sync remains
available and two-way sync fails closed. Each file snapshot is limited to
64 MiB, and path count, depth, record size, and journal actions are bounded.

## Preserve two-way conflicts without resolving them

When two previously synchronized folders disagree about a file, first review
what would be kept:

```sh
bridge sync --two-way --keep-conflicts --preview left right
bridge sync --two-way --keep-conflicts left right
bridge log right
```

This opt-in mode saves separate byte-exact copies with `left-` and `right-`
labels under the right folder's private `.bridge/log/conflicts/` directory.
The output shows the original path and archive filename. A conflicting edit
and deletion keep only the surviving edit; the deleted path stays missing.
Copying conflicts does not choose a winner, advance the last-success record,
or apply unrelated copies or deletions. An unresolved conflict still exits
with status 1, even when preservation succeeds. This option cannot be combined
with `--delete`.

A first run without an established two-way baseline and incompatible objects
such as a file versus a folder are reported, not copied or resolved. Without
the flag, conflicts stop normal sync as before. An existing immutable copy is
reused only after its bytes and private file identity are checked; a different
or unsafe existing object blocks preservation. A retry after interruption can
reuse a verified complete copy and write its missing counterpart. Do not edit
the selected folders or archive directory while Bridge is in progress.
The usual file-size limits apply, and one invocation can add at most 1 GiB of
new conflict copies. No archive is deleted for you; keep copies until manual
resolution or move them to an appropriate backup.

## Recoverable trash for explicit two-way deletions

With `bridge sync --two-way --delete LEFT RIGHT`, a file Bridge would otherwise
remove is saved under `.bridge/log/trash/` in the folder where it still existed.
The command prints the relative path of its recovery receipt. Keep the two
files with the same attempt name together:

- `*.path` is a text receipt with the file kind, original relative path, byte
  length and SHA-256 digest. A path byte outside printable ASCII, or a literal
  backslash, appears as `\xHH` so control characters cannot forge a field.
- `*.payload` contains the original file bytes. An empty-directory receipt
  has `kind dir` and no payload.

To recover manually, locate the receipt, check the path and digest, and copy
the paired payload to a safe name without overwriting another file. An empty
directory can be recreated manually. Bridge does not automatically restore,
purge or reuse entries. Repeated deletions get different attempt names, even
when the path and bytes repeat. An interrupted attempt can leave a protected
partial or complete entry; a retry uses a new name. Inspect both the live
folders and the receipt/payload pair if an attempt is interrupted. Do not edit
or move the roots or the private trash while a sync is in progress. This is
per-file recovery, not a whole-sync transaction or a power-loss guarantee.
Up to 1 GiB of new recoverable contents can be planned in one invocation.

## Undo the last recorded sync

Undo is explicit in both directions. Add `--record-undo` to the sync you may
want to reverse, then run `undo` with the same two folders in the same order:

```sh
bridge sync --record-undo SOURCE DEST
bridge sync --two-way --delete --record-undo LEFT RIGHT
bridge undo --preview SOURCE DEST
bridge undo SOURCE DEST
```

Recording keeps protected copies of overwritten bytes and the previous
last-sync record under the right folder's private `.bridge/log/undo/`
directory, bound to that ordered pair of folders. Preview lists the inverse
actions and writes nothing. Undo restores overwritten files, restores files
and folders a recorded two-way deletion moved to private trash, moves files
and folders the sync created into private trash instead of discarding them,
and restores the previous last-sync record (or removes it when the recorded
sync was the first). The recovery copies are retained, and the undo is
written to the sync log.

Only the latest recorded sync can be undone, and only while both folders
still match its verified result. Undo refuses with exit 3 when there is
nothing recorded to undo, when a later unrecorded sync has superseded the
recorded one, when any affected path or its peer changed after the sync,
when a folder the sync created now holds other files, or when the protected
recovery data is damaged or unsafe. A refused undo changes nothing. Syncs
run without `--record-undo` cannot be undone. Recording is content-only, so
it cannot be combined with `--permissions` or `--keep-conflicts`, and the
destination folder must already exist. Keep a backup as well: this reverses
one recorded sync, it is not a general history or a power-loss guarantee.

## State files

Everything Bridge remembers lives under a top-level `.bridge/` folder:
in the destination for one-way sync, and in the right-hand folder for
two-way sync, except trash, which is kept in the folder where the
deleted file still existed. A top-level `.bridge` folder in either root
is reserved and never scanned or copied. A nested `.bridge` folder
deeper in the tree is ordinary data.

| Path | What it holds |
|---|---|
| `.bridge/last-sync.txt` | One-way record: what every path looked like at the last successful sync. |
| `.bridge/log/` | Private journal entries, one immutable file per recorded operation. |
| `.bridge/log/two-way-last-sync.txt` | Two-way baseline, bound to the original ordered pair. |
| `.bridge/log/conflicts/` | Labelled `left-` and `right-` copies kept by `--keep-conflicts`. |
| `.bridge/log/trash/` | Receipt and payload pairs for explicit two-way deletions. |
| `.bridge/log/undo/` | Protected recovery data for the latest `--record-undo` sync. |

Treat the whole folder as private. It can contain sensitive file names
and saved bytes, and deleting pieces of it removes the recovery those
pieces exist for. Back it up with the folders it belongs to if the recovery
matters, and never edit it while a sync is running.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | the folders are the same, sync or undo finished, or help or version was printed |
| 1 | scan found differences, or sync/preview stopped on a conflict or unsafe destination |
| 2 | wrong command or arguments |
| 3 | a folder is missing or not a folder, a path could not be read, sync, undo, the last-sync record, or the sync log encountered an error or undo was refused |

Errors go to standard error. When a path cannot be read, scan stops with exit 3 and prints no list.

Use `--` before a folder name that starts with `-`:

```sh
bridge scan -- -left -right
```

`bridge --help` and `bridge --version` print help and the version.

## Safety model

Bridge is built to stop rather than guess:

- **Preview first.** `sync --preview` prints the plan and writes
  nothing, not even state. Scan is read-only too.
- **No deletes by default.** One-way sync leaves destination-only files
  alone and reports source deletions instead of acting on them.
  Deletions only spread in explicit `--two-way --delete` mode, and the
  surviving copy is kept in private trash with a receipt.
- **Conflicts stop the sync.** If both sides changed the same file
  since the last successful sync, two-way sync changes neither copy.
  `--keep-conflicts` saves both versions without choosing a winner.
- **Each file lands whole.** Replacements are staged beside the target
  and published as one filesystem operation, so an interrupted sync
  leaves complete old or new files, not half-written ones. Completed
  copies are not rolled back; running the same command again finishes
  the job.
- **State stays private.** Records, journal entries, trash, conflict
  copies, and undo data live under the destination's `.bridge/` folder
  with restricted access. They can contain sensitive file names and
  saved bytes, so do not share or casually delete them.
- **Undo checks before it reverses.** A recorded sync can be undone
  once, and only while both folders still match its verified result.
  A later edit makes undo refuse instead of overwriting your work.

None of this makes Bridge a backup. It keeps two folders the same; it
does not keep old versions, and a bad edit synced both ways is still a
bad edit in both places. Keep a separate backup of anything you cannot
recreate.

## Limits

Bridge is a folder sync tool, not a backup, not a version history, and
not a live watcher. It runs when you run it, compares bytes, and copies.
Old versions survive only where a mode explicitly keeps them: conflict
copies, trash payloads, and undo records. If both folders are lost, or a
bad edit is synced everywhere, Bridge has nothing older to offer.

- In content-only mode, symbolic links are followed. A link to a folder is scanned as that folder. A broken link stops the scan with exit 3.
- Modification times are not compared. Ordinary file permissions are compared only with --permissions on supported builds. Directory permissions, ownership, and ACLs are not copied.
- Every file is read whole to compare it, and sync reads every file on both sides to fingerprint it for the last-sync record. Very large files cost memory and time on every run.
- Two-way sync bounds each file snapshot at 64 MiB, and one invocation adds at most 1 GiB of new conflict copies or recoverable trash contents. Path count, depth, and record size are bounded too.
- A top-level `.bridge` folder in either folder is reserved for Bridge state and is skipped.
- One writer at a time: do not run overlapping syncs on the same pair, and do not edit either folder while a sync is applying its plan.
- Recovery is per file, not a whole-sync transaction and not a power-loss guarantee. An interrupted sync can leave some files updated and some not; rerun the same command to finish.

On Linux and Windows, the release verification uses native builds. On
other platforms, do not infer support for private state, atomic replacement
or permissions from a successful compile; filesystem capabilities also
matter. In particular, two-way sync requires an available system/provider
digest and refuses if it cannot validate its baseline.

One-way and two-way state have different purposes:
`.bridge/last-sync.txt` is the one-way comparison record;
`.bridge/log/two-way-last-sync.txt` binds two-way sync to the original
ordered pair. The private log, conflict copies, trash and undo records
may contain sensitive names or saved bytes. Do not put those directories
in shared release files or casually clear them while a sync is active.

## Development

Build and test the way CI does:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```

CI runs that build and the full CTest suite on Ubuntu and Windows for
every push and pull request. The suite covers the command line end to
end (`tests/check.cmake` and the `*_cli.cmake` scripts), the Relic
modules on their own (ignore rules, last-sync record, two-way plan,
trash plan, undo plan), and the native C layer (atomic staging, log
codec and records, conflict vault, trash, and undo storage). Interrupt
tests stop syncs partway and check that a rerun finishes cleanly.

Relic is pinned to one commit in [CMakeLists.txt](CMakeLists.txt).
CMake fetches it, or you can point `-DRELIC_SOURCE_DIR` at an existing
checkout of that commit for a network-free configure. Changing the pin
is a deliberate step: Bridge relies on the pinned Relic ABI for its
native bindings.

## Troubleshooting

| Symptom | What it means | What to do |
|---|---|---|
| `scan` exits 1 | The folders differ. This is a normal result, not a failure. | Read the list, or preview a sync to see the plan. |
| `sync` exits 1 with `conflict` lines | A path is a file on one side and a folder on the other, or two-way sync found divergent edits. Nothing was copied. | Resolve the path by hand, or use `--two-way --keep-conflicts` to save both versions first. |
| Exit 3, a path could not be read | A folder is missing, a link is broken, or a file is unreadable. Bridge stops rather than print a partial list. | Fix the path or permissions, then rerun. |
| Exit 3, the last-sync record is damaged | Bridge will not guess a baseline. | Save a private copy of `DEST/.bridge/last-sync.txt` outside the sync roots, set the damaged record aside, and sync again. The next sync has no old baseline to compare against. |
| Two-way sync refuses to run | The build has no digest provider, or the folders overlap, are linked, or are not in the recorded order. | On Linux install the OpenSSL development headers and rebuild. Keep the same folder order every time. |
| `--permissions` does nothing on Windows | Ordinary POSIX modes are unsupported there. Content sync still runs when access controls can be preserved. | Use a supported POSIX build for mode sync. |
| `undo` exits 3 | Nothing was recorded, the record was already used, or a folder changed after the recorded sync. | Undo refuses rather than overwrite newer work. Reconcile by hand; do not delete recovery data to force it. |
| `log` stops instead of printing | An entry in view is damaged, oversized, or not private enough to trust. | Bridge prints no unverified text. Archive old entries only when no sync is running, and keep the log private. |
| A sync was interrupted | Some complete files may have landed; the baseline only advances after verification. | Run the same command again with the same options. |

## More

- [Guided examples](docs/EXAMPLES.md) run every mode on disposable
  folders and check the results as they go.
- [DESIGN.md](DESIGN.md) explains the internals and recovery boundaries.
- [CHANGELOG.md](CHANGELOG.md) summarizes what changed in 1.0.0.
- [Release preparation](docs/RELEASING.md) describes building and
  checking the native release archives.
- [BACKLOG.md](BACKLOG.md) lists the planned work.
- [Relic](https://github.com/DanielMellen-University/Relic) is the
  language Bridge is written in.

## License

MIT, see [LICENSE](LICENSE).
