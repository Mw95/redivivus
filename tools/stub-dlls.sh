#!/bin/sh
# stub-dlls.sh <outdir> [<compiler prefix>]
#
# Builds binkw32.dll, smackw32.dll and ijl11.dll stand-ins for the 32-bit d2.exe from the import
# definitions in 3rdparty/implibs: every export the executable imports, each a stdcall function
# that returns 0 and pops its arguments. They exist so d2.exe can start where the licensed DLLs
# are not installed, as on a CI runner for the render trace tests, which replay without the game,
# its data or its videos. Never ship them: a game run with them plays no video and shows no JPEG.
set -eu
OUT=$1
PREFIX=${2:-i686-w64-mingw32-}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"

for DEF in "$ROOT"/3rdparty/implibs/*.def; do
    NAME=$(basename "$DEF" .def)
    # "Alias@N == ImportName": the DLL exports ImportName; N is the bytes of arguments.
    awk -v asm="$WORK/$NAME.S" -v def="$WORK/$NAME.out.def" -v lib="$NAME.dll" '
        BEGIN { print ".text" > asm; print "LIBRARY " lib > def; print "EXPORTS" > def }
        $2 == "==" {
            imp = $3
            if (seen[imp]++) next
            n = $1; sub(/.*@/, "", n)
            sym = "stub_" (++k)
            printf ".globl _%s\n_%s:\n    xorl %%eax, %%eax\n    ret $%d\n", sym, sym, n + 0 > asm
            printf "    \"%s\" = %s\n", imp, sym > def
        }' "$DEF"
    "${PREFIX}gcc" -c "$WORK/$NAME.S" -o "$WORK/$NAME.o"
    "${PREFIX}gcc" -shared -nostdlib -o "$OUT/$NAME.dll" "$WORK/$NAME.o" "$WORK/$NAME.out.def" \
        -Wl,--enable-stdcall-fixup -Wl,-e,0
    echo "stub-dlls: $OUT/$NAME.dll"
done
