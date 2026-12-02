#!/bin/sh
# Build the demo-oracle harnesses (32-bit x86 Linux; they map a period
# demo image at its original VA and call its synth code in-process).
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
for n in fr08 flybye fr014 fr019; do
    $CC -w harness/c1_$n.c -o "$OUT/c1_$n"
done
$CC -w harness/c2_candytron.c -o "$OUT/c2_candytron"
$CC -w harness/c3_brullwurfel.c -lm -o "$OUT/c3_brullwurfel"
# kkrieger = the generic v5 harness with kkrieger-beta's addresses
$CC -w v5_oracle.c -o "$OUT/kkrieger" \
    -DORACLE_IMG_BASE=0x7c0000u -DIMG_SIZE=0xd87000 -DVA_INIT=0x809e2e \
    -DVA_GLOB=0x80a530 -DVA_MIDI=0x80a222 -DVA_REND=0x809f08 \
    -DRDTSC0=0x8082ae -DRDTSC1=0x808966 -DVA_LYRICS=0x80742f \
    -DKK_VOICEBASE=0x8c6e5c -DKK_CHANMAP=0x8c4f58 -DKK_RONAN_JNE=0x80a0fb \
    -DHOST_CW=0x143f -DRON_WSVAR=0x84286c -DRON_G=0x842874
# 12dolls = generic v5 harness with 12 dolls for a december moon's addresses (Win32 default CW 0x027f)
$CC -w v5_oracle.c -o "$OUT/12dolls" \
    -DORACLE_IMG_BASE=0x400000u -DIMG_SIZE=0x2a2000 -DVA_INIT=0x404235 \
    -DVA_GLOB=0x404931 -DVA_MIDI=0x404629 -DVA_REND=0x40430f \
    -DRDTSC0=0x4026be -DRDTSC1=0x402d76 -DVA_LYRICS=0x4023e0 \
    -DHOST_CW=0x027f -DRON_WSVAR=0x418aac -DRON_G=0x418ab4
$CC -w -Wl,-Ttext-segment=0x40000000 generic_oracle.c -o "$OUT/generic_oracle"
echo "built 9 oracles in $OUT"
