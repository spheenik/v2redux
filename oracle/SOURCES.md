# Oracle sources: demo zips and depacked images

The oracles run the original demo binaries, which are third-party code and are
never committed. `oracle/images.sh` rebuilds the depacked images from the zips
listed here (default location `~/downloads/`, override with `ZIPDIR`) and
checks each image's md5.

Derived from fr_public `v2/v2m/era-hunt-manifest.md` @17e70ef.
Origin paths are relative to `ftp://ftp.scene.org/pub/`.

## Zips used by `oracle/images.sh`

| zip | bytes | sha256 | exe inside | scene.org origin | image | image md5 |
| --- | --- | --- | --- | --- | --- | --- |
| `fr08_final.zip` | 66454 | `12a3a2099555c31f7235aea409ede4b648b1f4e98b5cdc00fad002f084c543cc` | `fr08v101.exe` | `demos/groups/farbrausch/fr08_final.zip` | `fr08.bin` | `2c1ebe7efac1000ba9a4be86f38c55b1` |
| `fr013_unoff.zip` | 66318 | `60b203067426a68e13bd4c9ee4fc8e0b404ac634931d87206dac8670b9ff852e` | `flybye.exe` | `demos/groups/farbrausch/fr013_unoff.zip` | `flybye.bin` | `8518a9df1133af7269a13bc4b7d57a3a` |
| `fr014.zip` | 53487 | `ea7f2d3a506e447bd4b5b2e777a5c80691ca80939dbe4ffb2b0e33d1fabf99e5` | `mark&sweep.exe` | `demos/groups/farbrausch/` | `fr014.bin` | `7a58590e9a157ec8cd48ba7d2bd393c5` |
| `fr019_party.zip` | 66018 | `1fa7e27a89894df24bfaa404c4a72f8332d6e2df4470b44aee80cbce7e97f818` | `fr-019-party-b.exe` | `parties/2002/mekkasymposium02/in64/` | `fr019.bin` | `887423685612f2909be4deb76ecf64d4` |
| `fr-030_candytron_final.zip` | 69633 | `3e1b7ae4577c24449f71cb1d2585c09135f4768c69510842c7a99fa1d4522184` | `fr030-candytron-final-101.exe` | `demos/groups/farbrausch/fr-030_candytron_final.zip` | `candytron.bin` | `02a860c393f4d634c18a2ae68e2248de` |
| `kkrieger-beta.zip` | 102042 | `0de0b9abafd78cf7f57fb264c7136ace52b2653f5c675574d0f10eda0a654c9f` | `pno0001.exe` | `parties/2004/breakpoint04/96kgame/` | `kkrieger.bin` | `6048eecafd410c70a67136ad66dc4cbf` |
| `dlz-dlls.zip` | 17166 | `6da61485f5969317f58dd2bb160949ab79d3d0f2f8685d27e37a9f7b42292978` | `dalezy_-_12_dolls_for_a_december_moon.exe` | `parties/2005/breakpoint05/executable_music/newstyle/` | `12dolls.bin` | `a61f189df9f70db64147f81ba305b346` |
| `fr-028.zip` (optional, brullwurfel oracle only) | 65353 | `2dfa53e5c4704cff4d38fcaf43be895605b126e77e9ec22376bc869ddb977f09` | `Brullwurfel.exe` | `demos/groups/farbrausch/` | `brullwurfel.bin` | `a2952d63fc7ed7822ee0ac3bb96f73fa` |
| `quite_ino_afterparty.zip` (optional, ino sweep entry) | 886096 | `93efd03ba4b10851bdbf798bc5661541a0d79f925740725a1275bd09124c8370` | `ino_party_16x9.exe` (md5 `f9c4daa6a955f37c15c2d55e91ee5b86`), song `preston_-_ino.v2m` (sha256 `7279feddd14598c3a75212873760d3fa193ed88e9d614ad625eb3de735cabf64`, md5 `f6d6021a4846aef93442c4c087ce7f75` = modland `ino.v2m`; checked by images.sh) | `https://ftp.untergrund.net/users/ized/prods/quite_ino_afterparty.zip` (untergrund.net, not scene.org) | `ino.bin` (+ `ino.v2m`) | `d3112c881df89ad483be58d63df65785` |

Productions: fr08 = fr-08 ".the .product" (2000-12); fr013_unoff = fr-013
flybye (2001-12); fr014 = garbage collection (2001-12); fr019_party =
poemtoahorse party version (2002-03); candytron = fr-030 final-101 (2003-08);
kkrieger-beta = kkrieger beta (2004-04, kkrunchy_k7, image base 0x7c0000);
12dolls = "12 dolls for a december moon" by Dalezy / Scoopex & Triad (2005-03,
Breakpoint 2005 Executable Music Newschool 2nd, UPX);
fr-028 = brullwurfel musicdisk (2002-09);
ino = Quite "ino" (2010-07, Werkkzeug1, packed PE; the `era unpack` stub run ends on an
unmapped fetch but the image is valid, like farbomat).

## Other era-hunt zips (not used by `oracle/images.sh`)

Fetched 2026-06-07 from scene.org for the era-gap sweep; release dates from
pouet.net.

| zip | bytes | sha256 | production | scene.org origin |
| --- | --- | --- | --- | --- |
| `fr011_party.zip` | 42840 | `3397ed4509f4013092c3d14dbbc5b89360c75cdcca8a3ec68edc59051d3d066b` | fr-011 ms2001 invitation (2001-03) | `demos/groups/farbrausch/` |
| `fr-020.zip` | 6483011 | `b7d8da3588ef51cbaf2cdbcf64471050d3a9d79c36372e4ddbc34aa03ace0045` | fr-020 in control (2002-04) | `demos/groups/farbrausch/` |
| `fr-022.zip` | 67134 | `54ca9808bc26c6613a811fdfac65b1a02d391e429084542ed325217026932d6e` | fr-022 ein.schlag party version (2002-03) | `parties/2002/mekkasymposium02/in64/` |
| `fr-022_final.zip` | unknown | unknown | fr-022 ein.schlag final (2002-08) | unknown |
| `fr-027_final.zip` | 47232 | `43f24097262f4bc91b080e036e84d9451b19120df0204e68dc3694305711f563` | fr-027 out of the blue (2002-07) | `demos/groups/farbrausch/` |
| `fr029.zip` | 48973 | `4d6584d61ebb12079bd3b017ef85c9ce9506b4d2280680e3cad543de059a266e` | fr-029 dopplerdefekt (2002-12) | `demos/groups/farbrausch/` |
| `fr-minus-03-2.zip` | 56065 | `bbbbe30ff04b09e5e559b5dc78fef11d5320c30c0a21b2af95ea111ca2c414ec` | fr-minus-03.2 rausch-o-mat (2002-12) | `demos/groups/farbrausch/` |
| `fr024.zip` | 56582 | `eeffa806d154d20c43e5a9524b2d7ecc6cdd368e31601e5e9db950b35b0c3c4e` | fr-024 welcome to... (2003-01) | `demos/groups/farbrausch/` |
| `fr-030_candytron_party.zip` | 66291 | `1cd0e5e0321bffa5ff2601920df1bd119b958e20c90dae1f2ddd28dcc3a37e0e` | fr-030 candytron party version (2003-04) | `demos/groups/farbrausch/` |
| `fr-036-zeitmaschine.zip` | 9951108 | `a321cc0dc88fa6c88007281d27f77b5f862d1880f5acb3173e28060ea3288244` | fr-036 zeitmaschine (2003-12) | `demos/groups/farbrausch/` |
