# Design

## Goal

Bridge keeps two folders the same. It copies changes one way by default and records each sync. Explicit two-way mode can preserve conflicts and move recorded deletions into private trash. A sync recorded with `--record-undo` can be reversed by `undo` while both folders still match its verified result. The operation journal describes confirmed changes. This note starts with scan and one-way sync before describing their optional extensions.

## Layout

| File | Role |
|---|---|
| `src/main.relic` | command line, exit codes, error messages |
| `src/scan.relic` | root checks and the tree walk |
| `src/ignore.relic` | ignore-file reading and relative path matching |
| `src/compare.relic` | pairs paths from both trees and decides each status |
| `src/report.relic` | output lines and the summaries, including preview |
| `src/plan.relic` | turns a comparison into a list of sync actions |
| `src/apply.relic` | carries out a sync plan |
| `src/record.relic` | the last-sync record: fingerprint, format, classification |
| `src/journal.relic` | builds operation journal entries from confirmed actions |
| `src/two_way*.relic` | two-way baseline, planning, conflict copies, trash, verification |
| `src/undo_*.relic` | undo manifest, protected images, inverse plan, restore |
| `src/permissions.relic` | opt-in ordinary permission comparison and planning |
| `src/atomic*.c`, `src/*_host.c` | native layer: staged atomic replacement, private folders, host bindings |
| `src/log_*.c` | journal entry names, codec, append, and clock |
| `src/conflict_vault.c`, `src/trash_*.c`, `src/undo_*.c` | native storage for conflict copies, trash receipts, undo data |
| `src/two_way_digest.c` | platform digest provider for two-way decisions, no weak fallback |
| `tests/check.cmake` | runs `bridge` and checks stdout, stderr and exit code |
| `tests/last_sync.relic` | native checks of the fingerprint, record format and classification |

The build uses Relic's CMake support (`relic_add_program`). Relic is pinned to commit `c0759ada29ecb3720e6f0d2469b5c3791b15d02a`, fetched by CMake, or taken from `-DRELIC_SOURCE_DIR`.

## Component boundaries

The Relic modules decide; the native C layer touches the disk in the
ways that need operating system guarantees. Scanning, comparing,
planning, classification, and reporting are pure decisions over the two
trees and the recorded baseline, which is why preview and sync can
share one plan: preview prints it, sync hands it to the apply step.
Anything that must not follow a symlink, must publish a file atomically,
must keep a folder private, or must check a digest goes through the
native layer instead of being approximated in Relic.

State belongs to the destination. The one-way record, the journal, the
two-way baseline, conflict copies, trash, and undo data all live under
`DEST/.bridge/`, bound to the ordered pair that created them. A record
from one pair is never treated as a baseline for another, and preview
and scan create none of it.

## Scanning

Each root is checked first: it must exist, be a folder and be listable. Trailing slashes are removed from the root, except for a root such as `/` or `C:/`.

The walk lists each folder and visits every name. Each relative path is stored with its kind (`file` or `dir`) and, for files, its size in bytes. Folders are stored too, so an empty folder on one side is reported. Relative paths always use `/`.

A top-level `.bridge` folder in either root, in any letter case, is reserved for Bridge state and is never scanned, compared or copied. A nested folder with that name is ordinary user data.

A name that is listed but does not exist afterwards is a broken link or a path removed during the scan. It goes into the error list, as does a folder that cannot be listed or a file whose size cannot be read.

## Ignore rules

The CLI compiles exclusions once and supplies the same list to both tree
walks. Rules are evaluated on a child's relative path before querying its
kind or size. The walker does not descend into an ignored folder. Because the
same paths are omitted from both scan maps, none are paired for content
comparison or included in the copy plan; false type conflicts are avoided.
The last-sync record follows the same selection: ignored paths are not
recorded, a recorded path that later rules skip is dropped from the
record instead of reading as a deletion, and it classifies as new if a
later sync stops ignoring it.

Before sync or preview proceeds with active rules, it checks new files and
folders against native destination lookup. A logically new spelling that
already resolves may alias an ignored destination path, particularly on
case-insensitive filesystems. The whole plan stops before any write. This
is a preflight check, not a guarantee against concurrent changes.

A single-segment wildcard uses an iterative matcher that tracks the latest
star. A whole `**` component uses a row of reachable path prefixes, so it does
not recursively expand all possible depth splits. Pattern matching observes
relative path strings, not file identities; an ignored path can still be
reachable through a separate non-ignored symlink spelling.

## Regular-file permissions

With the opt-in flag, Bridge gets regular-file size and ordinary mode bits
from a no-follow metadata lookup and treats a mode-only difference as its own
plan action. A copy or content update carries the source mode on the same
action. Planning rejects a protected or occupied destination before preview
or execution; a mode-only action does not rewrite the file.

The Bridge-local C binding uses the pinned Relic ABI without changing Relic.
On POSIX, descriptor-relative leaf and parent operations avoid symlink
traversal during mode-aware listing, inspection, reads, writes, and mode
updates. A mode-only action checks and adjusts a regular single-link descriptor and
does not replace the bytes. Both content-only and permission-aware writes
use the native atomic pipeline. For an update, preflight checks the old
file without truncating it; the complete staged file receives the selected
ordinary mode before publication. A failure before the rename does not
alter the old inode or its mode. Windows does not infer POSIX rwx bits
and keeps using content-only writes if the destination security matches.

## Comparing

The paths from both trees are merged and sorted. For each path:

1. Only on one side: `left-only` or `right-only`.
2. On both sides with different kinds: `type-changed`.
3. A folder on both sides: `same`.
4. A file on both sides: `same` if the sizes match and the bytes match, else `changed`.

Relic cannot read modification times, so content is the only test. Sizes are compared first, so files of different length are not read. Files are read whole and compared as bytes, so binary files, NUL bytes and CRLF against LF are handled as they are.

If any path could not be read, scan prints the paths to standard error and exits 3 without a list. A partial list could be mistaken for the full one.

## Output

```
STATUS        PATH
```

The status is padded to 14 columns. Folders end in `/`, except a `type-changed` path, which is a file on one side. The summary line is `no differences` or a count with the four kinds. Output order is the sorted path order, so the same trees give the same output on Linux and Windows.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | same, or help or version |
| 1 | differences found |
| 2 | usage error |
| 3 | bad root or unreadable path |

## Preview

`sync --preview SOURCE DEST` (or `--dry-run`) builds the same plan as sync and prints it with a preview summary, then stops before any write: a missing DEST is reported as a folder that would be created and is left missing. Conflicts appear in the plan as `conflict` lines and exit 1; unreadable paths exit 3 before the plan is printed, as in sync. Preview is the plan printed without applying it, which is the shape later two-way work reuses. It shows the same last-sync labels and first-sync note as sync, and never writes the record.

## One-way sync

`sync SOURCE DEST` checks SOURCE the same way scan checks a root. DEST may be missing; if it exists it must be a folder and be listable. Both trees are scanned and compared, with SOURCE as the left side.

The plan is built from the comparison rows, in path order:

| Row | Action |
|---|---|
| only in SOURCE, a folder | `mkdir` |
| only in SOURCE, a file | `copy` |
| on both sides with different bytes | `update` |
| a file on one side and a folder on the other | `conflict` |
| only in DEST | none, the path is left alone |

Path order puts a folder before anything inside it, so `mkdir` runs before the files that go in it.

Before anything is written, sync stops if there is a conflict (exit 1, nothing copied) or if a source file the plan copies cannot be read (exit 3). Then a missing DEST is created, and each action is applied. A copy reads the source file whole and stages its exact bytes, including binary data and line endings. An action that fails is recorded and the rest still run; if any failed, sync lists them and exits 3.

The output lists every planned action, then a summary with the number of files copied, files updated and folders created, or `nothing to copy`. If some writes failed, the listed actions are the planned ones, and the failures are on standard error.

One-way sync does not delete user files in DEST. Each write allocates an
exclusive sibling staging name, writes a private payload, checks the
length and applicable access controls, flushes the file and publishes it
with a same-volume rename. POSIX uses no-follow descriptor walks, a real
no-replace rename for new names, and checks the old regular inode before
replacement. Linux copies and verifies supported user attributes and
refuses other differing extended metadata. Windows locks no-reparse
ancestors, keeps the in-progress file under a protected owner-only DACL, and
uses the existing file or an empty normally created sibling as the final ACL
reference. It verifies owner, group and effective DACL after applying that
policy to the flushed complete payload, refuses unsupported attributes and
additional NTFS streams or extended attributes, and renames by handle.
Neither backend falls back to
copy-and-delete, truncation, or temporary widening of old bytes.

The staging namespace is `.bridge-stage-` plus 16 hex digits at any depth.
Allocation retries collisions without opening or removing existing stages;
normal completion removes only its own scratch. POSIX uses a private staging
directory; Windows uses owner-only sibling payload files. An abruptly terminated
process may leave its stage. The scanner ignores these names, so ordinary
retry replans from actual old or fully replaced paths; it never needs a
partially completed journal. Success is per file, not a multi-file atomic
transaction or crash-durability guarantee. Writes assume a single sync
writer and no unrelated filesystem edits during the command.

## Last-sync record

After each successful sync, Bridge writes a record of every path's state on both sides to `DEST/.bridge/last-sync.txt`. The record lives in the dest because one-way sync never writes to the source, and the top-level `.bridge` folder is reserved in both roots so the record is never scanned or copied. The record belongs to the dest folder and assumes the same source and dest pair; pointing a different source at the same dest without deleting the record classifies against the wrong baseline, so the README tells the user to delete it when the pair changes.

The format is versioned text, one line per path in sorted order:

```
bridge-last-sync 1
LEFT-STATE<TAB>RIGHT-STATE<TAB>ESCAPED-PATH
checksum FINGERPRINT
```

A state is `-` for absent, `d` for a folder, or `f:SIZE:FINGERPRINT` for a file. Paths escape backslashes, tabs and line breaks, so spaces need no escaping and one line always holds one path. The checksum is the fingerprint of every byte before the checksum line. Decoding is strict: header and version, checksum, field shapes, canonical sizes, path validity (relative, no dot components, not in `.bridge`), no path absent on both sides, and strictly sorted paths are all checked. Anything the encoder could not have written is damaged, never guessed at.

Relic has no hash and no modification times, so the fingerprint is FNV-1a over 32 bits written in Relic, fed three bytes per character (the code point, low byte first), which covers binary contents as read. Size is recorded beside it. It is not a security hash, and it does not need to be: the plan still comes from the byte comparison, so a fingerprint collision can only blur a label, never skip a copy.

Paths that exist on only one side are recorded with the other side absent. That is what stops a file deleted in SOURCE from looking like a new dest file on the next sync: after the deletion is reported once, the path is a known dest-only path and classifies as unchanged until it moves again.

Classification compares each side's current state with its recorded state:

| Label | Meaning |
|---|---|
| `unchanged` | neither side moved, including a known one-sided path, and both sides moving to the same state |
| `new-left` / `new-right` | appeared on that side since the record |
| `changed-left` / `changed-right` | only that side's state differs, kind changes included |
| `deleted-left` / `deleted-right` | was on that side, is gone, the other side unmoved |
| `changed-both` | both sides differ, including a deletion against a change |
| `deleted-both` | gone from both sides |

Sync wiring: the record is loaded after both scans and before comparing, so a damaged record stops sync and preview with exit 3 before anything is written, with a message naming the file and the recovery (delete it, and the next sync is a first sync). Current states are then built by reading and fingerprinting every scanned file on both sides; a file that cannot be read stops the sync with exit 3, including a dest-only file, because its state could not be recorded honestly. Classification feeds the report only: plan lines carry their label, such as `copy (deleted-right)`, and a labelled path with no action, such as `deleted-left`, gets its own line in path order.

Apply behavior is unchanged one-way source-wins, which is the scope boundary for this step. A source deletion is reported and the dest copy is left alone; a dest deletion is reported as a deletion, not a new file, and restored from the source; a dest edit is reported as `changed-right` or `changed-both` and overwritten. The optional two-way mode separately decides when to preserve conflicts or send recorded deletions to trash.

The record is written only after a clean apply and a fresh completed-tree
check. Conflicts, unreadable paths and failed writes leave the old baseline
untouched. The same atomic writer stages and replaces the record as the last
operation, and does not reuse the older fixed temporary filename. An
unchanged record is not rewritten, so a read-only dest with nothing to copy
still succeeds. If the copies land but the record cannot be published, sync
exits 3 and the next run can rebuild the baseline without retransferring
unchanged data. If publication happened but its durability check failed,
the diagnostic says that the installed record may remain. Preview never
stages a file or writes the record.

A missing record is a first sync: the output says so, because without a baseline a deletion looks like a file that was never there, and the sync writes the record at the end. There are no labels on a first sync. Ignore rules apply to the record as they do to the scans, and mode bits are not recorded; the opt-in permission comparison stays a scan-time check. The state paths are inspected without following links on every sync, and a linked state folder or record is reported as damaged. A fresh permission-aware record gets mode 0644.

## Sync operation journal

The journal is separate from last-sync comparison state. Each event is a
new immutable `.entry` beneath the owner-private
`DEST/.bridge/log`; publication uses the existing no-replace atomic file
writer. POSIX uses owner-only descriptors and refuses extended or unknown
ACLs; Windows validates a private protected directory ACL, an owner-only
entry ACL, and no reparse points. Every path and accepted basename is
checked on the native side. The clock comes from the local OS in UTC;
the timestamp, fractional clock and unique suffix let the view select
recent entries without a user-writable index. There are no payload bytes or
per-file content fingerprints.

Records have a version header, escaped folder labels, UTC finish time,
effective sync mode and explicit outcome. One change row records each
known-completed action (including a new destination root when created),
with a footer count. The encoder bounds fields and the record; the view
validates the entire selected record and the count before displaying any
output. Default 20, maximum 100 selected entries, 65,536 directory entries,
256 KiB per record, 4 MiB per display. Unknown filenames are not record
inputs. A matched entry that is linked, too broad, incomplete, malformed
or oversized is rejected, not partially printed or repaired.

Preview, scan and preflight failures never write an entry. After apply, a
completed or controlled incomplete attempt may append, even if it has no
changed data. An interrupt before the append is an explicit evidence gap;
an exhausted or unsafe log does not cause rollback. The existing baseline's
publication and any post-rename durability uncertainty are independent
from the append. Audit gaps and sync-log errors are reported, not disguised
as file write outcomes. This is local historical operation metadata, not an
authenticated audit, concurrent writer protocol, or undo mechanism.

## Relic limits that shape later steps

- No modification times, and no way to set them. Change detection must use contents and sizes, and the record of the last sync must store a content fingerprint.
- Folders cannot be renamed (`files.rename` refuses a folder), and files are renamed with replace. Safe writes can still use a temporary file and a rename over the target.
- No permission bits can be read or set.
- No link detection: links are followed, and a link cannot be told apart from its target.
- No hash function in the standard library. The last-sync fingerprint is FNV-1a written in Relic.
- Reads load a whole file into memory.
- On Windows, names that differ only in case are the same file.

## Planned shape

- A scan result is a map from relative path to kind and size. Sync adds a fingerprint per file for the last-sync record and reuses the walk and comparison.
- Two-way sync extends the plan with explicit trash actions. Conflict preservation is separate, and preview never applies either operation.
- Conflict copies will be named after the path with the side added, for example `notes.txt.left` and `notes.txt.right`.

## Explicit bidirectional sync

Two-way preview and apply share one three-way planner. It compares each
root's live ordinary file against the last successfully converged state.
The private two-way baseline is versioned, includes filesystem identities
for the ordered pair, holds paths and content digests rather than payloads,
and is separate from the one-way location and format. A mismatch, damaged
record, or missing digest provider does not fall back to a potentially
destructive interpretation of old state.

For a file or directory that differs, the baseline decides direction only
when exactly one side still matches it. A type mismatch, two different
first versions, or a deletion against an edit stops the whole plan.
Ignored and stage entries are excluded, but remain visible to removal
preflight so a directory containing one cannot be removed. New parents
are applied before their children; removals reverse this order.
Deletion is never recursive. The POSIX implementation temporarily renames
the selected object into a private sibling staging directory, revalidates
its identity and expected bytes, and restores it exclusively if it cannot
finish. Windows marks only the opened, checked object for deletion.
An incomplete operation must not replace the last-success record.

Application rechecks the ordered root pair, unmodified source and target
snapshots, and final convergence. Existing atomic file writes protect
publication from partial data and reject a changed prior file. The final
record is an expected-prior atomic write. Per-file publication is not a
whole-tree transaction and does not promise isolation from concurrent
writers. Log records describe only verified completed actions and
controlled failures, not paths moved immediately before an abrupt exit.
The private state contains paths and hashes, not file payloads. Deletions
require an explicit flag and an independent protected recovery entry; undo is a separate explicit command over a sync recorded for it, described below.

### Preservation-only archive

Conflict preservation is an explicit alternative to normal two-way
application. It uses the existing three-way classifier and the verified
ordered-pair baseline but has no authority to apply its regular copy,
replacement or delete actions. Only regular file versions after an
established baseline are candidates. An edit against a recorded deletion
contributes one candidate and an explanatory output line; no placeholder or
fake original is created. Unsupported type disagreement remains unresolved.

An archive basename has an explicit side plus full digest keys for the
ordered pair/relative path and the exact file content. The original path
never becomes a component in the archive namespace. Native code independently
validates the generated basename, opens the private vault through a no-follow
walk, and publishes a staged owner-private file exclusively. Platform-native
protection is checked at the staging destination, not inferred from the
spelling or hidden location. Existing archives are never overwritten; exact
already-complete archives can be reused, but mismatched bytes or an unsafe
object abort preflight. The original states, pair and unchanged baseline
are checked around publication, and all copies are checked again before
reporting success. Archive publication is per-file, not a cross-file
transaction; an interruption may leave one complete copy or a private stage,
and originals are preserved.

The operation journal uses a distinct two-way-conflicts mode and records
the direction and original relative path of completed copies, not file
contents or fingerprints. This log does not claim that ordinary sync
finished or that a conflict was resolved.

## Explicit deletion recovery

Existing two-way deletion planning still needs `--delete`, a verified
counterpart, and no plan conflicts. One-way mode does not acquire any
deletion authority. The root losing a file holds its own private
`.bridge/log/trash`, outside the scanned trees. Attempt identifiers reuse the
native journal timestamp/uniqueness format, with a strict native filename
validator. Every file attempt publishes an exclusive staged payload and a
separate original-path receipt; empty directories need receipts only.
The state directory and published archive retain native owner privacy.

A removal cannot reach the native retirement path until the receipt
describes the planned original path and exact bytes and the protected
recovery matches. POSIX checks again at the guarded quarantine step and
restores rather than discarding the staged original if verification fails.
Windows checks while the original object is guarded and before marking it
for deletion. Failed archive publication does not remove the original. If
live processing is interrupted after a complete archive but before
retirement, retry publishes a fresh distinct entry. Partial private attempts
are retained. There is no purge, and no promise that a multi-file sync is
a transaction.

## Undo of a recorded sync

Undo is opt-in at sync time, never reconstructed after the fact. A sync run
with `--record-undo` (one-way, or two-way with or without `--delete`) first
captures the exact preimage of every path it will overwrite or delete, plus
the previous last-sync record, into the right folder's private
`.bridge/log/undo/` vault. Each image binds content digest, size and native
identity separately, and the manifest binds the ordered root pair, the mode,
both baseline digests, and the verified trash receipt of any recorded
deletion. The latest-history pointer moves through pending to ready only
after the sync, its baseline and its journal entry are verified; an
interrupted recording leaves pending history that blocks further recorded
work instead of falling back to an older operation. A later unrecorded sync
marks the pointer inactive, so only the last sync is ever undoable, and only
when it was recorded.

`undo [--preview] SOURCE DEST` revalidates the pointer seal, pair, current
baseline, every postimage and peer path, created-directory contents, trash
capacity and protected preimages before writing anything. Preview stops
there. Apply claims the generation, reverses rows in reverse order,
restoring overwritten bytes, recreating deleted paths from their verified
trash receipts, and retiring sync-created files and folders into private
trash rather than discarding them. It then verifies every restored image,
restores the previous last-sync record byte for byte (retiring it when the
recorded sync was the first), appends an undo journal entry, and marks the
history used. Any changed path, damaged recovery data or incomplete history
refuses the undo before application; a failure during application leaves
the history incomplete with no automatic retry. Recovery copies are
retained. Recording is content-only and bounded (4096 actions, 256 MiB of
preimages, 1 GiB of retired created content), and neither recording nor
undo is a whole-tree transaction or a power-loss guarantee.
