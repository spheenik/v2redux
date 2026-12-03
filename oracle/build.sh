#!/bin/sh
# Build generic_oracle (32-bit x86 Linux; it maps a period demo image at its
# original VA and calls its synth code in-process).
# usage: oracle/build.sh [outdir]      (or env ORACLE_OUT; default <repo>/fidelity/oracles)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-${ORACLE_OUT:-$HERE/../fidelity/oracles}}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

# fail early and clearly if 32-bit linking is unavailable
t=$(mktemp -d); printf 'int main(void){return 0;}\n' > "$t/t.c"
if ! gcc -m32 -no-pie "$t/t.c" -o "$t/t" 2>/dev/null; then
    rm -rf "$t"
    echo "build.sh: 'gcc -m32' cannot compile/link here -- install 32-bit support" >&2
    echo "          (Debian/Ubuntu: gcc-multilib; Arch: lib32-glibc + gcc multilib)" >&2
    exit 1
fi
rm -rf "$t"

CC="gcc -m32 -no-pie -O0"
cd "$HERE"
$CC -w -Wl,-Ttext-segment=0x40000000 generic_oracle.c -o "$OUT/generic_oracle"
echo "built generic_oracle in $OUT"
