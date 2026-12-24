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

## Build and verify Linux amd64

Use an x86-64 Linux runner with a C compiler, CMake 3.20+, and the OpenSSL
development package. A normal one-way build can succeed without OpenSSL,
but that build is not the two-way-capable Linux release intended here.

```sh
set -eu
test "$(uname -m)" = x86_64
pin=c0759ada29ecb3720e6f0d2469b5c3791b15d02a
test "$(git -C ../relic-pinned rev-parse HEAD)" = "$pin"
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
    -DRELIC_SOURCE_DIR="$PWD/../relic-pinned"
cmake --build build-release --config Release --parallel 4
ctest --test-dir build-release -C Release --output-on-failure
test "$(./build-release/bridge --version)" = 'bridge 1.0.0'
BRIDGE="$PWD/build-release/bridge"
export BRIDGE
```

Run the shell blocks from [the examples](EXAMPLES.md) in order with that
binary, including the two-way, conflict, and undo checks. A failed capability
or synthetic invocation blocks that binary from the release. The Linux
binary may depend on system libcrypto and libc; record the runtime
dependencies you actually observed and do not label it a static build.

## Archive and smoke the Linux binary

Run from the source checkout after the verified Linux build:

```sh
out=$(mktemp -d "${TMPDIR:-/tmp}/bridge-release.XXXXXXXX")
name=bridge_1.0.0_linux_amd64
stage="$out/$name"
mkdir "$stage" "$stage/docs"
cp build-release/bridge "$stage/"
cp README.md LICENSE CHANGELOG.md DESIGN.md BACKLOG.md "$stage/"
cp docs/EXAMPLES.md docs/RELEASING.md "$stage/docs/"
(
    cd "$out"
    cmake -E tar cf "$name.zip" --format=zip "$name"
    sha256sum "$name.zip" > "$name.zip.sha256"
    sha256sum -c "$name.zip.sha256"
    mkdir extracted
    cd extracted
    cmake -E tar xf "../$name.zip"
    test "$(./"$name"/bridge --version)" = 'bridge 1.0.0'
)
printf 'Staged Linux archive and checksum: %s\n' "$out"
```

Keep the existing `bridge` executable bit when staging and extracting.
The archive root is named after the target. It deliberately excludes source
histories, build caches, fixture trees, and all `.bridge` metadata.
