# Bridge

Bridge keeps two folders the same. It compares file contents, not dates, keeps both copies when both sides changed a file, and can show planned changes before it applies them.

Bridge is written in [Relic](https://github.com/DanielMellen-University/Relic). So far it has one command, `scan`, which lists how two folders differ.

## Build

Needs CMake 3.16 or newer and a C compiler (gcc, clang or MSVC). The build fetches Relic at a pinned commit, so git and network access are needed unless you point it at a Relic checkout.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To use a Relic checkout you already have:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DRELIC_SOURCE_DIR=/path/to/Relic
```

The program is `build/bridge` (`build\Release\bridge.exe` with Visual Studio).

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

## Exit codes

| Code | Meaning |
|---|---|
| 0 | the folders are the same, or help or version was printed |
| 1 | scan found differences |
| 2 | wrong command or arguments |
| 3 | a folder is missing or not a folder, or a path could not be read |

Errors go to standard error. When a path cannot be read, scan stops with exit 3 and prints no list.

Use `--` before a folder name that starts with `-`:

```sh
bridge scan -- -left -right
```

`bridge --help` and `bridge --version` print help and the version.

## Limits

- Symbolic links are followed. A link to a folder is scanned as that folder. A broken link stops the scan with exit 3.
- Modification times and permissions are not read.
- Every file is read whole to compare it.

## More

- [DESIGN.md](DESIGN.md) describes the scan and the planned design.
- [BACKLOG.md](BACKLOG.md) lists the planned work.

## License

MIT, see [LICENSE](LICENSE).
