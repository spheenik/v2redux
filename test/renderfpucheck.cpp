// renderfpucheck -- the PC64 validity gate is resolved through the instance's
// own old() (single-version builds ignore the era masks), so the render CW the
// engine really uses agrees with the rows it executes. Runs in reduced builds.
// Includes v2core.cpp directly (like hostfpucheck).
#include "../src/v2core.cpp"
#include <stdio.h>
#include <vector>

static int fails = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } \
  } while (0)

// effective render CW of a synth set to `e` (base/overrides/forcedNew + render mode)
static RenderFpu effective(const Era &e)
{
  std::vector<char> mem(synthGetSize() + 64);
  void *syn = (void *)(((uintptr_t)mem.data() + 63) & ~(uintptr_t)63);
  memset(syn, 0, synthGetSize());
  static unsigned char patchmap[1024];
  synthInit(syn, patchmap, 44100);
  synthSetEra(syn, e.base, e.overridden, e.forcedNew);
  synthSetRenderFpu(syn, (int)e.renderFpu);
  const V2Instance &in = ((V2Synth *)syn)->instance;
  // consistency with the instance's own resolution of every row
  bool all = true;
  for (int d = 0; d < DELTA_COUNT; d++)
    if (in.old((V2Delta)d) != eras::werkkzeug1.old((V2Delta)d)) all = false;
  RenderFpu r = in.effectiveRenderFpu();
  if (e.renderFpu == RENDERFPU_PC64_CHOP)
    CHECK((r == RENDERFPU_PC64_CHOP) == all, "effective PC64 (%d) disagrees with instance old() rows (%d)",
          (int)(r == RENDERFPU_PC64_CHOP), (int)all);
  return r;
}

int main()
{
  const RenderFpu w = effective(eras::werkkzeug1);
#if V2_VER_MIN == 0 && V2_VER_MAX == 6
  CHECK(w == RENDERFPU_PC64_CHOP, "full build: werkkzeug1 must render PC64_CHOP");
  CHECK(effective(eras::kkrieger2004.withRenderFpu(RENDERFPU_PC64_CHOP)) == RENDERFPU_PC24_CHOP,
        "full build: kkrieger2004 PC64 request must degrade");
#elif V2_VER_MIN == V2_VER_MAX
  CHECK(w != RENDERFPU_PC64_CHOP, "single-version build: werkkzeug1 rows are not the engine's rows; PC64 must degrade");
  CHECK(w == RENDERFPU_PC24_CHOP, "single-version build: degrade to PC24_CHOP");
#endif
  if (fails) { printf("renderfpucheck: %d FAILED\n", fails); return 1; }
  printf("renderfpucheck: OK (werkkzeug1 effective render fpu = %s)\n", renderFpuName(w));
  return 0;
}
