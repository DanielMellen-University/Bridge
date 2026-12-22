# Design

## Goal

Bridge keeps two folders the same. Later it will copy changes one way or both ways, keep both copies on a conflict, move deleted files to a trash folder, skip paths by ignore rules, survive an interrupted run, log each sync and undo the last one. This note covers what `scan` does now and the choices that later steps build on.

## Layout

| File | Role |
|---|---|
| `src/main.relic` | command line, exit codes, error messages |
| `src/scan.relic` | root checks and the tree walk |
| `src/compare.relic` | pairs paths from both trees and decides each status |
| `src/report.relic` | output lines and the summary |
| `tests/check.cmake` | runs `bridge` and checks stdout, stderr and exit code |

The build uses Relic's CMake support (`relic_add_program`). Relic is pinned to commit `c0759ada29ecb3720e6f0d2469b5c3791b15d02a`, fetched by CMake, or taken from `-DRELIC_SOURCE_DIR`.

## Scanning

Each root is checked first: it must exist, be a folder and be listable. Trailing slashes are removed from the root, except for a root such as `/` or `C:/`.

The walk lists each folder and visits every name. Each relative path is stored with its kind (`file` or `dir`) and, for files, its size in bytes. Folders are stored too, so an empty folder on one side is reported. Relative paths always use `/`.

A name that is listed but does not exist afterwards is a broken link or a path removed during the scan. It goes into the error list, as does a folder that cannot be listed or a file whose size cannot be read.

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
- One-way and two-way sync will turn the comparison into a plan: a list of actions (copy, make folder, move to trash, keep both). Preview prints the plan, and sync applies it.
- The last-sync record will list each path with its fingerprint, stored in a file inside or beside the folders.
- Conflict copies will be named after the path with the side added, for example `notes.txt.left` and `notes.txt.right`.
