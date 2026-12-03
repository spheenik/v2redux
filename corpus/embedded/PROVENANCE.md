# v2m/embedded — genuine songs carved from the demo binaries

The GROUND TRUTH corpus: each file is the V2M **embedded in its demo binary**,
carved with `oracle/depack/era carve <unpacked.bin> --extract 0` at its NATIVE format
version. No converted files — a converted V2M is never a basis for any conclusion.
Reproducible from `~/downloads/<zip>` via `oracle/depack/era unpack` + `era carve`
(the packed release binaries stay out of the repo).

| file | era | demo | source release (sha256) | v2m sha256 | note |
| --- | --- | --- | --- | --- | --- |
| `fr08.v2m` | v0 | fr-08 .the .product (final) | `fr08_final.zip` `12a3a2099555…` | `36e0546d709cca86…` |  |
| `flybye.v2m` | v1 | fr-013 flybye (unofficial) | `fr013_unoff.zip` `60b203067426…` | `1ebaf51d6e71ad44…` |  |
| `fr014.v2m` | v3 | fr-014 mark&sweep | `fr014.zip` `ea7f2d3a506e…` | `d505ce35fd29528f…` |  |
| `farbomat.v2m` | v3 | fr-minus-03 farbomat (party) | `fr-minus-03-party.zip` `4a7e7b5b941e…` | `87ac3a7cbb56e01d…` | author-suggested v2 lead (Tammo, 2026-06); carved = **v3**, not v2 — aplib stub stops early but image+carve valid |
| `fr022_party.v2m` | v3 | fr-022 ein schlag (ms2002 party) | `fr-022.zip` `54ca9808bc26…` | `a7b279bb95d92334…` |  |
| `fr019.v2m` | v4 | fr-019 poem to a horse (ms2002 party) | `fr019_party.zip` `1fa7e27a8989…` | `9c7e7e07bead2067…` |  |
| `brullwurfel.v2m` | v5 | fr-028 brüllwürfel (musicdisk) | `fr-028.zip` `2dfa53e5c470…` | `75a6192810da581e…` |  |
| `candytron.v2m` | v5 | fr-030 candytron (final == party) | `fr-030_candytron_final.zip` `3e1b7ae4577c…` | `5bf17fb8d58d608c…` |  |
| `fr022_final.v2m` | v5 | fr-022 ein schlag (final) | `fr-022_final.zip` `2774a44e0401…` | `54c5b6982be94402…` | early-v5 old-core (renders era-inaccurate, see docs/ACCURACY.md#known-limits) |
| `fr024.v2m` | v5 | fr-024 | `fr024.zip` `eeffa806d154…` | `0d2ae1f73a1f6841…` |  |
| `fr027.v2m` | v5 | fr-027 out of the blue | `fr-027_final.zip` `43f24097262f…` | `3aa68bf67800b9a4…` | early-v5 old-core (renders era-inaccurate, see docs/ACCURACY.md#known-limits) |
| `fr029.v2m` | v5 | fr-029 | `fr029.zip` `4d6584d61ebb…` | `eb33d567ab798534…` |  |
| `kkrieger.v2m` | v5 | .kkrieger (beta) | `kkrieger-beta.zip` `0de0b9abafd7…` | `a497ccb3c4626d5b…` |  |
| `12dolls.v2m` | v5 | 12 dolls for a december moon (Breakpoint 2005) | `dlz-dlls.zip` `6da61485f596…` | `792a4e7549dc6f0f…` | Dalezy / Scoopex & Triad (UPX exec-music, Win32 default CW `0x027f`) |

Not yet carvable (packed-blob / unpack failures): fr-011, fr-020,
fr-036 zeitmaschine (the known-hard ones). fr-minus-03 farbomat is now carved
(above) — its aplib stub stops on an invalid instruction at eip=0x40000c but the
2.75 MB image is already valid and `era carve` recovers the one 9-channel song.
