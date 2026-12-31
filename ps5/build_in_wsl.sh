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

# Our own icon in the place of the original's, in the build folder only. make does not see the pictures inside the sources.
cp assets/prosperoskate_icon.png assets/orbiskate_icon.png
for pair in plugin/logo:assets/prosperoskate_icon.png features/debug_ui/menu:assets/prosperoskate_menu.a8 \
    modmerge/live:assets/mods/RandomLuckyG-ProsperoSkate_Clothes_Mod.zip modmerge/live:assets/mods/RandomLuckyG-ProsperoSkate_Deck_Mod.zip \
    features/profile/save_db:assets/starter_profile.sqlite3; do
    object="build/1.29/obj/${pair%%:*}.o"
    [ ! -e "$object" ] || [ "$object" -nt "${pair#*:}" ] || rm "$object"
done

# TEST=1 (test commands, see the Makefile) changes only this file, and make does not see a changed flag.
if [ "$(cat build/test-flag 2>/dev/null)" != "${TEST:-}" ]; then
    rm -f build/1.29/obj/features/progression/travel.o
fi
mkdir -p build && echo "${TEST:-}" > build/test-flag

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
make -j"$(nproc)" CC=clang-18 LD_LLD=ld.lld-18 ${TEST:+TEST=1}

mkdir -p "$OUT"
cp build/1.29/orbiskate.prx build/1.29/orbiskate.elf "$OUT/"
ls -l "$OUT/orbiskate.prx" "$OUT/orbiskate.elf"
sha256sum "$OUT/orbiskate.prx" "$OUT/orbiskate.elf"

# The standalone PS5 launcher with the plugin inside it (needs ps5-payload-sdk).
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
if [ -x "$SDK/bin/prospero-clang" ]; then
  # The code that holds a game's launch while its memory is raised (ps5/launcher/neo, from NeoEnabler).
  NEO="$SRC/ps5/launcher/neo"
  SHIM="$WORK/build/neo"
  mkdir -p "$SHIM"
  clang-18 --target=x86_64-unknown-none -c "$NEO/step_shim.S" -o "$SHIM/step-shim.o"
  ld.lld-18 -T "$NEO/step_shim.ld" --no-relax "$SHIM/step-shim.o" -o "$SHIM/step-shim.out"
  llvm-objcopy-18 -O binary -j .shim "$SHIM/step-shim.out" "$SHIM/step-shim.bin"
  python3 "$NEO/gen_step_shim.py" llvm-nm-18 "$SHIM"
  (cd "$SRC" && LLVM_CONFIG=/usr/bin/llvm-config-18 "$SDK/bin/prospero-clang" -O2 -Wall -I "$SHIM" \
    -DPLUGIN_PATH='"build-output/orbiskate.elf"' -o build-output/prosperoskate.elf \
    ps5/launcher/main.c ps5/launcher/inject.c ps5/launcher/memory8.c \
    ps5/launcher/boost.c ps5/launcher/settings.c ps5/launcher/home_icon.c)
  ls -l "$OUT/prosperoskate.elf"
else
  echo "ps5-payload-sdk not found: prosperoskate.elf was not built"
fi
