#!/usr/bin/env bash
# portable_check.sh - check that src/ is portable and gives the same results
# with other compilers and flags.
#
#   tools/portable_check.sh [iterations, default 300000]
#
# 1. Compiles every src/**/*.c and platform/null.c with GCC x64 under strict
#    warnings (-std=c11 -Wall -Wextra -Wpedantic -Werror).
# 2. Builds tests/unit/x87_vectors.c against those objects as a static
#    library (so functions that only the hybrid build provides yet, see
#    src/engine/pending.h, are not needed), with two flag sets:
#    -std=c11 -O2, and -std=gnu11 -O3 -march=native -ffp-contract=fast.
# 3. Compares both hashes with the MSVC x86 build's x87_vectors, if built.
#
# Needs MSYS2 GCC in C:\msys64\mingw64\bin (override with GCC_BIN).
set -euo pipefail
cd "$(dirname "$0")/.."
N="${1:-300000}"
GCC_BIN="${GCC_BIN:-/c/msys64/mingw64/bin}"
export PATH="$GCC_BIN:$PATH"
OUT=build/portable
rm -rf "$OUT" && mkdir -p "$OUT"

mapfile -t SOURCES < <(find src -name '*.c' | sort; echo platform/null.c)
results=()
for flags in "-std=c11 -O2" "-std=gnu11 -O3 -march=native -ffp-contract=fast"; do
    tag=$(echo "$flags" | tr -c 'a-z0-9' '_')
    objdir="$OUT/$tag"
    mkdir -p "$objdir"
    for src in "${SOURCES[@]}"; do
        obj="$objdir/$(echo "$src" | tr '/' '_' | sed 's/\.c$/.o/')"
        gcc $flags -Wall -Wextra -Wpedantic -Werror -Isrc -c "$src" -o "$obj"
    done
    ar rcs "$objdir/liboo.a" "$objdir"/*.o
    gcc $flags -Wall -Wextra -Werror -Isrc tests/unit/x87_vectors.c "$objdir/liboo.a" -lm -o "$objdir/x87_vectors.exe"
    echo "GCC x64 $flags: ${#SOURCES[@]} files compile cleanly"
    out=$("$objdir/x87_vectors.exe" "$N")
    echo "$out" | sed 's/^/  /'
    results+=("$out")
done

msvc=build/x86/Release/x87_vectors.exe
if [ -x "$msvc" ]; then
    ref=$("$msvc" "$N")
    echo "MSVC x86:"
    echo "$ref" | sed 's/^/  /'
    for r in "${results[@]}"; do
        if [ "$r" != "$ref" ]; then
            echo "FAILED: hashes differ from the MSVC build"
            exit 1
        fi
    done
    echo "OK: all builds give the same hashes"

    # With the original voice files at hand: the GCC x64 build of oo_extract must
    # decode a natural voice's recordings to the same bytes as the MSVC build.
    voice=orig/Language/00001/Brad.vcx
    msvc_extract=build/x86/Release/oo_extract.exe
    if [ -f "$voice" ] && [ -x "$msvc_extract" ]; then
        lib="$OUT/$(echo "-std=c11 -O2" | tr -c 'a-z0-9' '_')/liboo.a"
        gcc -std=c11 -O2 -Wall -Wextra -Werror -Isrc tools/extract/extract.c "$lib" -o "$OUT/oo_extract.exe"
        "$OUT/oo_extract.exe" "$voice" "$OUT/gcc.wav" > /dev/null
        "$msvc_extract" "$voice" "$OUT/msvc.wav" > /dev/null
        if cmp -s "$OUT/gcc.wav" "$OUT/msvc.wav"; then
            echo "OK: oo_extract decodes $(basename "$voice") identically ($(sha256sum "$OUT/gcc.wav" | cut -c1-16)...)"
        else
            echo "FAILED: oo_extract output differs between GCC and MSVC"
            exit 1
        fi
        rm -f "$OUT/gcc.wav" "$OUT/msvc.wav"
    fi
else
    echo "(MSVC build not found; compare the hashes above by hand)"
fi
