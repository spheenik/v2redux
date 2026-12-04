#!/bin/sh
# Regenerate the depacked demo images the oracles need, from the original demo
# zips, using only oracle/depack (static Unicorn emulation of the packer stub;
# no Wine). Needs python3 + unicorn + capstone, `unzip` and `md5sum`.
# usage: oracle/images.sh [outdir]
#   env ZIPDIR  directory holding the demo zips. Default: your XDG download
#                directory (`xdg-user-dir DOWNLOAD`, else ~/downloads) if it
#                exists, else <repo>/oracle/zips/ (gitignored). The six fetchable
#                zips are also looked up in oracle/zips/. images.sh never creates
#                anything in $HOME or in the download directory.
#   env FETCH=1 download the six missing optional third-party zips (spark,
#                spherical, scottie, to-ma-to.exe, applied mediocrity, muddle) from scene.org into
#                <repo>/oracle/zips/, or into ZIPDIR if you set it explicitly
#   env IMG_OUT output dir (default <repo>/fidelity/images; arg overrides)
# Zip provenance + sha256: oracle/SOURCES.md. The zips and images are third-party
# code and are never committed. Every produced image is md5-checked against the
# value the oracles were validated with; a mismatch aborts. brullwurfel
# (fr-028.zip), 12dolls (dlz-dlls.zip), ino (quite_ino_afterparty.zip), fr-044
# (fr-044_patient_zero.zip) and fr-041 (fr-041_debris.zip) are
# produced last and are optional (as are fr-022 final, fr-027, fr-022 party and farbomat).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
# Zips are looked up in ZIPDIR; unless set explicitly that is the XDG download
# directory when it exists, else the repo-local, gitignored oracle/zips/.
# FETCH=1 only ever writes to an explicit ZIPDIR or oracle/zips/.
LOCALZIPS=$HERE/zips
if [ -n "${ZIPDIR:-}" ]; then
    FETCHDIR=$ZIPDIR
else
    ZIPDIR=$(xdg-user-dir DOWNLOAD 2>/dev/null || echo "$HOME/downloads")
    [ -d "$ZIPDIR" ] || ZIPDIR=$LOCALZIPS
    FETCHDIR=$LOCALZIPS
fi
OUT=${1:-${IMG_OUT:-$HERE/../fidelity/images}}
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

check() {   # name expected-md5
    got=$(md5sum "$OUT/$1.bin" | cut -d' ' -f1)
    if [ "$got" != "$2" ]; then
        echo "images.sh: MD5 MISMATCH for $1.bin: got $got, expected $2" >&2
        exit 1
    fi
    echo "ok  $1.bin  $got"
}
need() {    # zip
    if [ ! -f "$ZIPDIR/$1" ]; then
        echo "images.sh: missing $ZIPDIR/$1 (see oracle/SOURCES.md for where to get it; set ZIPDIR)" >&2
        exit 1
    fi
}

# name  zip  exe-inside-zip  expected-md5
for row in \
    "fr08 fr08_final.zip fr08v101.exe 2c1ebe7efac1000ba9a4be86f38c55b1" \
    "flybye fr013_unoff.zip flybye.exe 8518a9df1133af7269a13bc4b7d57a3a" \
    "fr014 fr014.zip mark&sweep.exe 7a58590e9a157ec8cd48ba7d2bd393c5" \
    "fr019 fr019_party.zip fr-019-party-b.exe 887423685612f2909be4deb76ecf64d4" \
    "candytron fr-030_candytron_final.zip fr030-candytron-final-101.exe 02a860c393f4d634c18a2ae68e2248de"; do
    set -- $row
    need "$2"
    mkdir -p "$TMP/$1"
    unzip -oq "$ZIPDIR/$2" "$3" -d "$TMP/$1"
    python3 -I "$HERE/depack/era" unpack "$TMP/$1/$3" "$OUT/$1.bin"
    check "$1" "$4"
done
# kkrieger-beta uses the newer kkrunchy_k7 (split-stream filter): own unpacker,
# image base 0x7c0000.
need kkrieger-beta.zip
mkdir -p "$TMP/kk"
unzip -oq "$ZIPDIR/kkrieger-beta.zip" pno0001.exe -d "$TMP/kk"
python3 -I "$HERE/depack/kkr_unpack.py" "$TMP/kk/pno0001.exe" "$OUT/kkrieger.bin"
check kkrieger 6048eecafd410c70a67136ad66dc4cbf

# optional: 12 dolls for a december moon (dlz-dlls.zip); the sweep wants it but
# a missing zip must not stop the mandatory images above from being built
if [ -f "$ZIPDIR/dlz-dlls.zip" ]; then
    mkdir -p "$TMP/12dolls"
    unzip -oq "$ZIPDIR/dlz-dlls.zip" dalezy_-_12_dolls_for_a_december_moon.exe -d "$TMP/12dolls"
    python3 -I "$HERE/depack/era" unpack "$TMP/12dolls/dalezy_-_12_dolls_for_a_december_moon.exe" "$OUT/12dolls.bin"
    check 12dolls a61f189df9f70db64147f81ba305b346
else
    echo "images.sh: WARNING: $ZIPDIR/dlz-dlls.zip missing, skipping 12dolls.bin (optional; see oracle/SOURCES.md)" >&2
fi

# optional: Quite "ino" (Werkkzeug1, PC64_CHOP; quite_ino_afterparty.zip). The
# sweep wants ino.bin plus the song shipped beside the exe (ino.v2m, a copy of
# preston_-_ino.v2m; third-party, stays untracked in fidelity/images/).
if [ -f "$ZIPDIR/quite_ino_afterparty.zip" ]; then
    mkdir -p "$TMP/ino"
    unzip -oq "$ZIPDIR/quite_ino_afterparty.zip" ino_party_16x9.exe preston_-_ino.v2m -d "$TMP/ino"
    got=$(md5sum "$TMP/ino/ino_party_16x9.exe" | cut -d' ' -f1)
    if [ "$got" != f9c4daa6a955f37c15c2d55e91ee5b86 ]; then
        echo "images.sh: MD5 MISMATCH for ino_party_16x9.exe: got $got" >&2; exit 1
    fi
    python3 -I "$HERE/depack/era" unpack "$TMP/ino/ino_party_16x9.exe" "$OUT/ino.bin"
    check ino d3112c881df89ad483be58d63df65785
    cp "$TMP/ino/preston_-_ino.v2m" "$OUT/ino.v2m"
    got=$(md5sum "$OUT/ino.v2m" | cut -d' ' -f1)
    if [ "$got" != "f6d6021a4846aef93442c4c087ce7f75" ]; then
        echo "images.sh: MD5 MISMATCH for ino.v2m: got $got, expected f6d6021a4846aef93442c4c087ce7f75" >&2; exit 1
    fi
    echo "ok  ino.v2m  $got"
else
    echo "images.sh: WARNING: $ZIPDIR/quite_ino_afterparty.zip missing, skipping ino.bin (optional; see oracle/SOURCES.md)" >&2
fi

# optional: fr-044 patient zero (fr-044_patient_zero.zip; kkrunchy_k7 but the generic
# `era unpack` stub run yields the coherent image, base 0x7d0000). The carved song must
# be the corpus file corpus/embedded/pzero_fr044.v2m.
if [ -f "$ZIPDIR/fr-044_patient_zero.zip" ]; then
    mkdir -p "$TMP/fr044"
    unzip -oq "$ZIPDIR/fr-044_patient_zero.zip" fr-044_patient_zero.exe -d "$TMP/fr044"
    got=$(md5sum "$TMP/fr044/fr-044_patient_zero.exe" | cut -d' ' -f1)
    if [ "$got" != c924b0767a7a32a6347de4cd0776af20 ]; then
        echo "images.sh: MD5 MISMATCH for fr-044_patient_zero.exe: got $got" >&2; exit 1
    fi
    python3 -I "$HERE/depack/era" unpack "$TMP/fr044/fr-044_patient_zero.exe" "$OUT/fr044.bin" || true   # stub-stop exit is normal; md5 below decides
    check fr044 16b36aa764852d946b48487fb7dfaa02
    python3 -I "$HERE/depack/era" carve "$OUT/fr044.bin" --extract 0 --out "$TMP/fr044.v2m" >/dev/null
    got=$(md5sum "$TMP/fr044.v2m" | cut -d' ' -f1)
    if [ "$got" != 6992bc2266996d7e1ed4d1a4c38ae282 ]; then
        echo "images.sh: MD5 MISMATCH for carved fr044.v2m: got $got" >&2; exit 1
    fi
    echo "ok  fr044.v2m (carved)  $got"
else
    echo "images.sh: WARNING: $ZIPDIR/fr-044_patient_zero.zip missing, skipping fr044.bin (optional; see oracle/SOURCES.md)" >&2
fi

# optional: fr-041 debris (fr-041_debris.zip; kkrunchy_k7, image base 0x790000; the
# `era unpack` stub run takes ~100 s). The carved song must be corpus/embedded/debris_fr041.v2m.
if [ -f "$ZIPDIR/fr-041_debris.zip" ]; then
    mkdir -p "$TMP/fr041"
    unzip -oq "$ZIPDIR/fr-041_debris.zip" fr-041_debris.exe -d "$TMP/fr041"
    got=$(md5sum "$TMP/fr041/fr-041_debris.exe" | cut -d' ' -f1)
    if [ "$got" != ddb0c88e087f0f55d506a1ecccac8df2 ]; then
        echo "images.sh: MD5 MISMATCH for fr-041_debris.exe: got $got" >&2; exit 1
    fi
    python3 -I "$HERE/depack/era" unpack "$TMP/fr041/fr-041_debris.exe" "$OUT/fr041.bin" || true   # stub-stop exit is normal; md5 below decides
    check fr041 8ee21ddce5f728af476bd66f2c759525
    python3 -I "$HERE/depack/era" carve "$OUT/fr041.bin" --extract 0 --out "$TMP/fr041.v2m" >/dev/null
    got=$(md5sum "$TMP/fr041.v2m" | cut -d' ' -f1)
    if [ "$got" != 71be21aa3a98eee8de733d3661dfa559 ]; then
        echo "images.sh: MD5 MISMATCH for carved fr041.v2m: got $got" >&2; exit 1
    fi
    echo "ok  fr041.v2m (carved)  $got"
else
    echo "images.sh: WARNING: $ZIPDIR/fr-041_debris.zip missing, skipping fr041.bin (optional; see oracle/SOURCES.md)" >&2
fi

# optional: the early-v5 old-core demos fr-022 final (fr-022_final.zip) and
# fr-027 (fr-027_final.zip); the sweep renders them through run_generic.py.
for row in \
    "fr022 fr-022_final.zip fr-022.exe 238c1b3505cf2e7b8eff5c174620b9ad" \
    "fr027 fr-027_final.zip fr-027.exe 6203de64e5107f561b073c44a212abe7"; do
    set -- $row
    if [ -f "$ZIPDIR/$2" ]; then
        mkdir -p "$TMP/$1"
        unzip -oq "$ZIPDIR/$2" "$3" -d "$TMP/$1"
        python3 -I "$HERE/depack/era" unpack "$TMP/$1/$3" "$OUT/$1.bin" || true   # stub-stop exit is normal; md5 below decides
        check "$1" "$4"
    else
        echo "images.sh: WARNING: $ZIPDIR/$2 missing, skipping $1.bin (optional; see oracle/SOURCES.md)" >&2
    fi
done

# optional: the v3 party versions fr-022 (fr-022.zip) and fr-minus-03 farbomat
# (fr-minus-03-party.zip), and the v5 fr-024 / fr-029 (fr024.zip, fr029.zip). Besides the image, the carved song must be the
# corpus file (md5 of corpus/embedded/<name>.v2m).
for row in \
    "fr022_party fr-022.zip fr-022.exe e2f1c5e8cd6677ca06dadf8ea0c202d9 c9d89f3d977955a1f36e49048872bae2 98c881e365b5a8ad288105468b30bb27" \
    "farbomat fr-minus-03-party.zip fr-minus-03-party.exe 725fa004f47a1498475d10f244ef3e29 baaca2350c4edf94f22caac795bc4399 2fc58ca4aab3b7dbe55983a36147b2cd" \
    "fr024 fr024.zip fr024.exe c8039e8ce0ee7b65d6561bfeaeecd6fb 494035fd00dbdae8aaa7ae3dd3c85211 f78e273f2934cb8856dc458467f69e3e" \
    "fr029 fr029.zip fr029.exe 002820fa02b666c3c2b9346324067f6c 3c93fa4774f101b0f6b0b1443540b9fc bfefef98989d463ef84452f2b72055a5"; do
    set -- $row
    if [ -f "$ZIPDIR/$2" ]; then
        mkdir -p "$TMP/$1"
        unzip -oq "$ZIPDIR/$2" "$3" -d "$TMP/$1"
        got=$(md5sum "$TMP/$1/$3" | cut -d' ' -f1)
        if [ "$got" != "$4" ]; then
            echo "images.sh: MD5 MISMATCH for $3: got $got, expected $4" >&2; exit 1
        fi
        python3 -I "$HERE/depack/era" unpack "$TMP/$1/$3" "$OUT/$1.bin" || true   # stub-stop exit is normal; md5 below decides
        check "$1" "$5"
        python3 -I "$HERE/depack/era" carve "$OUT/$1.bin" --extract 0 --out "$TMP/$1.v2m" >/dev/null
        got=$(md5sum "$TMP/$1.v2m" | cut -d' ' -f1)
        if [ "$got" != "$6" ]; then
            echo "images.sh: MD5 MISMATCH for carved $1.v2m: got $got, expected $6" >&2; exit 1
        fi
        echo "ok  $1.v2m (carved)  $got"
    else
        echo "images.sh: WARNING: $ZIPDIR/$2 missing, skipping $1.bin (optional; see oracle/SOURCES.md)" >&2
    fi
done

# optional: brullwurfel (v5 Rosetta oracle only; not needed by the sweep)
if [ -f "$ZIPDIR/fr-028.zip" ]; then
    mkdir -p "$TMP/brullwurfel"
    unzip -oq "$ZIPDIR/fr-028.zip" Brullwurfel.exe -d "$TMP/brullwurfel"
    python3 -I "$HERE/depack/era" unpack "$TMP/brullwurfel/Brullwurfel.exe" "$OUT/brullwurfel.bin"
    check brullwurfel a2952d63fc7ed7822ee0ac3bb96f73fa
else
    echo "images.sh: WARNING: $ZIPDIR/fr-028.zip missing, skipping brullwurfel.bin (optional; see oracle/SOURCES.md)" >&2
fi
# optional: third-party 1.5-core productions (regression coverage for features
# that only they exercise; oracle/SOURCES.md has the provenance). Each yields
# <name>.bin plus the carved song <name>.v2m (third-party, untracked). FETCH=1
# downloads a missing zip from scene.org (sha256-pinned) into oracle/zips/ (or an
# explicit ZIPDIR); the found/fetched file's path is left in ZF.
fetch() {   # zip sha256 scene.org-path
    ZF=$ZIPDIR/$1
    [ -f "$ZF" ] && return 0
    ZF=$FETCHDIR/$1
    [ -f "$ZF" ] && return 0
    [ "${FETCH:-0}" = 1 ] || return 1
    mkdir -p "$FETCHDIR"
    curl -sfL -m 180 -o "$ZF" "https://files.scene.org/get/$3" || { rm -f "$ZF"; return 1; }
    got=$(sha256sum "$ZF" | cut -d' ' -f1)
    if [ "$got" != "$2" ]; then
        rm -f "$ZF"; echo "images.sh: SHA256 MISMATCH for downloaded $1: got $got" >&2; exit 1
    fi
}
# name zip zip-sha256 scene.org-path exe-in-zip exe-md5 image-md5 carved-md5
# (a zip of "-" means the exe itself is the download)
for row in \
    "spark rbs_spark.zip ddaaa5a9faead0ea1e06a20fe15df18721409bc3e22e86d74afaf472364ef486 parties/2010/evoke10/in64/rbs_spark.zip spark.exe 7e14bdbad3bf6d79c1b4f346abc8b247 3bfbfb7b515913b67fe6da62c3536fcb b362dadd8f0c7cde67eb9a634f1c5e92" \
    "spherical wayfinder-spherical.zip 5f258a189ab4973faa9dbb2a46586e5d9fb92191e415503bbcb8c9c310dfc251 parties/2009/breakpoint09/executable_music/newschool/wayfinder-spherical.zip wayfinder-spherical.exe ac94c7021f7a415d88433b6730fbfb4a 043fc67b259db41ecb973d6775084376 8cd9a41a7530d9cba0a666ad3c85fb08" \
    "scottie scottie_by_nonoil_systemk.zip e2a71c8ac0ac9e305494dc371644b2d119a28eb640c10ec9e77cfc62a1dd9a6f parties/2012/revision12/pc_64k_intro/scottie_by_nonoil_systemk.zip scottie_by_nonoil_systemk/scottie.exe 79bcbafc56b16ef2efeb77e006b71133 7fa1d38c8a5acaa77891c60b148d6092 3774bc27a6fbd9b3fe8712c6a499f2d9" \
    "tomato to-ma-to.exe d3ef7abe060f71a70a929086fdbb0a2413b86c47399a5acb860e304cfc64a2d8 parties/2011/revision11/music_executable_newschool/to-ma-to.exe - a9712661abb7f0bb83c099423d68545b e8ed08c3875332816cc21246e7e21ae0 910f1a508e186b41c3ee2492510df1d6" \
    "applied kakiarts__applied_mediocrity.zip 102ff0d914de64576debd8635a29686505daf5aba63a31ec14d5dcaaf32e4a1f parties/2009/evoke09/in64/kakiarts__applied_mediocrity.zip AppliedMediocrity.exe 4619140203b60a73b89f555321b90bf0 d1bb7dda9846c913bda68d063910365b 737a106375831d5492811ed5ad4eaf92" \
    "muddle muddleintheartificialuniverse.zip 09d8b571b2ba4426c2fdee5d3e5fb7c40e9ea8adfdf201f0506d2ec3c04c3fa5 parties/2006/breakpoint06/in64/muddleintheartificialuniverse.zip MuddleInTheArtificialUniverse/MuddleInTheArtificialUniverse.exe 083dd3d42e02c158789bb0d063280fae 465dc957fca4f04b6bb5a9ea4d4a84c0 367a2a672680ee46c6370c7daccfd55c"; do
    set -- $row
    if fetch "$2" "$3" "$4"; then
        mkdir -p "$TMP/$1"
        if [ "$5" = - ]; then exe="$ZF"; else unzip -oq "$ZF" "$5" -d "$TMP/$1"; exe="$TMP/$1/$5"; fi
        got=$(md5sum "$exe" | cut -d' ' -f1)
        if [ "$got" != "$6" ]; then echo "images.sh: MD5 MISMATCH for $1 exe: got $got, expected $6" >&2; exit 1; fi
        python3 -I "$HERE/depack/era" unpack "$exe" "$OUT/$1.bin"
        check "$1" "$7"
        python3 -I "$HERE/depack/era" carve "$OUT/$1.bin" --extract 0 --out "$OUT/$1.v2m" >/dev/null
        got=$(md5sum "$OUT/$1.v2m" | cut -d' ' -f1)
        if [ "$got" != "$8" ]; then echo "images.sh: MD5 MISMATCH for carved $1.v2m: got $got, expected $8" >&2; exit 1; fi
        echo "ok  $1.v2m (carved)  $got"
    else
        echo "images.sh: WARNING: $2 not found in $ZIPDIR or $FETCHDIR, skipping $1.bin (optional; FETCH=1 downloads it; see oracle/SOURCES.md)" >&2
    fi
done
echo "images in $OUT:"; (cd "$OUT" && md5sum *.bin *.v2m 2>/dev/null)
