#!/usr/bin/env bash
# Builds orbiskate.elf and orbiskate.prx from this repository inside Ubuntu (WSL) and copies them to build-output/.
#   wsl -d Ubuntu-24.04 -u root -- bash /mnt/c/<path-to-repo>/ps5/build_in_wsl.sh
# The sources are synced into the Linux filesystem and converted to LF there; the Windows working tree is untouched.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$SRC/build-output"
WORK=/root/orbiskate

mkdir -p "$WORK"
rsync -a --delete --exclude=/.git --exclude=/tools --exclude=/build --exclude=/build-output --exclude=/reference --exclude=/ps5 --exclude=/test-results "$SRC/" "$WORK/"
cd "$WORK"
# Convert CRLF only on files that actually contain CR so incremental builds stay fast.
find . \( -path ./tools -o -path ./build -o -path ./reference \) -prune -o -type f -print0 |
    { xargs -0 grep -IlZ $'\r' || true; } | xargs -0 -r sed -i 's/\r$//'

# Fetch the pinned ReSkate submodule used by modmerge and Luau plugins.
commit="$(git -c safe.directory='*' -C "$SRC" ls-tree HEAD reference/ReSkate | awk '{print $3}')"
if [ -n "$commit" ] && [ "$(git -C reference/ReSkate rev-parse HEAD 2>/dev/null || true)" != "$commit" ]; then
    mkdir -p reference/ReSkate
    cd reference/ReSkate
    [ -d .git ] || { git init -q && git remote add origin https://github.com/Dingo-Shenanigans/ReSkate; }
    git fetch -q --depth 1 origin "$commit"
    git -c advice.detachedHead=false checkout -q FETCH_HEAD
    git submodule update -q --init --recursive --depth 1
    cd "$WORK"
fi

bash scripts/ci/setup-toolchain.sh
make -j"$(nproc)" CC=clang-18 LD_LLD=ld.lld-18

mkdir -p "$OUT"
cp build/1.29/orbiskate.prx build/1.29/orbiskate.elf "$OUT/"
ls -l "$OUT/orbiskate.prx" "$OUT/orbiskate.elf"
sha256sum "$OUT/orbiskate.prx" "$OUT/orbiskate.elf"

# The standalone PS5 launcher with the plugin inside it (needs ps5-payload-sdk).
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
if [ -x "$SDK/bin/prospero-clang" ]; then
  (cd "$SRC" && LLVM_CONFIG=/usr/bin/llvm-config-18 "$SDK/bin/prospero-clang" -O2 -Wall \
    -DPLUGIN_PATH='"build-output/orbiskate.elf"' -o build-output/orbiskate-ps5.elf ps5/launcher/main.c ps5/launcher/inject.c)
  ls -l "$OUT/orbiskate-ps5.elf"
else
  echo "ps5-payload-sdk not found: orbiskate-ps5.elf was not built"
fi
