#!/usr/bin/env bash
# Builds libooz.so (Oodle decompression) for OrbiSkate's PC mod-merge check, from https://github.com/powzix/ooz.
# Local testing only: do not ship it (see orbiskate/notes/re/mods_oodle_licence.md). Run inside WSL as root.
set -euo pipefail
SRC=/root/ooz-src
OUT=/root/orbiskate/tools/ooz
[ -d "$SRC" ] || git clone -q https://github.com/powzix/ooz "$SRC"
git -C "$SRC" checkout -q 0503806
mkdir -p "$OUT"
cd "$OUT"

# The upstream file is a Windows command-line tool: keep the decoder (everything before SAFE_SPACE), swap the headers.
cat > stdafx.h <<'EOF'
#pragma once
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <x86intrin.h>
typedef unsigned char byte, uint8;
typedef unsigned short uint16;
typedef short int16;
typedef unsigned int uint32, uint;
typedef int int32;
#define __int64 long long
typedef unsigned long long uint64;
typedef long long int64;
#define __forceinline inline __attribute__((always_inline))
static inline unsigned char _BitScanReverse(unsigned long *index, unsigned long mask) {
    if (!(uint32)mask) return 0;
    *index = 31 - __builtin_clz((uint32)mask);
    return 1;
}
static inline unsigned char _BitScanForward(unsigned long *index, unsigned long mask) {
    if (!(uint32)mask) return 0;
    *index = __builtin_ctz((uint32)mask);
    return 1;
}
#define _byteswap_ushort __builtin_bswap16
#define _byteswap_ulong __builtin_bswap32
#define _byteswap_uint64 __builtin_bswap64
EOF
sed -n '/^\/\/ The decompressor will write outside/q;p' "$SRC/kraken.cpp" | tr -d '\r' > kraken.cpp
tr -d '\r' < "$SRC/lzna.cpp" > lzna.cpp
tr -d '\r' < "$SRC/bitknit.cpp" > bitknit.cpp
cat >> kraken.cpp <<'EOF'

// The signature merge_test.cpp looks up.
extern "C" int Ooz_Decompress(const byte *src, int src_len, byte *dst, size_t dst_len, int, int, int, void *, size_t,
                              void *, void *, void *, size_t, int) {
    return Kraken_Decompress(src, src_len, dst, dst_len);
}
EOF
clang++-18 -O2 -w -fPIC -shared -msse4.1 -fms-extensions -I. kraken.cpp lzna.cpp bitknit.cpp -o libooz.so
ls -l libooz.so
