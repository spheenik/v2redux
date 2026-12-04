# Oracle sources: demo zips and depacked images

The oracles run the original demo binaries, which are third-party code and are
never committed. `oracle/images.sh` rebuilds the depacked images from the zips
listed here (default location: your download directory, `xdg-user-dir DOWNLOAD`, else the repo-local gitignored `oracle/zips/`; override with `ZIPDIR`; `FETCH=1` downloads the six optional third-party zips into `oracle/zips/`, or into `ZIPDIR` if set) and
checks each image's md5.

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
| `fr-044_patient_zero.zip` (optional, fr044 sweep entry) | 65480 | `96f23211cd199c43b2ca4fe09fb6f429c7bff55fd404b9586a68b8437ddb0748` | `fr-044_patient_zero.exe` (md5 `c924b0767a7a32a6347de4cd0776af20`) | `parties/2005/simulaatio05/in64/` | `fr044.bin` | `16b36aa764852d946b48487fb7dfaa02` |
| `fr-041_debris.zip` (optional, fr041 sweep entry) | 183462 | `7cb0ffda6588166ed857bb18cba6329892563e55c63278848969751095cb7eed` | `fr-041_debris.exe` (md5 `ddb0c88e087f0f55d506a1ecccac8df2`) | scene.org `parties/2007/breakpoint07/demo/fr-041_debris.zip` | `fr041.bin` | `8ee21ddce5f728af476bd66f2c759525` |
| `quite_ino_afterparty.zip` (optional, ino sweep entry) | 886096 | `93efd03ba4b10851bdbf798bc5661541a0d79f925740725a1275bd09124c8370` | `ino_party_16x9.exe` (md5 `f9c4daa6a955f37c15c2d55e91ee5b86`), song `preston_-_ino.v2m` (sha256 `7279feddd14598c3a75212873760d3fa193ed88e9d614ad625eb3de735cabf64`, md5 `f6d6021a4846aef93442c4c087ce7f75` = modland `ino.v2m`; checked by images.sh) | `https://ftp.untergrund.net/users/ized/prods/quite_ino_afterparty.zip` (untergrund.net, not scene.org) | `ino.bin` (+ `ino.v2m`) | `d3112c881df89ad483be58d63df65785` |
| `rbs_spark.zip` (optional, `spark` sweep entry) | 66582 | `ddaaa5a9faead0ea1e06a20fe15df18721409bc3e22e86d74afaf472364ef486` | `spark.exe` (md5 `7e14bdbad3bf6d79c1b4f346abc8b247`) | `parties/2010/evoke10/in64/rbs_spark.zip` | `spark.bin` (+ carved `spark.v2m`, md5 `b362dadd8f0c7cde67eb9a634f1c5e92`) | `3bfbfb7b515913b67fe6da62c3536fcb` |
| `wayfinder-spherical.zip` (optional, `spherical` sweep entry) | 18531 | `5f258a189ab4973faa9dbb2a46586e5d9fb92191e415503bbcb8c9c310dfc251` | `wayfinder-spherical.exe` (md5 `ac94c7021f7a415d88433b6730fbfb4a`) | `parties/2009/breakpoint09/executable_music/newschool/wayfinder-spherical.zip` | `spherical.bin` (+ carved `spherical.v2m`, md5 `8cd9a41a7530d9cba0a666ad3c85fb08`) | `043fc67b259db41ecb973d6775084376` |
| `scottie_by_nonoil_systemk.zip` (optional, `scottie` sweep entry) | 98868 | `e2a71c8ac0ac9e305494dc371644b2d119a28eb640c10ec9e77cfc62a1dd9a6f` | `scottie_by_nonoil_systemk/scottie.exe` (md5 `79bcbafc56b16ef2efeb77e006b71133`) | `parties/2012/revision12/pc_64k_intro/scottie_by_nonoil_systemk.zip` | `scottie.bin` (+ carved `scottie.v2m`, md5 `3774bc27a6fbd9b3fe8712c6a499f2d9`) | `7fa1d38c8a5acaa77891c60b148d6092` |
| `to-ma-to.exe` (optional, `tomato` sweep entry; the exe is the download, no zip) | 16896 | `d3ef7abe060f71a70a929086fdbb0a2413b86c47399a5acb860e304cfc64a2d8` | `to-ma-to.exe` (md5 `a9712661abb7f0bb83c099423d68545b`) | `parties/2011/revision11/music_executable_newschool/to-ma-to.exe` | `tomato.bin` (+ carved `tomato.v2m`, md5 `910f1a508e186b41c3ee2492510df1d6`) | `e8ed08c3875332816cc21246e7e21ae0` |
| `kakiarts__applied_mediocrity.zip` (optional, `applied` sweep entry) | 58358 | `102ff0d914de64576debd8635a29686505daf5aba63a31ec14d5dcaaf32e4a1f` | `AppliedMediocrity.exe` (md5 `4619140203b60a73b89f555321b90bf0`) | `parties/2009/evoke09/in64/kakiarts__applied_mediocrity.zip` | `applied.bin` (+ carved `applied.v2m`, md5 `737a106375831d5492811ed5ad4eaf92`) | `d1bb7dda9846c913bda68d063910365b` |
| `muddleintheartificialuniverse.zip` (optional, `muddle` sweep entry) | 68178 | `09d8b571b2ba4426c2fdee5d3e5fb7c40e9ea8adfdf201f0506d2ec3c04c3fa5` | `MuddleInTheArtificialUniverse/MuddleInTheArtificialUniverse.exe` (md5 `083dd3d42e02c158789bb0d063280fae`) | `parties/2006/breakpoint06/in64/muddleintheartificialuniverse.zip` | `muddle.bin` (+ carved `muddle.v2m`, md5 `367a2a672680ee46c6370c7daccfd55c`) | `465dc957fca4f04b6bb5a9ea4d4a84c0` |

Productions: fr08 = fr-08 ".the .product" (2000-12); fr013_unoff = fr-013
flybye (2001-12); fr014 = garbage collection (2001-12); fr019_party =
poemtoahorse party version (2002-03); candytron = fr-030 final-101 (2003-08);
kkrieger-beta = kkrieger beta (2004-04, kkrunchy_k7, image base 0x7c0000);
12dolls = "12 dolls for a december moon" by Dalezy / Scoopex & Triad (2005-03,
Breakpoint 2005 Executable Music Newschool 2nd, UPX);
fr-028 = brullwurfel musicdisk (2002-09);
fr-044 = patient zero (2005-06, Simulaatio 2005 in64, music Melwyn + LB; kkrunchy_k7, image base 0x7d0000);
fr-041 = debris (2007-04, Breakpoint 2007; kkrunchy_k7, image base 0x790000; soundtrack ronny, synth kb; `era unpack` takes ~100 s);
ino = Quite "ino" (2010-07, Werkkzeug1, packed PE; the `era unpack` stub run ends on an
unmapped fetch but the image is valid);
spark = Rebels (Teo), Evoke 2010 PC 64K 2nd; spherical = wayfinder, Breakpoint 2009 Exe Music
Newschool 3rd; scottie = Nonoil and System K (music Machia), Revision 2012 PC 64K 6th; TO-MA-TO
= Plush (music Map + Dgazz), Revision 2011 Exe Music Newschool 14th. The first four ship the public V2
1.5 core (format v6); they cover S&H LFO, Aux B, Moog, keysync and the global compressor.
applied = Applied Mediocrity by KakiArts (code KeyJ, music Tristan), Evoke 2009 PC 64K 1st; public
1.5 core (`release2004`), covers the light CC4 Ronan reset, the fist pow and the ch7 Moog HP.
muddle = muddle in the artificial universe by Abyss-Connection (music DaFunk), Breakpoint 2006 PC 64K
11th; Werkkzeug1 core (the same synth as ino), covers Ronan under PC64+chop and the xr64 pan law.

## Other corpus zips (not used by `oracle/images.sh`)

Source archives of the remaining songs in `corpus/embedded/`
([PROVENANCE.md](../corpus/embedded/PROVENANCE.md)). Release dates are from pouet.net.

| zip | bytes | sha256 | production | scene.org origin |
| --- | --- | --- | --- | --- |
| `fr-022.zip` | 67134 | `54ca9808bc26c6613a811fdfac65b1a02d391e429084542ed325217026932d6e` | fr-022 ein.schlag party version (2002-03) | `parties/2002/mekkasymposium02/in64/` |
| `fr-022_final.zip` | 66989 | `2774a44e0401ecd767335465e03fdb5e83cf1c3895b101de17dabcc96f8addac` | fr-022 ein.schlag final (2002-08) | not recorded |
| `fr-027_final.zip` | 47232 | `43f24097262f4bc91b080e036e84d9451b19120df0204e68dc3694305711f563` | fr-027 out of the blue (2002-07) | `demos/groups/farbrausch/` |
| `fr029.zip` | 48973 | `4d6584d61ebb12079bd3b017ef85c9ce9506b4d2280680e3cad543de059a266e` | fr-029 dopplerdefekt (2002-12) | `demos/groups/farbrausch/` |
| `fr024.zip` | 56582 | `eeffa806d154d20c43e5a9524b2d7ecc6cdd368e31601e5e9db950b35b0c3c4e` | fr-024 welcome to... (2003-01) | `demos/groups/farbrausch/` |
| `fr-minus-03-party.zip` | 60464 | `4a7e7b5b941eda409964940bb4bc05f26b1f7355b20c0695ad4d36a7ccba215b` | fr-minus-03 farbomat, party version | not recorded |
