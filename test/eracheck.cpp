// eracheck -- verify Era::Auto() resolution, built-in sha256_nospeech exception
// table, and eras::werkkzeug3 behavior through the public Player API.
//
// Usage: eracheck <candytron.v2m> <kkrieger.v2m> <pzero_new.v2m> <12dolls.v2m> <fr027.v2m> <fr022_final.v2m> <fr022_party.v2m> <farbomat.v2m>

#include "../src/v2redux.h"
#include "../src/v2eradb.h"
#include "../src/v2load.h"
#include "../src/v2math.h" // V2_XR_EXACT

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace v2redux;

static int fails = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } \
  } while (0)

static unsigned char *loadFile(const char *path, size_t &lenOut)
{
  FILE *f = fopen(path, "rb");
  if (!f) { printf("cannot open %s\n", path); return nullptr; }
  fseek(f, 0, SEEK_END);
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char *buf = (unsigned char *)malloc((size_t)len);
  if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
    fclose(f); free(buf); return nullptr;
  }
  fclose(f);
  lenOut = (size_t)len;
  return buf;
}

static float *renderFrames(Player &pl, uint32_t frames)
{
  float *buf = (float *)malloc(sizeof(float) * 2u * frames);
  pl.play(0);
  pl.render(buf, frames);
  return buf;
}

int main(int argc, char **argv)
{
  if (argc != 13) {
    printf("usage: %s <candytron.v2m> <kkrieger.v2m> <pzero_new.v2m> <12dolls.v2m> <fr027.v2m> <fr022_final.v2m> <fr022_party.v2m> <farbomat.v2m> <fr024.v2m> <fr029.v2m> <fr044.v2m> <debris_fr041.v2m>\n", argv[0]);
    return 2;
  }

  // 1. NIST FIPS 180-4 SHA-256 self-check
  {
    uint8_t d[32];
    detail::sha256("", 0, d);
    CHECK(detail::hexEqualsDigest(
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", d),
          "sha256(\"\") mismatch");
    detail::sha256("abc", 3, d);
    CHECK(detail::hexEqualsDigest(
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", d),
          "sha256(\"abc\") mismatch");
    const char *msg56 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    detail::sha256(msg56, strlen(msg56), d);
    CHECK(detail::hexEqualsDigest(
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", d),
          "sha256(56-byte boundary) mismatch");
  }

  // 2. Unopened Player reports Era::Auto()
  {
    Player p;
    CHECK(p.era() == Era::Auto(), "unopened Player::era() != Era::Auto()");
  }

  size_t candyLen = 0, kkLen = 0, pzLen = 0;
  unsigned char *candy = loadFile(argv[1], candyLen);
  unsigned char *kk    = loadFile(argv[2], kkLen);
  unsigned char *pz    = loadFile(argv[3], pzLen);
  if (!candy || !kk || !pz) return 2;

  size_t f27Len = 0, f22Len = 0;
  unsigned char *f27 = loadFile(argv[5], f27Len);
  unsigned char *f22 = loadFile(argv[6], f22Len);
  if (!f27 || !f22) return 2;

  const uint32_t kFrames = 44100 * 2; // 2 seconds

#if V2_VER_MIN <= 5 && V2_VER_MAX >= 5
  // 3. v5 exception table: candytron.v2m resolves to eras::candytron under Era::Auto()
  //    and preserves any caller-supplied hostFpu mode.
  {
    Player p, pFpu;
    CHECK(p.open(candy, candyLen, Era::Auto()) == Result::OK, "candytron Auto open failed");
    CHECK(p.fileVersion() == 5, "candytron detected version %d != 5", p.fileVersion());
    CHECK(p.era() == eras::candytron.withHostFpu(HOSTFPU_PC24_DOWN),
          "candytron Auto did not resolve to eras::candytron + PC24_DOWN (DB host mode)");

    // an explicit caller hostFpu wins over the DB's
    CHECK(pFpu.open(candy, candyLen, Era::Auto().withHostFpu(HOSTFPU_PC53_CHOP)) == Result::OK,
          "candytron Auto+hostFpu open failed");
    CHECK(pFpu.era() == eras::candytron.withHostFpu(HOSTFPU_PC53_CHOP),
          "explicit Auto hostFpu did not override the DB mode");
    CHECK(pFpu.era().hostFpu == HOSTFPU_PC53_CHOP, "explicit hostFpu not applied");
  }

  // 4. v5 table hit: kkrieger.v2m has its own table entry and resolves to eras::kkrieger2004 under Era::Auto()
  //    (not the non-table v5 default, v5public); an explicit eras::candytron override still works and renders differently.
  {
    Player pAuto, pCandy;
    CHECK(pAuto.open(kk, kkLen, Era::Auto()) == Result::OK, "kkrieger Auto open failed");
    CHECK(pAuto.fileVersion() == 5, "kkrieger detected version %d != 5", pAuto.fileVersion());
    CHECK(pAuto.era() == eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN),
          "kkrieger Auto did not resolve to eras::kkrieger2004 + PC24_DOWN (DB host mode)");

    CHECK(pCandy.open(kk, kkLen, eras::candytron) == Result::OK, "kkrieger candytron open failed");
    CHECK(pCandy.era() == eras::candytron, "explicit eras::candytron not honored");

    float *bAuto  = renderFrames(pAuto, kFrames);
    float *bCandy = renderFrames(pCandy, kFrames);
    CHECK(memcmp(bAuto, bCandy, sizeof(float) * 2u * kFrames) != 0,
          "kkrieger kkrieger2004 vs candytron render unexpectedly identical");
    free(bAuto); free(bCandy);
  }

  // 4b. the Ronan build shape reaches the render: kkrieger's ch15 speech
  //     rendered with the default shape vs the 12dolls shape (same era and
  //     host x87 mode otherwise) must differ.
  {
    const uint32_t kSpeechFrames = 44100 * 30;
    Era base = eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN);
    Player pDef, p12;
    CHECK(pDef.open(kk, kkLen, base.withRonanShape(RONAN_SHAPE_DEFAULT)) == Result::OK,
          "kkrieger default-shape open failed");
    CHECK(p12.open(kk, kkLen, base.withRonanShape(RONAN_SHAPE_12DOLLS)) == Result::OK,
          "kkrieger 12dolls-shape open failed");
    CHECK(p12.era().ronanShape == RONAN_SHAPE_12DOLLS, "explicit Ronan shape not honored");
    float *bDef = renderFrames(pDef, kSpeechFrames);
    float *b12  = renderFrames(p12, kSpeechFrames);
    CHECK(memcmp(bDef, b12, sizeof(float) * 2u * kSpeechFrames) != 0,
          "Ronan shape DEFAULT vs 12DOLLS render identical -- shape not applied?");
    free(bDef); free(b12);
  }
#endif

#if V2_VER_MIN <= 6 && V2_VER_MAX >= 6
  // 5. v6 default + eras::werkkzeug3 profile verification
  {
    Player pAuto, pWk3a, pWk3b;
    CHECK(pAuto.open(pz, pzLen, Era::Auto()) == Result::OK, "pzero Auto open failed");
    CHECK(pAuto.fileVersion() == 6, "pzero detected version %d != 6", pAuto.fileVersion());
    CHECK(pAuto.era() == eras::release2004, "pzero Auto did not resolve to eras::release2004");

    CHECK(pWk3a.open(pz, pzLen, eras::werkkzeug3) == Result::OK, "pzero werkkzeug3 open failed");
    CHECK(pWk3a.era() == eras::werkkzeug3, "explicit eras::werkkzeug3 not honored");
    CHECK(pWk3b.open(pz, pzLen, eras::werkkzeug3) == Result::OK, "pzero werkkzeug3 reopen failed");

    float *bRel  = renderFrames(pAuto, kFrames);
    float *bWk3a = renderFrames(pWk3a, kFrames);
    float *bWk3b = renderFrames(pWk3b, kFrames);
#if V2_VER_MIN != V2_VER_MAX
    CHECK(memcmp(bRel, bWk3a, sizeof(float) * 2u * kFrames) != 0,
          "pzero werkkzeug3 render identical to release2004");
#endif
    CHECK(memcmp(bWk3a, bWk3b, sizeof(float) * 2u * kFrames) == 0,
          "pzero werkkzeug3 render not deterministic");
    free(bRel); free(bWk3a); free(bWk3b);

    Era wk3NoRonan = eras::werkkzeug3.with(DELTA_NO_RONAN_CHANNEL, Era::Old);
    CHECK(wk3NoRonan.old(DELTA_NO_RONAN_CHANNEL), "werkkzeug3 no-Ronan override failed");
    CHECK(!eras::werkkzeug3.old(DELTA_NO_RONAN_CHANNEL), "werkkzeug3 default Ronan changed");
    CHECK(Era::v(6).with(DELTA_NO_MOOG, Era::New) == Era::v(6),
          "Era::operator== must compare effective behavior");

    // 6. Verify all 5 v6 hybrid entries in kEraExceptions[] (Ronan ON and OFF)
    struct HybridCase { const char *hex; Era expected; const char *label; };
    const HybridCase kHybrids[] = {
      { "edd4c4bbcb9f30b0767402916961095648b8b797e299ac47b652b2961213897f", eras::werkkzeug3, "ELEKTROSPACK" },
      { "9d80fd9ece718e2b5cfb4bbc9b8e987144e9f3611b0f69c684618c70aa7252f6", eras::werkkzeug3, "Short Stuff" },
      { "42b86a232715ead6dbd7e4d1e34e8ddc542b0acf405bcc462fb50ab1934f433c", eras::werkkzeug3, "Unsuspecting" },
      { "f27703f59238bf4051e230bdfda1de5dcb37e42f414ae5e68e38c2bad33675d5", wk3NoRonan,       "fr-052 platinum" },
      { "b616826cd4144f47da6f38798a4b51ca3afe8e0d75520054f52720149130fe01", wk3NoRonan,       "fr-048 Precision" },
    };
    for (const HybridCase &hc : kHybrids) {
      uint8_t dig[32];
      Era got = Era::Auto();
      CHECK(detail::parseHexDigest(hc.hex, dig), "bad hex digest for %s", hc.label);
      CHECK(detail::lookupEraByDigest(dig, got), "missing v6 hybrid exception for %s", hc.label);
      CHECK(got == hc.expected, "wrong era resolved for v6 hybrid %s", hc.label);
    }
    // Non-matching v6 input falls back to eras::release2004
    const char *nonMatch = "not-a-known-v2m-song";
    CHECK(detail::resolveAutoEra(6, nonMatch, strlen(nonMatch)) == eras::release2004,
          "non-matching v6 fallback != release2004");
  }
#endif

#if V2_VER_MIN <= 5 && V2_VER_MAX >= 5
  // 7. v5 fallback: a v5 file that is NOT in the table resolves to
  //    eras::v5public with default host math (kkrieger.v2m above hits its
  //    own table entry, so it does not exercise this path). Also verify
  //    12dolls.v2m resolves to eras::v5public + HOSTFPU_PC53_NEAREST.
  {
    const char *nonMatch = "not-a-known-v2m-song";
    CHECK(detail::resolveAutoEra(5, nonMatch, strlen(nonMatch)) == eras::v5public,
          "non-matching v5 fallback != v5public (default host math)");

    {
      size_t d12Len = 0;
      uint8_t *d12 = loadFile(argv[4], d12Len);
      CHECK(d12 != nullptr, "failed to load %s", argv[4]);
      if (d12) {
        Player p12;
        CHECK(p12.open(d12, d12Len, Era::Auto()) == Result::OK, "12dolls Auto open failed");
        CHECK(p12.era() == eras::v5public.withHostFpu(HOSTFPU_PC53_NEAREST)
                                        .withRonanShape(RONAN_SHAPE_12DOLLS),
              "12dolls Auto did not resolve to eras::v5public + PC53_NEAREST + 12DOLLS Ronan shape");
        CHECK(!p12.era().old(DELTA_RONAN_POW_FIST) && eras::kkrieger2004.old(DELTA_RONAN_POW_FIST),
              "12dolls has the fist Ronan pow, kkrieger2004 the fprem pow");
        CHECK(p12.era().ronanShape == RONAN_SHAPE_12DOLLS, "12dolls Ronan shape not resolved");
        CHECK(strcmp(eraProfileName(p12.era()), "v5public") == 0,
              "12dolls (v5public) profile name '%s'", eraProfileName(p12.era()));
        CHECK(strcmp(hostFpuName(p12.era().hostFpu), "unknown") != 0, "PC53_NEAREST has no name");
        // the shape is a distinct era property (naming / equality)
        CHECK(p12.era() != eras::v5public.withHostFpu(HOSTFPU_PC53_NEAREST),
              "Ronan shape ignored by Era equality");
        CHECK(Era::Auto().ronanShape == RONAN_SHAPE_DEFAULT, "Auto shape != default");
        CHECK(eras::candytron.withRonanShape(RONAN_SHAPE_12DOLLS).withHostFpu(HOSTFPU_PC24_DOWN).ronanShape
                == RONAN_SHAPE_12DOLLS, "withHostFpu dropped the Ronan shape");
        free(d12);
      }
    }
  }
#endif

  // 7b. werkkzeug1 (no voice Note mod source) + the ino DB entry. The song file
  // is not in the repo, so look the digest up directly.
#if V2_VER_MIN == 0 && V2_VER_MAX == 6   // reduced builds collapse the catalog
  {
    CHECK(eras::werkkzeug1.old(DELTA_NO_MODSRC_NOTE), "werkkzeug1 must lack the Note mod source");
    CHECK(!eras::kkrieger2004.old(DELTA_NO_MODSRC_NOTE), "kkrieger2004 must have the Note mod source");
    CHECK(!eras::kkrieger2004.withHostFpu(HOSTFPU_PC53_NEAREST)
               .withRonanShape(RONAN_SHAPE_12DOLLS).old(DELTA_NO_MODSRC_NOTE),
          "12dolls era must have the Note mod source");
    CHECK(eras::candytron.old(DELTA_NO_MODSRC_NOTE), "candytron must lack the Note mod source");
    CHECK(!eras::werkkzeug3.old(DELTA_NO_MODSRC_NOTE), "werkkzeug3 must have the Note mod source");
    CHECK(eras::werkkzeug1.renderFpu == RENDERFPU_PC64_CHOP, "werkkzeug1 must render PC64+chop");
    CHECK(eras::kkrieger2004.renderFpu == RENDERFPU_PC24_NEAREST, "kkrieger2004 renders PC24 nearest");
    CHECK(eras::werkkzeug1 != eras::werkkzeug1.withRenderFpu(RENDERFPU_PC24_NEAREST),
          "renderFpu participates in Era::operator==");
    CHECK(strcmp(eraProfileName(eras::werkkzeug1.withHostFpu(HOSTFPU_PC24_NEAREST)), "werkkzeug1") == 0,
          "werkkzeug1 profile name");
    CHECK(strcmp(eraProfileName(eras::werkkzeug1.withRenderFpu(RENDERFPU_PC24_NEAREST)), "custom") == 0,
          "werkkzeug1 without PC64 chop is custom");
    static const char kInoHex[] = "d7968953047585d7bbc44299aec44c3eb67c46b918510b2ce0f0ae3b6e51ea84";
    uint8_t dg[32];
    for (int i = 0; i < 32; i++) {
      unsigned v = 0;
      sscanf(kInoHex + 2 * i, "%2x", &v);
      dg[i] = (uint8_t)v;
    }
    Era got = Era::Auto();
    const char *lbl = nullptr;
    CHECK(detail::lookupEraByDigest(dg, got, &lbl), "ino digest not in era DB");
    CHECK(got == eras::werkkzeug1.withHostFpu(HOSTFPU_PC24_NEAREST), "ino DB era != werkkzeug1 + PC24_NEAREST");
    CHECK(got.renderFpu == RENDERFPU_PC64_CHOP, "ino render CW must be PC64 chop");
    CHECK(got.hostFpu == HOSTFPU_PC24_NEAREST, "ino hostFpu");
  }
#endif

  // 7d. RENDERFPU_PC64_CHOP / PC24_CHOP regression hashes (no ino files needed):
  // 30 s of the embedded candytron and kkrieger under
  //   * eras::werkkzeug1 (the only era PC64_CHOP is valid for) -- the xr paths;
  //     bit-exact only where xr is the x87 long double (V2_XR_EXACT), so pinned
  //     only there;
  //   * kkrieger2004 + PC24_CHOP (SSE round-toward-zero path), pinned everywhere;
  //   * kkrieger2004 + a PC64_CHOP request: invalid for that era, so it must
  //     degrade to exactly the PC24_CHOP render (renderFpuPc64Valid rule).
  // The hashes need the Ronan speech channel (kkrieger/candytron ch15); under
  // werkkzeug1 its render-time code runs the Ronan Xr policy too.
#if V2_VER_MIN == 0 && V2_VER_MAX == 6 && defined(V2_RONAN) && V2_RONAN
  {
    CHECK(!renderFpuPc64Valid(eras::kkrieger2004), "PC64 chop must be invalid for kkrieger2004");
    CHECK(renderFpuPc64Valid(eras::werkkzeug1), "PC64 chop must be valid for werkkzeug1");
    CHECK(effectiveRenderFpu(eras::kkrieger2004.withRenderFpu(RENDERFPU_PC64_CHOP)) == RENDERFPU_PC24_CHOP,
          "invalid PC64 request must degrade to PC24_CHOP");
    struct Case { const char *name; const unsigned char *d; size_t n; const char *h64; const char *h24; };
    const Case cases[] = {
      { "candytron", candy, candyLen, "b0ba5db47929dfb4230a0eab4cf0dee8aa9fc83cf0ad72356ed23ab11ca1cba1", "257c57199aec83cb4944cd8f548fa9f8e6e964b1e00a2b722523439a6ed491d3" },
      { "kkrieger",  kk,    kkLen,    "d3c02743981473171c3227fc2149781f4dfd5ee65098a661e238341926a1b2d7", "46958386b216ae64f34c344b2b517f3f5240ecef503076d9511fe58f93310eac" },
    };
    auto hashRender = [&](const Case &c, const Era &e, char hex[65]) -> bool {
      Player p;
      if (p.open(c.d, c.n, e) != Result::OK) return false;
      const uint32_t frames = 44100u * 30u;
      float *buf = renderFrames(p, frames);
      uint8_t dg[32];
      detail::sha256(buf, sizeof(float) * 2u * frames, dg);
      free(buf);
      for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", dg[i]);
      return true;
    };
    for (const Case &c : cases) {
      const Era chop24 = eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN).withRenderFpu(RENDERFPU_PC24_CHOP);
      const Era want64 = eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN).withRenderFpu(RENDERFPU_PC64_CHOP);
      char h24[65], hFallback[65];
      CHECK(hashRender(c, chop24, h24), "7d %s PC24_CHOP open", c.name);
      CHECK(hashRender(c, want64, hFallback), "7d %s PC64 fallback open", c.name);
      CHECK(strcmp(h24, hFallback) == 0, "7d %s: invalid PC64 request != PC24_CHOP render", c.name);
      CHECK(strcmp(h24, c.h24) == 0, "7d %s PC24_CHOP hash %s != %s", c.name, h24, c.h24);
#if V2_XR_EXACT
      char h64[65];
      CHECK(hashRender(c, eras::werkkzeug1.withHostFpu(HOSTFPU_PC24_DOWN), h64), "7d %s PC64 open", c.name);
      CHECK(strcmp(h64, c.h64) == 0, "7d %s PC64_CHOP hash %s != %s (pinned on AMD Zen 5; the xr path "
            "runs host f2xm1/fscale/fprem/fpatan/fcos/fyl2x whose last bit is not architecturally pinned across "
            "vendors -- unverified on Intel, see docs/ACCURACY.md#known-limits)", c.name, h64, c.h64);
      CHECK(strcmp(h64, h24) != 0, "7d %s: PC64 render equals PC24_CHOP (xr path not taken)", c.name);
#endif
    }
  }
#endif

  // 7c. DELTA_NO_MODSRC_NOTE behavioral proof. Take candytron (v5, own era has
  // no Note source), rewrite one voice mod's source 8..11 -> 12..15 (same table
  // slot) in a copy. Old: 12..15 alias 8..11 by (src&3) => bit-identical to the
  // unmodified song. New: 12..15 are the Note source => audio must differ.
#if V2_VER_MIN == 0 && V2_VER_MAX == 6   // reduced builds collapse the catalog
  {
    const uint32_t kN = 44100u * 15u;
    Player pr;
    if (pr.open(candy, candyLen) != Result::OK) { CHECK(false, "7c candytron open"); }
    else {
      const Era own = pr.era();
      CHECK(own.old(DELTA_NO_MODSRC_NOTE), "7c candytron own era must be Old");
      const int ver = pr.fileVersion();
      const int parm = patchParmCount(ver);
      float *ref = renderFrames(pr, kN);

      // walk the container to the patch block (layout: see src/v2load.cpp)
      auto u32 = [&](size_t o) { return (uint32_t)candy[o] | (uint32_t)candy[o+1] << 8 |
                                        (uint32_t)candy[o+2] << 16 | (uint32_t)candy[o+3] << 24; };
      size_t o = 8;
      o += 4 + (size_t)10 * u32(o);
      for (int ch = 0; ch < 16; ch++) {
        uint32_t nn = u32(o); o += 4;
        if (!nn) continue;
        o += (size_t)5 * nn;
        uint32_t pcn = u32(o); o += 4 + (size_t)4 * pcn;
        uint32_t pbn = u32(o); o += 4 + (size_t)5 * pbn;
        for (int c = 0; c < 7; c++) { uint32_t n = u32(o); o += 4 + (size_t)4 * n; }
      }
      uint32_t globSize = u32(o); o += 4 + globSize;
      uint32_t patchSize = u32(o); o += 4;
      const size_t pm = o;
      const int npatch = (int)(u32(pm) / 4);
      (void)patchSize;

      bool proven = false;
      int tried = 0;
      for (int pi = 0; pi < npatch && !proven; pi++) {
        size_t po = pm + u32(pm + 4 * (size_t)pi);
        int modnum = candy[po + parm];
        for (int mi = 0; mi < modnum && !proven; mi++) {
          size_t mo = po + parm + 1 + 3 * (size_t)mi;
          if (candy[mo] < 8 || candy[mo] > 11) continue;
          unsigned char *mod = (unsigned char *)malloc(candyLen);
          memcpy(mod, candy, candyLen);
          mod[mo] = (unsigned char)(candy[mo] + 4);
          Player pn;
          if (pn.open(mod, candyLen, own.with(DELTA_NO_MODSRC_NOTE, Era::New)) != Result::OK) {
            CHECK(false, "7c modified open (New)"); free(mod); continue;
          }
          float *rn = renderFrames(pn, kN);
          tried++;
          if (memcmp(ref, rn, sizeof(float) * 2u * kN) != 0) {
            Player po2;
            CHECK(po2.open(mod, candyLen, own.with(DELTA_NO_MODSRC_NOTE, Era::Old)) == Result::OK,
                  "7c modified open (Old)");
            float *ro = renderFrames(po2, kN);
            CHECK(memcmp(ref, ro, sizeof(float) * 2u * kN) == 0,
                  "7c Old: modified src 12..15 must alias 8..11 (bit-identical)");
            free(ro);
            proven = true;
          }
          free(rn); free(mod);
        }
      }
      CHECK(proven, "7c no candytron voice mod with src 8..11 changed audio under New (tried %d)", tried);
      free(ref);
    }
  }
#endif

  // 8. era provenance reporting (display-only API)
  {
#if V2_VER_MIN <= 5 && V2_VER_MAX >= 5
    Player pc, pk;
    if (pc.open(candy, candyLen) == Result::OK) {
      CHECK(pc.eraSource() == EraSource::Table, "candytron eraSource != Table");
      CHECK(pc.eraLabel() && *pc.eraLabel(), "candytron eraLabel null/empty");
      CHECK(strcmp(eraProfileName(pc.era()), "candytron") == 0,
            "candytron profile name '%s'", eraProfileName(pc.era()));
      CHECK(pc.era().hostFpu == HOSTFPU_PC24_DOWN, "candytron hostFpu");
    } else CHECK(false, "candytron open failed");
    if (pk.open(kk, kkLen) == Result::OK) {
      CHECK(pk.eraSource() == EraSource::Table && pk.eraLabel(), "kkrieger not a table hit");
      CHECK(strcmp(eraProfileName(pk.era()), "kkrieger2004") == 0,
            "kkrieger profile name '%s'", eraProfileName(pk.era()));
    } else CHECK(false, "kkrieger open failed");
#endif
#if V2_VER_MIN <= 6 && V2_VER_MAX >= 6
    Player pp, pe;
    if (pp.open(pz, pzLen) == Result::OK) {
      CHECK(pp.eraSource() == EraSource::VersionDefault, "pzero eraSource != VersionDefault");
      CHECK(pp.eraLabel() == nullptr, "pzero eraLabel non-null");
#if V2_VER_MIN == 0 && V2_VER_MAX == 6   // reduced builds collapse the catalog
      CHECK(strcmp(eraProfileName(pp.era()), "release2004") == 0,
            "pzero profile name '%s'", eraProfileName(pp.era()));
#endif
    } else CHECK(false, "pzero open failed");
    if (pe.open(pz, pzLen, eras::werkkzeug3) == Result::OK) {
      CHECK(pe.eraSource() == EraSource::Explicit, "explicit eraSource != Explicit");
      CHECK(pe.eraLabel() == nullptr, "explicit eraLabel non-null");
      CHECK(strcmp(eraProfileName(pe.era()), "werkkzeug3") == 0, "werkkzeug3 profile name");
    } else CHECK(false, "pzero explicit open failed");
#endif
    Player pu;
    CHECK(pu.eraSource() == EraSource::VersionDefault && !pu.eraLabel(), "unopened provenance");

    CHECK(strcmp(eraProfileName(Era::Auto()), "auto") == 0, "auto name");
#if V2_VER_MIN == 0 && V2_VER_MAX == 6   // catalog names are only distinct in a full build
    CHECK(strcmp(eraProfileName(eras::fr08.withHostFpu(HOSTFPU_PC24_NEAREST)), "fr08") == 0,
          "fr08 name ignoring hostFpu");
    CHECK(strcmp(eraProfileName(Era::v(5).with(DELTA_NO_MOOG, Era::New)), "custom") == 0,
          "custom name");
#endif
    CHECK(strcmp(eraProfileName(Era::v(6).with(DELTA_NO_MOOG, Era::Old)), "release2004") != 0,
          "v6 with override must not read release2004");
    HostFpu modes[] = { HOSTFPU_DEFAULT, HOSTFPU_PC24_NEAREST, HOSTFPU_PC24_DOWN, HOSTFPU_PC53_CHOP,
                      HOSTFPU_PC53_NEAREST };
    for (HostFpu m : modes)
      CHECK(hostFpuName(m) && *hostFpuName(m), "hostFpuName empty");
    CHECK(strstr(hostFpuName(HOSTFPU_PC24_DOWN), "0x143f"), "PC24_DOWN CW text");
  }

#if V2_VER_MIN <= 5 && V2_VER_MAX >= 5
  // 9. early-v5 old core (eras::fr022): fr-022 final and fr-027 resolve to it
  //    with the PC24-nearest host CW.
  {
    Player p22, p27;
    CHECK(p22.open(f22, f22Len, Era::Auto()) == Result::OK, "fr022_final Auto open failed");
    CHECK(p27.open(f27, f27Len, Era::Auto()) == Result::OK, "fr027 Auto open failed");
    CHECK(p22.era() == eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST), "fr022_final not eras::fr022");
    CHECK(p27.era() == eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST), "fr027 not eras::fr022");
#if V2_VER_MIN == 0 && V2_VER_MAX == 6   // reduced builds collapse the catalog
    CHECK(strcmp(eraProfileName(p27.era()), "fr022") == 0, "fr022 profile name");
    CHECK(p27.era() != eras::candytron.withHostFpu(HOSTFPU_PC24_NEAREST), "fr022 == candytron");
    // LFO S&H LCG is its own row: old in fr022, new in candytron/brullwurfel
    CHECK(p27.era().old(DELTA_LFO_SH_LCG_MSVC), "fr022 LFO S&H LCG should be old");
    CHECK(!eras::candytron.old(DELTA_LFO_SH_LCG_MSVC), "candytron LFO S&H LCG should be new");
    CHECK(!eras::brullwurfel.old(DELTA_LFO_SH_LCG_MSVC) && eras::brullwurfel.old(DELTA_NOISE_LCG_MSVC) &&
          eras::brullwurfel.old(DELTA_OSC_FREQ_CONST), "brullwurfel rows");
    CHECK(strcmp(eraProfileName(eras::brullwurfel), "brullwurfel") == 0, "brullwurfel profile name");
    CHECK(strcmp(eraProfileName(eras::brullwurfel.withHostFpu(HOSTFPU_PC53_CHOP)), "brullwurfel") == 0,
          "brullwurfel profile name ignoring hostFpu");
#endif

    // 10. Channel mod source 0 is the channel's a1gain, not a voice velocity,
    //     in the old builds (DELTA_CHANMOD_NO_VOICE_SRC; the asm channel loop runs
    //     on the chan struct, `fld [ebp+4]`). fr-027 patch 1 carries
    //     `src 0 * (val 0) -> comp outgain`. With a1gain 0 (reverb send 0) the old era
    //     ignores that mod; with the reverb send raised (a1gain > 0) the same mod
    //     must change the old render, and the new era (voice velocity) differs from old.
    static const unsigned char pat[13] = { 4, 0, 127, 37, 9, 127, 4, 9, 64, 4, 0, 0, 83 };
    unsigned char *img[4];   // 0 base, 1 mod neutralized, 2 reverb send 64, 3 both
    for (int k = 0; k < 4; k++) { img[k] = (unsigned char *)malloc(f27Len); memcpy(img[k], f27, f27Len); }
    size_t at = f27Len;
    for (size_t i = 0; i + sizeof pat <= f27Len; i++)
      if (!memcmp(f27 + i, pat, sizeof pat)) { at = i; break; }
    CHECK(at != f27Len && at >= 25, "fr027 velocity->outgain mod pattern not found");
    if (at != f27Len && at >= 25) {
      CHECK(f27[at - 25] == 0, "fr027 patch 1 reverb send (aux1) is not 0");
      for (int k = 1; k < 4; k += 2) img[k][at + 11] = 64;   // val 0 -> 64: mod scale 0
      for (int k = 2; k < 4; k++) img[k][at - 25] = 64;      // aux1 > 0
      const Era oldE = eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST);
      const Era newE = oldE.with(DELTA_CHANMOD_NO_VOICE_SRC, Era::New);
      float *r[6] = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
      const int which[6] = { 0, 1, 2, 3, 0, 1 };
      const Era eras6[6] = { oldE, oldE, oldE, oldE, newE, newE };
      for (int k = 0; k < 6; k++) {
        Player pk;
        if (pk.open(img[which[k]], f27Len, eras6[k]) != Result::OK) { CHECK(false, "fr027 open %d failed", k); continue; }
        r[k] = renderFrames(pk, kFrames);
      }
      bool all = true;
      for (int k = 0; k < 6; k++) all = all && r[k];
      if (all) {
        const size_t bytes = sizeof(float) * 2u * kFrames;
        CHECK(memcmp(r[0], r[1], bytes) == 0, "old chan velocity source is not a1gain (mod changed render at a1gain 0)");
        CHECK(memcmp(r[2], r[3], bytes) != 0, "old chan velocity source ignores a1gain (mod had no effect at a1gain > 0)");
#if V2_VER_MIN != V2_VER_MAX   // single-version builds ignore era masks
        CHECK(memcmp(r[4], r[5], bytes) != 0, "new chan velocity source ignored the voice velocity");
        CHECK(memcmp(r[0], r[4], bytes) != 0, "old vs new chan velocity source identical");
#endif
      }
      for (int k = 0; k < 6; k++) free(r[k]);
    }
    for (int k = 0; k < 4; k++) free(img[k]);
  }
#endif

#if V2_VER_MIN <= 3 && V2_VER_MAX >= 3
  // 11. v3 party songs on the fr014 engine with their traced host CW
  //     (fr-022 party: 0x1e3f PC53 chop; farbomat: D3D8 default 0x007f).
  {
    size_t pLen = 0, fLen = 0;
    unsigned char *pty = loadFile(argv[7], pLen);
    unsigned char *fbm = loadFile(argv[8], fLen);
    if (!pty || !fbm) return 2;
    Player pp, pf;
    CHECK(pp.open(pty, pLen, Era::Auto()) == Result::OK, "fr022_party Auto open failed");
    CHECK(pf.open(fbm, fLen, Era::Auto()) == Result::OK, "farbomat Auto open failed");
    CHECK(pp.era() == eras::fr014.withHostFpu(HOSTFPU_PC53_CHOP), "fr022_party not fr014 + PC53_CHOP");
    CHECK(pf.era() == eras::fr014.withHostFpu(HOSTFPU_PC24_NEAREST), "farbomat not fr014 + PC24_NEAREST");
    free(pty); free(fbm);
  }
#endif

#if V2_VER_MIN <= 5 && V2_VER_MAX >= 5
  // 12. fr-024 / fr-029: candytron engine, host CW 0x1e3f (PC53 chop).
  {
    size_t aLen = 0, bLen = 0;
    unsigned char *a24 = loadFile(argv[9], aLen);
    unsigned char *a29 = loadFile(argv[10], bLen);
    if (!a24 || !a29) return 2;
    Player p24, p29;
    CHECK(p24.open(a24, aLen, Era::Auto()) == Result::OK, "fr024 Auto open failed");
    CHECK(p29.open(a29, bLen, Era::Auto()) == Result::OK, "fr029 Auto open failed");
    CHECK(p24.era() == eras::candytron.withHostFpu(HOSTFPU_PC53_CHOP), "fr024 not candytron + PC53_CHOP");
    CHECK(p29.era() == eras::candytron.withHostFpu(HOSTFPU_PC53_CHOP), "fr029 not candytron + PC53_CHOP");
    free(a24); free(a29);

    // fr-044 patient zero: kkrieger2004 engine, host CW 0x007f (PC24 nearest).
    size_t cLen = 0;
    unsigned char *a44 = loadFile(argv[11], cLen);
    if (!a44) return 2;
    Player p44;
    CHECK(p44.open(a44, cLen, Era::Auto()) == Result::OK, "fr044 Auto open failed");
    CHECK(p44.era() == eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_NEAREST), "fr044 not kkrieger2004 + PC24_NEAREST");
    free(a44);

    // fr-041 debris (Breakpoint 2007): v6 release2004 engine with the old rdtsc
    // seeding, host CW 0x103f (PC24 nearest).
    size_t dLen = 0;
    unsigned char *a41 = loadFile(argv[12], dLen);
    if (!a41) return 2;
    Player p41;
    CHECK(p41.open(a41, dLen, Era::Auto()) == Result::OK, "fr041 Auto open failed");
    CHECK(p41.era() == eras::release2004.with(DELTA_RDTSC_SEED, Era::Old)
                           .withHostFpu(HOSTFPU_PC24_NEAREST),
          "fr041 not release2004 + RDTSC_SEED old + PC24_NEAREST");
    free(a41);
  }
#endif

#if V2_VER_MIN == 0 && V2_VER_MAX == 6
  // 13. fr-028 brullwurfel musicdisk: all 12 songs (sha256_nospeech of the carved
  //     disk songs b0..b11, computed with the player's loader). Songs authored on
  //     the disk's own engine map to eras::brullwurfel + PC53 chop (ch15 Ronan routing
  //     off, as on the disk for every song but b1); b8/b10 are fr-022 final / fr-027 and stay
  //     on eras::fr022 (their own demos' engine).
  {
    struct { const char *hex; const char *name; int kind; } bw[] = {
      { "c1dba404c8c7cef090cc834f78d14b8927eb958f8a02d593d6941f01afd16524", "b0",  0 },
      { "ef1d8db85b5824151b00ca737102cc35a8ce8b8b899e4c07978dcc19edfda317", "b1",  1 },
      { "4d832c6bf11b731fe737f7634dd43012d3b842bafc550a9c4eb0c9fd29321895", "b2",  0 },
      { "a8983815b49c98b606411be4c840377e571e59789e7b4eb5dab351b002953dbc", "b3",  0 },
      { "7552d17ab21ded30329a3773cbd3b7c1150b7258d187c7792aa38cb82153e9e3", "b4",  0 },
      { "7e1bd8f6ddd1cc735699a20a5f215336815daf08b695a5fc068aacadd31d61ac", "b5",  0 },
      { "9ab4e1bce8a11a4c9bda54b28c5fcfd5131631ea00168ddc14e30859bc3eca1e", "b6",  0 },
      { "877a8fa7821f30ee783278c5a55527b656f185404048228da3003c59a5c42246", "b7",  0 },
      { "4ce6bfb2bf0034991c1bf092b888c1d603812b2a747d40981daa5caa4e1de9a3", "b8",  2 },
      { "146717148dfe61fada2ed6349f9a664d85d93dd16d602402ac66e25179d2bd22", "b9",  0 },
      { "8f790c6f848639be744a8e898024c87e5807de67f3e6be39baf8a7efb999d6c4", "b10", 2 },
      { "0a44163441f4e8774519ef30caa4a227b252d8b0bbfbb26f1c66587c55a51236", "b11", 0 },
    };
    const Era bwEra = eras::brullwurfel.withHostFpu(HOSTFPU_PC53_CHOP);
    for (const auto &b : bw) {
      uint8_t dg[32];
      for (int i = 0; i < 32; i++) {
        auto nib = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
        dg[i] = (uint8_t)(nib(b.hex[2 * i]) << 4 | nib(b.hex[2 * i + 1]));
      }
      Era got = Era::Auto();
      const char *label = nullptr;
      CHECK(detail::lookupEraByDigest(dg, got, &label) && label, "brullwurfel %s not in the DB", b.name);
      const Era want = b.kind == 0 ? bwEra
                     : b.kind == 1 ? bwEra.withRonanShape(RONAN_SHAPE_BRULLWURFEL)
                                   : eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST);
      CHECK(got == want, "brullwurfel %s resolves to the wrong era", b.name);
      CHECK(strcmp(eraProfileName(got), b.kind == 2 ? "fr022" : "brullwurfel") == 0,
            "brullwurfel %s profile name '%s'", b.name, eraProfileName(got));
    }
    CHECK(strcmp(eraProfileName(bwEra), "brullwurfel") == 0, "brullwurfel+chop profile name");
    CHECK(bwEra.hostFpu == HOSTFPU_PC53_CHOP && bwEra.old(DELTA_NOISE_LCG_MSVC) &&
          bwEra.old(DELTA_NO_RONAN_CHANNEL) &&
          bwEra.old(DELTA_OSC_FREQ_CONST) && !bwEra.old(DELTA_RVB_E_FULLPREC) &&
          !bwEra.old(DELTA_NO_RVB_LOWCUT), "brullwurfel rows (hostTable domain)");
  }
#endif

  free(candy); free(kk); free(pz);
  free(f27); free(f22);
  if (fails) { printf("eracheck: %d FAILURES\n", fails); return 1; }
  printf("PASS: Era::Auto() DB + eras::werkkzeug3 verified\n");
  return 0;
}
