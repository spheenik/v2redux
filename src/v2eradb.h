// v2eradb -- accurate Era::Auto() resolution via format-version default +
//            verified sha256_nospeech exception table.
//
// Format version alone under-resolves two real-world build families:
//   1. Format v5: 59/60 ripped v5 demos and 263/274 Modland v5 files run on
//      the 2004+ fastsin/fastatan engine (`eras::kkrieger2004`), while only a
//      small set of 2002-2003 pre-kkrieger Farbrausch releases (fr-030
//      Candytron, fr-028 Brullwurfel, fr-024/027/029, etc.) use the native
//      fsin/fpatan `eras::candytron` engine.
//   2. Format v6: standard public releases use `eras::release2004`, while 5
//      known Werkkzeug3 / tidex / fr-048 / fr-052 / ELEKTROSPACK / Short Stuff
//      tracks ship the pre-Moog, pre-DCF, POLY=32 `eras::werkkzeug3` hybrid
//      (two of them compiled without Ronan).
//
// Resolution order for `Era::Auto()`:
//   1. Hash raw v2m bytes `[0 .. nospeechSize)` (up to the end of the patch
//      block, invariant to stripped/reattached speech trailers) with SHA-256
//      and look up `kEraExceptions[]`.
//   2. Otherwise: format v5 defaults to `eras::kkrieger2004`; all other
//      versions resolve to `Era::v(detectedVersion)`.

#ifndef V2ERADB_H_
#define V2ERADB_H_

#include "v2eras.h"
#include "v2sha256.h"

namespace v2redux {
namespace detail {

struct EraException {
  const char *sha256Hex; // 64 lowercase hex chars of sha256_nospeech
  Era era;
};

inline constexpr Era kWerkkzeug3NoRonan =
    eras::werkkzeug3.with(DELTA_NO_RONAN_CHANNEL, Era::Old);

// Verified sha256_nospeech exception table (18 entries):
//   - 13 early pre-2004 format-v5 Farbrausch songs using eras::candytron
//   -  5 format-v6 hybrid songs using eras::werkkzeug3 (2 without Ronan)
inline constexpr EraException kEraExceptions[] = {
  // --- v5 pre-2004 native-fsin/fpatan (eras::candytron) --------------------
  // V2/KB/fr-030 candytron - josie (final).v2m / demo #3319 / corpus candytron
  { "435908cc6e3bf54ea75e799351d4d9497ddb7a706d42a0f4ec24f03fc8d50d05", eras::candytron },
  // V2/KB/fr-030 candytron - josie.v2m (alt/party)
  { "58985f2b89d806f8a2392a24cabe4276c75316711acd12116573eec690a10477", eras::candytron },
  // corpus/embedded/brullwurfel.v2m (fr-028, 2002-09)
  { "c1dba404c8c7cef090cc834f78d14b8927eb958f8a02d593d6941f01afd16524", eras::candytron },
  // corpus/embedded/fr022_final.v2m (fr-022: ein.schlag)
  { "4ce6bfb2bf0034991c1bf092b888c1d603812b2a747d40981daa5caa4e1de9a3", eras::candytron },
  // V2/KB/fr-024 welcome to ... (breakpoint 2003).v2m / corpus fr024
  { "47e8e1fef57875b68ec7f83a0a3dfcaa99c36e4f485e1d055775f4052cc29103", eras::candytron },
  // V2/Wayfinder/fr-027 out of the blue.v2m / corpus fr027
  { "8f790c6f848639be744a8e898024c87e5807de67f3e6be39baf8a7efb999d6c4", eras::candytron },
  // V2/Wayfinder/fr-029 dopplerdefekt.v2m / corpus fr029
  { "3ac8e1d03ec120ea5f5c3b97e6d449accf87b6dbaf8b8853935ac4293ecf02dc", eras::candytron },
  // V2/KB/fr-011 picknick in the meadows (brullwurfel edition).v2m
  { "4d832c6bf11b731fe737f7634dd43012d3b842bafc550a9c4eb0c9fd29321895", eras::candytron },
  // V2/KB/fr-013 flybye - loader (brullwurfel edition).v2m
  { "7552d17ab21ded30329a3773cbd3b7c1150b7258d187c7792aa38cb82153e9e3", eras::candytron },
  // V2/KB/fr-013 flybye - main (brullwurfel edition).v2m
  { "7e1bd8f6ddd1cc735699a20a5f215336815daf08b695a5fc068aacadd31d61ac", eras::candytron },
  // V2/Wayfinder/fr-014 garbage collection - main (brullwurfel edition).v2m
  { "9ab4e1bce8a11a4c9bda54b28c5fcfd5131631ea00168ddc14e30859bc3eca1e", eras::candytron },
  // V2/Wayfinder/fr-021 (unreleased) - main.v2m
  { "0a44163441f4e8774519ef30caa4a227b252d8b0bbfbb26f1c66587c55a51236", eras::candytron },
  // V2/Yoda/fr-minus-03.2 rausch-o-mat.v2m
  { "38987919927d02f1675703d816437591878a02ff8eaaff914ad3e4a41433947c", eras::candytron },

  // --- v6 Werkkzeug3 / tidex hybrids (eras::werkkzeug3) --------------------
  // V2/Groovemasta 04/elektrospack.v2m / demo #2716 (8f33b0abf340, Ronan ON)
  { "edd4c4bbcb9f30b0767402916961095648b8b797e299ac47b652b2961213897f", eras::werkkzeug3 },
  // V2/Wayfinder/short stuff.v2m / demo #3940 (6447b96ad9d4, Ronan ON)
  { "9d80fd9ece718e2b5cfb4bbc9b8e987144e9f3611b0f69c684618c70aa7252f6", eras::werkkzeug3 },
  // V2/Quickyman/tristar bp2008 - unsuspecting.v2m / demo #4824 (8f33b0abf340, Ronan ON)
  { "42b86a232715ead6dbd7e4d1e34e8ddc542b0acf405bcc462fb50ab1934f433c", eras::werkkzeug3 },
  // V2/Wayfinder/fr-052 platinum.v2m / demo #54286 (1a0732f9b106, Ronan OFF)
  { "f27703f59238bf4051e230bdfda1de5dcb37e42f414ae5e68e38c2bad33675d5", kWerkkzeug3NoRonan },
  // V2/Melwyn/fr-048 precision.v2m / demo #82694 (1a0732f9b106, Ronan OFF)
  { "b616826cd4144f47da6f38798a4b51ca3afe8e0d75520054f52720149130fe01", kWerkkzeug3NoRonan },
};

inline bool lookupEraByDigest(const uint8_t digest[32], Era &out)
{
  for (const EraException &e : kEraExceptions) {
    if (hexEqualsDigest(e.sha256Hex, digest) && behaviorVersionValid(e.era.base)) {
      out = e.era;
      return true;
    }
  }
  return false;
}

inline Era resolveAutoEra(int detectedVersion, const void *rawV2m, size_t nospeechSize)
{
  if (rawV2m && nospeechSize > 0) {
    uint8_t digest[32];
    sha256(rawV2m, nospeechSize, digest);
    Era matched = Era::Auto();
    if (lookupEraByDigest(digest, matched))
      return matched;
  }
  if (detectedVersion == 5)
    return eras::kkrieger2004;
  return Era::v(detectedVersion);
}

} // namespace detail
} // namespace v2redux

#endif // V2ERADB_H_
