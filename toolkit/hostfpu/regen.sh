#!/bin/sh
# usage: regen.sh [workdir]
# Rebuild every ground-truth dump from the demo images and regenerate
# src/v2hostfpu_tables.h. Needs gcc -m32, python3 and the depacked images
# (oracle/images.sh -> fidelity/images/*.bin). Writes gt_*, out_*.txt and
# tbl_*.json into workdir (default: a fresh mktemp dir; delete afterwards,
# out_*.txt is ~100 MB in total).
set -e
D=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$D/../.." && pwd)
W=${1:-$(mktemp -d)}
mkdir -p "$W"; cd "$W"
IMG=${V2_IMAGES:-$R/fidelity/images}
SONGS=$R/corpus/embedded
# name  image  song  control words (the host CW each demo ran its set code under;
# candytron additionally under 1e3f for PC53_CHOP_V5, and 027f/1e3f/143f are
# cross-checks of the other variants)
for row in \
    "candytron candytron candytron 143f,1e3f,027f" \
    "kkrieger kkrieger kkrieger 143f" \
    "fr014 fr014 fr014 1e3f" \
    "flybye flybye flybye 1e3f" \
    "12dolls 12dolls 12dolls 027f" \
    "brullwurfel brullwurfel brullwurfel 1e3f"; do
    set -- $row
    sh "$D/build.sh" "$1"
    "./gt_$1" "$IMG/$2.bin" "$SONGS/$3.v2m" "out_$1.txt" "$4"
    python3 "$D/analyze.py" "$1"
done
python3 "$R/toolkit/gen_hostfpu_tables.py" tbl_candytron.json tbl_kkrieger.json \
    tbl_fr014.json tbl_flybye.json tbl_12dolls.json tbl_brullwurfel.json \
    -o "${V2_TABLES_OUT:-$R/src/v2hostfpu_tables.h}"
echo "workdir: $W"
