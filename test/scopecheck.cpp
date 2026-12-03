// scopecheck -- verify per-channel scope callback lockstep/determinism and
// canonicalData() exposure across v0, v5, and v6 songs.
//
// Usage: scopecheck <fr08.v2m> <candytron.v2m> <12dolls.v2m> <pzero_new.v2m>

#include "../src/v2redux.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace v2redux;

static int g_fails = 0;

#define CHECK(cond, ...) do {                                          \
  if (!(cond)) {                                                       \
    fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
    fprintf(stderr, __VA_ARGS__);                                      \
    fprintf(stderr, "\n");                                             \
    g_fails++;                                                         \
  }                                                                    \
} while (0)

static std::vector<uint8_t> readFileBytes(const char *path)
{
  FILE *f = fopen(path, "rb");
  if (!f) return {};
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (sz <= 0) { fclose(f); return {}; }
  std::vector<uint8_t> buf((size_t)sz);
  if (fread(buf.data(), 1, (size_t)sz, f) != (size_t)sz) buf.clear();
  fclose(f);
  return buf;
}

static uint32_t readU32(const uint8_t *p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
       | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct ScopeCapture {
  uint64_t totalFrames = 0;
  float peak[16] = {};
  uint16_t nonNullMask = 0;
};

static void scopeCb(void *user, const float *const chStereo[16], uint32_t nframes)
{
  auto *cap = static_cast<ScopeCapture *>(user);
  cap->totalFrames += nframes;
  for (int ch = 0; ch < 16; ch++) {
    if (!chStereo[ch]) continue;
    cap->nonNullMask |= (uint16_t)(1u << ch);
    for (uint32_t i = 0; i < nframes * 2u; i++) {
      float a = fabsf(chStereo[ch][i]);
      if (a > cap->peak[ch]) cap->peak[ch] = a;
    }
  }
}

static void checkUnopened()
{
  Player p;
  size_t len = 999;
  CHECK(p.canonicalData(&len) == nullptr && len == 0,
        "unopened canonicalData() should be null/0 (got len=%zu)", len);

  ScopeCapture cap;
  p.setChannelScopeCallback(scopeCb, &cap);
  float buf[256 * 2];
  p.render(buf, 256);
  CHECK(cap.totalFrames == 256, "unopened render scope frames=%llu != 256",
        (unsigned long long)cap.totalFrames);
  CHECK(cap.nonNullMask == 0, "unopened render nonNullMask=0x%04x != 0", cap.nonNullMask);
}

static void checkSong(const char *path)
{
  auto data = readFileBytes(path);
  CHECK(!data.empty(), "failed to read %s", path);
  if (data.empty()) return;

  // 1. Reference render WITHOUT scope callback (10 seconds)
  constexpr uint32_t kTestFrames = 44100 * 10;
  std::vector<float> refOut(kTestFrames * 2u, 0.0f);
  {
    Player p;
    CHECK(p.open(data.data(), data.size()) == Result::OK, "ref open failed: %s", path);
    p.play(0);
    p.render(refOut.data(), kTestFrames);
  }

  // 2. Render WITH scope callback and mixed chunk sizes
  Player p;
  CHECK(p.open(data.data(), data.size()) == Result::OK, "scope open failed: %s", path);
  ScopeCapture cap;
  p.setChannelScopeCallback(scopeCb, &cap);
  p.play(0);

  std::vector<float> tapOut(kTestFrames * 2u, 0.0f);
  static const uint32_t kChunks[] = { 13, 77, 128, 256, 257, 512, 1000, 31 };
  uint32_t pos = 0;
  int ci = 0;
  while (pos < kTestFrames) {
    uint32_t want = kChunks[ci++ % 8];
    if (pos + want > kTestFrames) want = kTestFrames - pos;
    p.render(tapOut.data() + pos * 2u, want);
    pos += want;
  }

  // Exact bit-identity with reference render
  CHECK(memcmp(refOut.data(), tapOut.data(), refOut.size() * sizeof(float)) == 0,
        "scope callback altered rendered bits for %s", path);

  // Exact frame lockstep & peak agreement with getChannelLevels()
  CHECK(cap.totalFrames == kTestFrames,
        "%s scope frames=%llu != %u", path, (unsigned long long)cap.totalFrames, kTestFrames);
  CHECK(cap.nonNullMask != 0, "%s had no active scope channels", path);

  float levels[16] = {};
  p.getChannelLevels(levels);
  for (int ch = 0; ch < 16; ch++) {
    if (levels[ch] > 1e-4f) {
      CHECK(fabsf(cap.peak[ch] - levels[ch]) < 1e-4f,
            "%s ch%d scope peak %.6f != level %.6f", path, ch, cap.peak[ch], levels[ch]);
    }
  }

  // 3. canonicalData() returns a valid canonical v6 buffer matching the header
  size_t canonLen = 0;
  const uint8_t *canon = p.canonicalData(&canonLen);
  CHECK(canon != nullptr && canonLen >= 16, "%s canonicalData invalid (len=%zu)", path, canonLen);
  if (canon && canonLen >= 16) {
    CHECK(readU32(canon) == readU32(data.data()), "%s canonical timediv mismatch", path);
    CHECK(readU32(canon + 4) == readU32(data.data() + 4), "%s canonical maxtime mismatch", path);
    // Re-opening canonicalData() must succeed and detect as format v6
    Player pCanon;
    CHECK(pCanon.open(canon, canonLen) == Result::OK, "%s re-open canonicalData failed", path);
    CHECK(pCanon.fileVersion() == 6, "%s canonicalData detected as v%d != v6", path, pCanon.fileVersion());
  }

  printf("OK  %-24s v%d  canon=%zuB  activeScope=0x%04x\n",
         path, p.fileVersion(), canonLen, cap.nonNullMask);
}

int main(int argc, char **argv)
{
  if (argc < 2) {
    fprintf(stderr, "usage: %s <song1.v2m> [song2.v2m ...]\n", argv[0]);
    return 2;
  }
  checkUnopened();
  for (int i = 1; i < argc; i++)
    checkSong(argv[i]);
  return g_fails ? 1 : 0;
}
