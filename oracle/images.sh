#!/bin/sh
# Regenerate the depacked demo images the oracles need, from the original demo
# zips, using only oracle/depack (static Unicorn emulation of the packer stub;
# no Wine). Needs python3 + unicorn and `unzip`.
# usage: oracle/images.sh [outdir]
#   env ZIPDIR  directory holding the demo zips (default ~/downloads)
#   env IMG_OUT output dir (default <repo>/fidelity/images; arg overrides)
# Zip provenance + sha256: oracle/SOURCES.md. The zips and images are third-party
# code and are never committed.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ZIPDIR=${ZIPDIR:-$HOME/downloads}
OUT=${1:-${IMG_OUT:-$HERE/../fidelity/images}}
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

# name  zip  exe-inside-zip
for row in \
    "fr08 fr08_final.zip fr08v101.exe" \
    "flybye fr013_unoff.zip flybye.exe" \
    "fr014 fr014.zip mark&sweep.exe" \
    "fr019 fr019_party.zip fr-019-party-b.exe" \
    "candytron fr-030_candytron_final.zip fr030-candytron-final-101.exe" \
    "brullwurfel fr-028.zip Brullwurfel.exe"; do
    set -- $row
    mkdir -p "$TMP/$1"
    unzip -oq "$ZIPDIR/$2" "$3" -d "$TMP/$1"
    python3 -I "$HERE/depack/era" unpack "$TMP/$1/$3" "$OUT/$1.bin"
done
# kkrieger-beta uses the newer kkrunchy_k7 (split-stream filter): own unpacker,
# image base 0x7c0000.
mkdir -p "$TMP/kk"
unzip -oq "$ZIPDIR/kkrieger-beta.zip" pno0001.exe -d "$TMP/kk"
python3 -I "$HERE/depack/kkr_unpack.py" "$TMP/kk/pno0001.exe" "$OUT/kkrieger.bin"
echo "images in $OUT:"; (cd "$OUT" && md5sum *.bin)
