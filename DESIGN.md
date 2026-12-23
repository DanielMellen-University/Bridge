# Design

## Goal

Bridge keeps two folders the same. It copies changes one way now. Later it will copy both ways, keep both copies on a conflict, move deleted files to a trash folder, skip paths by ignore rules, survive an interrupted run, log each sync and undo the last one. This note covers what `scan` and one-way `sync` do now and the choices that later steps build on.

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
| `tests/check.cmake` | runs `bridge` and checks stdout, stderr and exit code |

The build uses Relic's CMake support (`relic_add_program`). Relic is pinned to commit `c0759ada29ecb3720e6f0d2469b5c3791b15d02a`, fetched by CMake, or taken from `-DRELIC_SOURCE_DIR`.

## Scanning

Each root is checked first: it must exist, be a folder and be listable. Trailing slashes are removed from the root, except for a root such as `/` or `C:/`.

The walk lists each folder and visits every name. Each relative path is stored with its kind (`file` or `dir`) and, for files, its size in bytes. Folders are stored too, so an empty folder on one side is reported. Relative paths always use `/`.

A top-level `.bridge` folder in either root is reserved for Bridge state and is never scanned, compared or copied. A nested folder with that name is ordinary user data.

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
updates. New files are created exclusively before applying their source mode.
Existing files are checked as regular single-link inodes with no special bits
before a content or mode write, and mode changes require ownership. A copy
holds the checked destination descriptor. If the desired mode differs, a
restrictive or unchanged mode is checked before truncating any old bytes.
Any widening waits until the complete replacement bytes are written, and
the resulting mode is verified on the same descriptor. A denied check
before truncation preserves the old data; a later error can leave a
partial sync or less access, so this is not an atomic replacement.
Ordinary sync uses its original content-only functions. Other
platforms report a capability skip; no metadata is inferred from a mask or
from a filename.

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

`sync --preview SOURCE DEST` (or `--dry-run`) builds the same plan as sync and prints it with a preview summary, then stops before any write: a missing DEST is reported as a folder that would be created and is left missing. Conflicts appear in the plan as `conflict` lines and exit 1; unreadable paths exit 3 before the plan is printed, as in sync. Preview is the plan printed without applying it, which is the shape later two-way work reuses.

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

Before anything is written, sync stops if there is a conflict (exit 1, nothing copied) or if a source file the plan copies cannot be read (exit 3). Then a missing DEST is created, and each action is applied. A copy reads the source file whole and writes it whole, so binary files and line endings are kept. An action that fails is recorded and the rest still run; if any failed, sync lists them and exits 3.

The output lists every planned action, then a summary with the number of files copied, files updated and folders created, or `nothing to copy`. If some writes failed, the listed actions are the planned ones, and the failures are on standard error.

One-way sync does not delete anything in DEST and does not yet write to a temporary file first, so an interrupted copy can leave a partial file. Safe writes are planned for a later step.

## Relic limits that shape later steps

- No modification times, and no way to set them. Change detection must use contents and sizes, and the record of the last sync must store a content fingerprint.
- Folders cannot be renamed (`files.rename` refuses a folder), and files are renamed with replace. Safe writes can still use a temporary file and a rename over the target.
- No permission bits can be read or set.
- No link detection: links are followed, and a link cannot be told apart from its target.
- No hash function in the standard library. A fingerprint for the last-sync record has to be written in Relic.
- Reads load a whole file into memory.
- On Windows, names that differ only in case are the same file.

## Planned shape

- A scan result is a map from relative path to kind and size. Sync will add a fingerprint per file and reuse the walk and comparison.
- Two-way sync will extend the plan with more actions (move to trash, keep both). Preview prints the plan, and sync applies it.
- The last-sync record will list each path with its fingerprint, stored in a file inside or beside the folders.
- Conflict copies will be named after the path with the side added, for example `notes.txt.left` and `notes.txt.right`.
