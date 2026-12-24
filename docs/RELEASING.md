# Bridge 1.0.0 release preparation

Build from the reviewed **merge commit on main**, not a feature branch or a
mutable local worktree. Confirm the release commit's Linux and Windows CI
completed successfully. Record its full SHA, runner OS/architecture,
compiler, CMake and (where applicable) OpenSSL versions. Keep those inputs
with the checksums; different compilers and ZIP metadata can produce
different bytes.

Bridge builds against
[`c0759ada29ecb3720e6f0d2469b5c3791b15d02a`](https://github.com/DanielMellen-University/Relic/tree/c0759ada29ecb3720e6f0d2469b5c3791b15d02a)
of Relic. Prepare the pin before configuring if building without network
access. From a clean Bridge checkout, with `../relic-pinned` absent:

```sh
pin=c0759ada29ecb3720e6f0d2469b5c3791b15d02a
git init -q ../relic-pinned
git -C ../relic-pinned fetch --depth 1 \
    https://github.com/DanielMellen-University/Relic.git "$pin"
git -C ../relic-pinned checkout --detach FETCH_HEAD
test "$(git -C ../relic-pinned rev-parse HEAD)" = "$pin"
```

The release binaries are native; build each archive on its target OS and
architecture. These commands prepare local candidates only. They do not
create a tag, a release, or an upload.
