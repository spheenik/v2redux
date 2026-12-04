# corpus/embedded: songs carved from the demo binaries

Each file is the V2M embedded in its demo binary, carved unmodified at its
native format version. To reproduce one, put the source zip from the table in a
directory, then run `oracle/depack/era unpack <exe> <image.bin>` followed by
`oracle/depack/era carve <image.bin> --extract 0 --out <song.v2m>`. Zip origins
and full sha256 are in [oracle/SOURCES.md](../../oracle/SOURCES.md); `images.sh`
does the unpacking for the sweep demos. The format column is the V2M format
version ([glossary](../../docs/ACCURACY.md#glossary)).

| file | format | demo | source release (sha256) | v2m sha256 | note |
| --- | --- | --- | --- | --- | --- |
| `fr08.v2m` | v0 | fr-08 .the .product (final) | `fr08_final.zip` `12a3a2099555…` | `36e0546d709cca86…` |  |
| `flybye.v2m` | v1 | fr-013 flybye (unofficial) | `fr013_unoff.zip` `60b203067426…` | `1ebaf51d6e71ad44…` |  |
| `fr014.v2m` | v3 | fr-014 mark&sweep | `fr014.zip` `ea7f2d3a506e…` | `d505ce35fd29528f…` |  |
| `farbomat.v2m` | v3 | fr-minus-03 farbomat (party) | `fr-minus-03-party.zip` `4a7e7b5b941e…` | `87ac3a7cbb56e01d…` | the aplib stub stops early (`eip=0x40000c`), but the image is valid and `era carve` recovers the one 9-channel song |
| `fr022_party.v2m` | v3 | fr-022 ein schlag (ms2002 party) | `fr-022.zip` `54ca9808bc26…` | `a7b279bb95d92334…` |  |
| `fr019.v2m` | v4 | fr-019 poem to a horse (ms2002 party) | `fr019_party.zip` `1fa7e27a8989…` | `9c7e7e07bead2067…` |  |
| `brullwurfel.v2m` | v5 | fr-028 brüllwürfel (musicdisk) | `fr-028.zip` `2dfa53e5c470…` | `75a6192810da581e…` |  |
| `brullwurfel_b1.v2m` | v5 | fr-028 brüllwürfel, disk song b1 (fr08 main re-export; the only song with the song-table flag set) | `fr-028.zip` `2dfa53e5c470…` | `1590f796ee982c6f…` | carved from the unpacked image, not a demo-embedded song |
| `brullwurfel_b11.v2m` | v5 | fr-028 brüllwürfel, disk song b11 (fr-021 unreleased; image offset 0x4bb960, not in the disk's song table; the only real song with channel comp RMS + MONO) | `fr-028.zip` `2dfa53e5c470…` | `2b65587ccf434739…` | carved from the unpacked image (`era carve --extract 11`), not a demo-embedded song; `brullwurfel` + PC53 chop via hash DB |
| `candytron.v2m` | v5 | fr-030 candytron (final == party) | `fr-030_candytron_final.zip` `3e1b7ae4577c…` | `5bf17fb8d58d608c…` |  |
| `fr022_final.v2m` | v5 | fr-022 ein schlag (final) | `fr-022_final.zip` `2774a44e0401…` | `54c5b6982be94402…` | early-v5 old core, `eras::fr022` (docs/ACCURACY.md#early-v5-old-core) |
| `fr024.v2m` | v5 | fr-024 | `fr024.zip` `eeffa806d154…` | `0d2ae1f73a1f6841…` |  |
| `fr027.v2m` | v5 | fr-027 out of the blue | `fr-027_final.zip` `43f24097262f…` | `3aa68bf67800b9a4…` | early-v5 old core, `eras::fr022` (docs/ACCURACY.md#early-v5-old-core) |
| `fr029.v2m` | v5 | fr-029 | `fr029.zip` `4d6584d61ebb…` | `eb33d567ab798534…` |  |
| `kkrieger.v2m` | v5 | .kkrieger (beta) | `kkrieger-beta.zip` `0de0b9abafd7…` | `a497ccb3c4626d5b…` |  |
| `12dolls.v2m` | v5 | 12 dolls for a december moon (Breakpoint 2005) | `dlz-dlls.zip` `6da61485f596…` | `792a4e7549dc6f0f…` | Dalezy / Scoopex & Triad (UPX exec-music, Win32 default CW `0x027f`) |
| `pzero_fr044.v2m` | v5 | fr-044 patient zero (Simulaatio 2005, music Melwyn + LB) | `fr-044_patient_zero.zip` `96f23211cd19…` | `dbf9f5bc39b85fc2…` | kkrunchy_k7, image base 0x7d0000; `era unpack` + `era carve --extract 0`; `kkrieger2004` + PC24 nearest |
| `debris_fr041.v2m` | v6 | fr-041 debris (Breakpoint 2007, soundtrack ronny, synth kb) | `fr-041_debris.zip` `7cb0ffda6588…` | `33cc9ef1ad41…` | kkrunchy_k7, image base 0x790000 (unpack ~100 s); byte-identical to fr_public `werkkzeug3/data/debris/debris_ost.v2m`; `release2004` + `DELTA_RDTSC_SEED` old + PC24 nearest (hash DB) |

`../pzero_new.v2m` and `../v2_zeitmaschine_new.v2m` are format v6 songs, the
version the public `synth.asm` implements (`release2004` era). They are not
part of this table. `pzero_new.v2m` is a v6 conversion of fr-044's song (the
`pzero_fr044.v2m` above is the original); it is checked against the public
`synth.asm` only. `v2_zeitmaschine_new.v2m` has an unknown origin (it is in
the fr_public initial commit, a Leonard Ritter test module) and is also checked
against `synth.asm` only.

Not carvable: fr-011 and fr-020, whose packers `era unpack` does not handle.
fr-036 zeitmaschine unpacks fine but contains no V2M (its soundtrack is Ogg
Vorbis). Format v2 has no known song.
