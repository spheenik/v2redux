// forcecheck -- research-knob verification (task 5.2):
//   1. a v6 file opened with forceBehaviorVersion=0 plays with v0 engine
//      semantics (output differs from the normal v6 render; deterministic)
//   2. out-of-range forceBehaviorVersion requests error (UnsupportedVersion)
//   3. force == detected version is a no-op (bit-identical)
//
// Usage: forcecheck <any-v6.v2m>

#include "../src/v2redux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>

using namespace v2redux;

static int fails = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } \
  } while (0)

static const uint32_t kFrames = 44100 * 5; // 5 seconds

static float *renderOpened(Player &pl)
{
  float *buf = (float *)malloc(sizeof(float) * 2 * kFrames);
  pl.play(0);
  pl.render(buf, kFrames);
  return buf;
}

int main(int argc, char **argv)
{
  if (argc != 2) { printf("usage: %s <v6.v2m>\n", argv[0]); return 2; }

  FILE *f = fopen(argv[1], "rb");
  if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
  fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
  unsigned char *data = (unsigned char *)malloc(len);
  if (fread(data, 1, len, f) != (size_t)len) return 2;
  fclose(f);

  // normal open: detected version drives behavior
  Player p1;
  CHECK(p1.open(data, len) == Result::OK, "normal open failed");
  CHECK(p1.fileVersion() == 6, "detected version %d != 6", p1.fileVersion());
  float *ref = renderOpened(p1);

  // force == detected: must be bit-identical
  Player p2;
  CHECK(p2.open(data, len, 6) == Result::OK, "force=6 open failed");
  float *same = renderOpened(p2);
  CHECK(memcmp(ref, same, sizeof(float) * 2 * kFrames) == 0,
        "force=6 render differs from normal");

  // force = 0 on a v6 file: v0 engine semantics -- must differ (the era
  // gates flip: env curves, frame size, osc algorithm, noise LCG, ...)
#if V2_VER_MIN <= 0
  Player p3;
  CHECK(p3.open(data, len, 0) == Result::OK, "force=0 open failed");
  CHECK(p3.fileVersion() == 6, "force=0 must not change detected version");
  float *v0 = renderOpened(p3);
  CHECK(memcmp(ref, v0, sizeof(float) * 2 * kFrames) != 0,
        "force=0 render identical to v6 -- era gates not applied?");
  // determinism: forcing again gives the same bits
  Player p4;
  CHECK(p4.open(data, len, 0) == Result::OK, "force=0 reopen failed");
  float *v0b = renderOpened(p4);
  CHECK(memcmp(v0, v0b, sizeof(float) * 2 * kFrames) == 0,
        "force=0 render not deterministic");
  free(v0); free(v0b);
#endif

  // out-of-range requests error and never open
  Player p5;
  CHECK(p5.open(data, len, V2_VER_MAX + 1) == Result::UnsupportedVersion,
        "force=%d (beyond max) did not error", V2_VER_MAX + 1);
  CHECK(p5.open(data, len, 99) == Result::UnsupportedVersion,
        "force=99 did not error");

  // named v6 hybrid era (eras::werkkzeug3): opens cleanly, deterministic, and
  // differs from release2004 in multi-version builds
#if V2_VER_MIN <= 6 && V2_VER_MAX >= 6
  Player pWk3a, pWk3b;
  CHECK(pWk3a.open(data, len, eras::werkkzeug3) == Result::OK, "werkkzeug3 open failed");
  CHECK(pWk3a.fileVersion() == 6, "werkkzeug3 must not change detected version");
  CHECK(pWk3a.era() == eras::werkkzeug3, "werkkzeug3 era not recorded");
  float *wk3a = renderOpened(pWk3a);
  CHECK(pWk3b.open(data, len, eras::werkkzeug3) == Result::OK, "werkkzeug3 reopen failed");
  float *wk3b = renderOpened(pWk3b);
  CHECK(memcmp(wk3a, wk3b, sizeof(float) * 2 * kFrames) == 0,
        "werkkzeug3 render not deterministic");
#if V2_VER_MIN != V2_VER_MAX
  CHECK(memcmp(ref, wk3a, sizeof(float) * 2 * kFrames) != 0,
        "werkkzeug3 render identical to release2004");
#endif
  free(wk3a); free(wk3b);
#endif

  // host x87 setup mode (Era::withHostFpu): era equality, determinism per mode
  CHECK(Era::v(5).withHostFpu(HOSTFPU_DEFAULT) == Era::v(5), "hostFpu DEFAULT != plain era");
  CHECK(Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN) != Era::v(5), "hostFpu DOWN == plain era");
  CHECK(Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN) != Era::v(5).withHostFpu(HOSTFPU_PC53_CHOP),
        "hostFpu DOWN == CHOP");
  CHECK(Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN).with(DELTA_NO_FM_OSC, Era::New).hostFpu
          == HOSTFPU_PC24_DOWN, "with() dropped hostFpu");
#if V2_VER_MIN <= 5 && V2_VER_MAX >= 5
  for (HostFpu m : { HOSTFPU_PC24_NEAREST, HOSTFPU_PC24_DOWN, HOSTFPU_PC53_CHOP, HOSTFPU_PC53_NEAREST }) {
    Player ha, hb;
    CHECK(ha.open(data, len, Era::v(5).withHostFpu(m)) == Result::OK, "hostfpu open failed");
    CHECK(hb.open(data, len, Era::v(5).withHostFpu(m)) == Result::OK, "hostfpu reopen failed");
    float *ra = renderOpened(ha), *rb = renderOpened(hb);
    CHECK(memcmp(ra, rb, sizeof(float) * 2 * kFrames) == 0,
          "hostfpu mode %d render not deterministic", (int)m);
    free(ra); free(rb);
  }
  // PC24_DOWN changes the render vs default math (v5 era; the global FX sets
  // use the traced tables / init constants)
  {
    Player hd, hm;
    CHECK(hd.open(data, len, Era::v(5)) == Result::OK, "v5 default open failed");
    CHECK(hm.open(data, len, Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN)) == Result::OK,
          "v5 DOWN open failed");
    float *rd = renderOpened(hd), *rm = renderOpened(hm);
    CHECK(memcmp(rd, rm, sizeof(float) * 2 * kFrames) != 0,
          "PC24_DOWN render identical to default -- host mode not applied?");
    free(rd); free(rm);
  }
#endif

  // Ronan build shape (Era::withRonanShape): equality, with()/withHostFpu() preserve it
  CHECK(Era::v(5).withRonanShape(RONAN_SHAPE_DEFAULT) == Era::v(5), "ronanShape DEFAULT != plain era");
  CHECK(Era::v(5).withRonanShape(RONAN_SHAPE_12DOLLS) != Era::v(5), "ronanShape 12DOLLS == plain era");
  CHECK(Era::v(5).withRonanShape(RONAN_SHAPE_12DOLLS).ronanShape == RONAN_SHAPE_12DOLLS,
        "withRonanShape did not set the shape");
  CHECK(Era::v(5).withRonanShape(RONAN_SHAPE_12DOLLS).with(DELTA_NO_FM_OSC, Era::New).ronanShape
          == RONAN_SHAPE_12DOLLS, "with() dropped ronanShape");
  CHECK(Era::v(5).withRonanShape(RONAN_SHAPE_12DOLLS).withHostFpu(HOSTFPU_PC24_DOWN).ronanShape
          == RONAN_SHAPE_12DOLLS, "withHostFpu() dropped ronanShape");
  CHECK(Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN).withRonanShape(RONAN_SHAPE_12DOLLS).hostFpu
          == HOSTFPU_PC24_DOWN, "withRonanShape() dropped hostFpu");
  CHECK(Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN).withRonanShape(RONAN_SHAPE_12DOLLS)
          != Era::v(5).withHostFpu(HOSTFPU_PC24_DOWN),
        "eras differing only in ronanShape compare equal");
  CHECK(Era::v(5).withRenderFpu(RENDERFPU_PC24_CHOP) != Era::v(5), "renderFpu CHOP == plain era");
  CHECK(Era::v(5).withRenderFpu(RENDERFPU_PC24_CHOP).withHostFpu(HOSTFPU_PC24_DOWN).renderFpu
          == RENDERFPU_PC24_CHOP, "withHostFpu() dropped renderFpu");
  CHECK(Era::v(5).withRenderFpu(RENDERFPU_PC24_CHOP).withRonanShape(RONAN_SHAPE_12DOLLS).renderFpu
          == RENDERFPU_PC24_CHOP, "withRonanShape() dropped renderFpu");
  CHECK(Era::v(5).withRenderFpu(RENDERFPU_PC24_CHOP).with(DELTA_NO_FM_OSC, Era::New).renderFpu
          == RENDERFPU_PC24_CHOP, "with() dropped renderFpu");

  // Auto + host mode == the explicit resolved era + host mode (hostFpu must
  // survive Auto resolution)
#if V2_VER_MIN <= 6 && V2_VER_MAX >= 6
  for (HostFpu m : { HOSTFPU_PC24_NEAREST, HOSTFPU_PC24_DOWN, HOSTFPU_PC53_CHOP, HOSTFPU_PC53_NEAREST }) {
    Player aa, ab;
    CHECK(aa.open(data, len, Era::Auto().withHostFpu(m)) == Result::OK, "auto+host open failed");
    CHECK(aa.era().hostFpu == m, "Auto resolution dropped hostFpu (mode %d)", (int)m);
    CHECK(ab.open(data, len, Era::v(aa.fileVersion()).withHostFpu(m)) == Result::OK,
          "explicit+host open failed");
    float *ra = renderOpened(aa), *rb = renderOpened(ab);
    CHECK(memcmp(ra, rb, sizeof(float) * 2 * kFrames) == 0,
          "Auto+host render != explicit resolved era + host (mode %d)", (int)m);
    free(ra); free(rb);
  }
#endif

  free(ref); free(same); free(data);
  if (fails) { printf("forcecheck: %d FAILURES\n", fails); return 1; }
  printf("PASS: forceBehaviorVersion works both ways\n");
  return 0;
}
