// scopecheck -- verify per-channel scope callback lockstep/determinism and
// canonicalData() exposure across v0, v5, and v6 songs.
//
// Usage: scopecheck <fr08.v2m> <candytron.v2m> <12dolls.v2m> <pzero_new.v2m>

#include "../src/v2redux.h"

#include <climits>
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
  uint64_t callFrames = 0;     // frames delivered since the last resetCall()
  float peak[16] = {};
  uint16_t nonNullMask = 0;
  uint16_t callMask = 0;       // channels non-null since the last resetCall()
  uint64_t firstNonNull[16] = {UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX,
                               UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX,
                               UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX,
                               UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX};
  bool record = false;         // append every channel's stream (null -> zeros)
  std::vector<float> stream[16];
  void resetCall() { callFrames = 0; callMask = 0; }
};

static void scopeCb(void *user, const float *const chStereo[16], uint32_t nframes)
{
  auto *cap = static_cast<ScopeCapture *>(user);
  uint64_t base = cap->totalFrames;
  cap->totalFrames += nframes;
  cap->callFrames += nframes;
  for (int ch = 0; ch < 16; ch++) {
    if (cap->record) {
      auto &st = cap->stream[ch];
      size_t at = st.size();
      st.resize(at + nframes * 2u, 0.0f);
      if (chStereo[ch]) memcpy(st.data() + at, chStereo[ch], nframes * 2u * sizeof(float));
    }
    if (!chStereo[ch]) continue;
    cap->nonNullMask |= (uint16_t)(1u << ch);
    cap->callMask |= (uint16_t)(1u << ch);
    if (cap->firstNonNull[ch] == UINT64_MAX) cap->firstNonNull[ch] = base;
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

// ---- helpers ---------------------------------------------------------------

enum Pattern { kFixed512, kRandom };

static uint32_t nextChunk(Pattern pat, uint32_t &rng)
{
  if (pat == kFixed512) return 512;
  rng = rng * 1664525u + 1013904223u;
  return 1u + ((rng >> 8) % 4096u);
}

// Render `frames` frames in chunks; verifies per call that the scope frames
// delivered equal the frames requested (when a callback is attached).
static void renderChunks(Player &p, ScopeCapture *cap, float *out, uint32_t frames,
                         Pattern pat, const char *what)
{
  uint32_t rng = 12345u, pos = 0;
  while (pos < frames) {
    uint32_t want = nextChunk(pat, rng);
    if (want > frames - pos) want = frames - pos;
    if (cap) cap->resetCall();
    p.render(out + pos * 2u, want);
    if (cap)
      CHECK(cap->callFrames == want, "%s: render(%u) delivered %llu scope frames",
            what, want, (unsigned long long)cap->callFrames);
    pos += want;
  }
}

// Open a song, or report false (skip) when its format version is outside the
// compiled V2_VER_MIN..V2_VER_MAX range.
static bool openSong(Player &p, const std::vector<uint8_t> &data, const char *path)
{
  Result r = p.open(data.data(), data.size());
  if (r == Result::UnsupportedVersion) return false;
  CHECK(r == Result::OK, "open failed: %s", path);
  return r == Result::OK;
}

static bool sameStream(const std::vector<float> &a, const std::vector<float> &b)
{
  return a.size() == b.size() &&
         (a.empty() || memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
}

static bool nonZero(const std::vector<float> &v, size_t n)
{
  for (size_t i = 0; i < n && i < v.size(); i++)
    if (v[i] != 0.0f) return true;
  return false;
}

// One captured run from a fresh open + play(fromMs).
struct Run {
  ScopeCapture cap;
  std::vector<float> mix;
};

static bool doRun(const std::vector<uint8_t> &data, const char *path, uint32_t frames,
                  Pattern pat, uint32_t fromMs, Run &run)
{
  Player p;
  if (!openSong(p, data, path)) return false;
  run.cap.record = true;
  p.setChannelScopeCallback(scopeCb, &run.cap);
  p.play(fromMs);
  run.mix.assign(frames * 2u, 0.0f);
  renderChunks(p, &run.cap, run.mix.data(), frames, pat, path);
  CHECK(run.cap.totalFrames == frames, "%s: total scope frames %llu != %u", path,
        (unsigned long long)run.cap.totalFrames, frames);
  return true;
}

static std::vector<float> renderMask(const std::vector<uint8_t> &data, const char *path,
                                     uint32_t mask, uint32_t frames, ScopeCapture *cap = nullptr)
{
  Player p;
  std::vector<float> mix(frames * 2u, 0.0f);
  if (!openSong(p, data, path)) return {};
  if (cap) p.setChannelScopeCallback(scopeCb, cap);
  p.setChannelMask(mask);
  p.play(0);
  p.render(mix.data(), frames);
  return mix;
}

static int firstNonZeroFrame(const float *v, size_t frames, float thr = 0.0f)
{
  for (size_t i = 0; i < frames; i++)
    if (fabsf(v[2 * i]) > thr || fabsf(v[2 * i + 1]) > thr) return (int)i;
  return -1;
}

// SongEnd::AfterTail: accounting stays exact; once the tail has ended every
// later call delivers all-null scope and silent master.
static void checkAfterTail(const std::vector<uint8_t> &data, const char *path)
{
  Player p;
  if (!openSong(p, data, path)) return;
  p.setSongEnd(Player::SongEnd::AfterTail, 500);
  ScopeCapture c;
  p.setChannelScopeCallback(scopeCb, &c);
  long long len = p.lengthMs();
  p.play(len > 200 ? (uint32_t)(len - 200) : 0);
  std::vector<float> o(512 * 2u);
  bool ended = false;
  int afterEnd = 0;
  for (int i = 0; i < 400; i++) {  // 400 * 512 frames = 4.6 s
    bool wasPlaying = p.isPlaying();
    c.resetCall();
    p.render(o.data(), 512);
    CHECK(c.callFrames == 512, "%s AfterTail call delivered %llu frames", path,
          (unsigned long long)c.callFrames);
    if (!wasPlaying) {  // tail had already ended before this call
      ended = true; afterEnd++;
      CHECK(c.callMask == 0, "%s AfterTail: scope non-null (0x%04x) after tail end", path, c.callMask);
      CHECK(firstNonZeroFrame(o.data(), 512) < 0, "%s AfterTail: master not silent after end", path);
    }
  }
  CHECK(ended && afterEnd > 10, "%s AfterTail never ended within window", path);
}

static void checkSong(const char *path)
{
  auto data = readFileBytes(path);
  CHECK(!data.empty(), "failed to read %s", path);
  if (data.empty()) return;

  constexpr uint32_t kTestFrames = 44100 * 6;
  bool p_isV0 = false;

  // 1. Reference render WITHOUT scope callback
  std::vector<float> refOut(kTestFrames * 2u, 0.0f);
  {
    Player p;
    if (!openSong(p, data, path)) {
      printf("SKIP %-24s (format version outside compiled V2_VER range)\n", path);
      return;
    }
    p.play(0);
    p.render(refOut.data(), kTestFrames);
  }

  { Player pv; if (openSong(pv, data, path)) p_isV0 = pv.fileVersion() == 0; }

  // 2. (a)+(b): per-call frame accounting, fixed-512 vs random 1..4096 chunking
  Run A, B;
  if (!doRun(data, path, kTestFrames, kFixed512, 0, A)) return;
  if (!doRun(data, path, kTestFrames, kRandom, 0, B)) return;

  CHECK(memcmp(refOut.data(), A.mix.data(), refOut.size() * sizeof(float)) == 0,
        "%s: scope callback altered rendered bits (fixed 512)", path);
  CHECK(memcmp(refOut.data(), B.mix.data(), refOut.size() * sizeof(float)) == 0,
        "%s: scope callback altered rendered bits (random chunks)", path);
  CHECK(A.cap.nonNullMask != 0, "%s had no active scope channels", path);
  CHECK(A.cap.nonNullMask == B.cap.nonNullMask, "%s active-channel mask differs by chunking", path);
  for (int ch = 0; ch < 16; ch++) {
    CHECK(A.cap.stream[ch].size() == (size_t)kTestFrames * 2u,
          "%s ch%d stream length %zu", path, ch, A.cap.stream[ch].size());
    CHECK(sameStream(A.cap.stream[ch], B.cap.stream[ch]),
          "%s ch%d scope stream differs between chunk patterns", path, ch);
  }

  // peak agreement with getChannelLevels() (random-chunk run, whole window)
  {
    Player p;
    if (openSong(p, data, path)) {
      ScopeCapture c;
      p.setChannelScopeCallback(scopeCb, &c);
      p.play(0);
      std::vector<float> o(kTestFrames * 2u);
      renderChunks(p, &c, o.data(), kTestFrames, kRandom, path);
      float levels[16] = {};
      p.getChannelLevels(levels);
      for (int ch = 0; ch < 16; ch++)
        if (levels[ch] > 1e-4f)
          CHECK(fabsf(c.peak[ch] - levels[ch]) < 1e-4f,
                "%s ch%d scope peak %.6f != level %.6f", path, ch, c.peak[ch], levels[ch]);
    }
  }

  // 3. (c) content cross-check via channel mute. Muted channels feed no output
  // bus (main mix and sends) but their scope still delivers. Muting ch k:
  //  - scope[k] stays bit-identical (own mute does not touch the tap; other
  //    channels' scopes may change through aux receive, so only k is checked),
  //  - non-zero scope[k] => the mix changes,
  //  - ch k never non-null in the window => the mix is unchanged.
  // A channel that is non-null but all-zero (chgain 0, send-only) is
  // unconstrained: its sends can still change the mix.
  {
    constexpr uint32_t kMuteFrames = 44100 * 4;
    ScopeCapture fc; fc.record = true;
    std::vector<float> full = renderMask(data, path, 0xffffffffu, kMuteFrames, &fc);
    for (int ch = 0; ch < 16 && !full.empty(); ch++) {
      ScopeCapture mc; mc.record = true;
      std::vector<float> m = renderMask(data, path, ~(1u << ch), kMuteFrames, &mc);
      bool differs = m.size() != full.size() ||
                     memcmp(m.data(), full.data(), full.size() * sizeof(float)) != 0;
      bool active = nonZero(fc.stream[ch], (size_t)kMuteFrames * 2u);
      bool everNonNull = fc.firstNonNull[ch] != UINT64_MAX;
      CHECK(sameStream(fc.stream[ch], mc.stream[ch]),
            "%s ch%d scope changed when the channel itself is muted", path, ch);
      if (active) CHECK(differs, "%s ch%d: non-zero scope but muting does not change mix", path, ch);
      if (!everNonNull) CHECK(!differs, "%s ch%d: off channel but muting changes mix", path, ch);
    }
  }

  // 3b. timing of scope vs master: solo channel k and find the lag (0..4410
  // frames) that maximizes the correlation of the mono scope signal against the
  // mono master over a window after the scope onset. The master chain can only
  // delay (comp lookahead, filters), never advance, so the best lag must be >= 0
  // and bounded, and on the v0 path (no master lookahead) exactly 0. Onset
  // threshold crossings are NOT comparable: the master chain changes level.
  {
    constexpr uint32_t kSoloFrames = 44100 * 3;
    int refLag = INT_MIN;
    constexpr int kWin = 16384, kMaxLag = 4410, kNegLag = 64;
    for (int ch = 0; ch < 16; ch++) {
      if (!(A.cap.nonNullMask & (1u << ch))) continue;
      ScopeCapture sc; sc.record = true;
      std::vector<float> m = renderMask(data, path, 1u << ch, kSoloFrames, &sc);
      if (m.empty()) continue;
      const std::vector<float> &sg = sc.stream[ch];
      int on = firstNonZeroFrame(sg.data(), kSoloFrames, 1e-3f);
      if (on < 0 || on + kWin + kMaxLag > (int)kSoloFrames) continue;
      int best = -kNegLag; double bestv = -1e300;
      for (int lag = -kNegLag; lag <= kMaxLag; lag++) {
        double acc = 0, ea = 0;
        for (int i = on; i < on + kWin; i++) {
          double a = sg[2 * (size_t)i] + sg[2 * (size_t)i + 1];
          double b = m[2 * (size_t)(i + lag)] + m[2 * (size_t)(i + lag) + 1];
          acc += a * b; ea += b * b;
        }
        double v = ea > 0 ? acc / sqrt(ea) : 0;   // scope energy is lag-independent
        if (v > bestv) { bestv = v; best = lag; }
      }
      printf("    timing %s ch%d onset@%d best master lag %d\n", path, ch, on, best);
      CHECK(best >= 0, "%s ch%d master precedes scope (lag %d)", path, ch, best);
      // v0 has no master lookahead; otherwise the delay is the song's master
      // compressor lookahead, so it is the same for every channel of the song
      // (tolerance 32 frames: the correlation peak of a quiet onset wobbles).
      CHECK(p_isV0 ? best == 0 : best < kMaxLag, "%s ch%d master lag %d", path, ch, best);
      if (refLag == INT_MIN) refLag = best;
      CHECK(abs(best - refLag) <= 32, "%s ch%d lag %d differs from other channels' %d",
            path, ch, best, refLag);
    }
  }

  // 4. (d) mid-play attach: callback attached after 1s; frames accounted from
  // there on, and the delivered data equals the always-attached stream.
  {
    constexpr uint32_t kHead = 44100, kTail = 44100 * 2;
    Player p;
    if (openSong(p, data, path)) {
      p.play(0);
      std::vector<float> o((kHead + kTail) * 2u);
      renderChunks(p, nullptr, o.data(), kHead, kRandom, path);
      ScopeCapture c; c.record = true;
      p.setChannelScopeCallback(scopeCb, &c);
      renderChunks(p, &c, o.data() + kHead * 2u, kTail, kFixed512, path);
      CHECK(c.totalFrames == kTail, "%s mid-play attach frames %llu != %u", path,
            (unsigned long long)c.totalFrames, kTail);
      // Attaching mid-play: the remainder of the internal frame that was
      // already rendered without a tap (< 128 frames; 0 on the v0 sub-frame path) has no scope data and is
      // reported as null; everything after it must equal the reference. The
      // head may therefore only contain zeros (null), never wrong data.
      const size_t kGap = p_isV0 ? 0 : 127;
      for (int ch = 0; ch < 16; ch++) {
        const std::vector<float> &g = c.stream[ch];
        const float *r = A.cap.stream[ch].data() + (size_t)kHead * 2u;
        bool ok = g.size() == (size_t)kTail * 2u;
        for (size_t i = 0; ok && i < kGap * 2u; i++) ok = g[i] == r[i] || g[i] == 0.0f;
        ok = ok && memcmp(g.data() + kGap * 2u, r + kGap * 2u,
                          ((size_t)kTail - kGap) * 2u * sizeof(float)) == 0;
        CHECK(ok, "%s ch%d mid-play attach stream != reference tail", path, ch);
      }
      // detach mid-play: no further callbacks
      uint64_t before = c.totalFrames;
      p.setChannelScopeCallback(nullptr, nullptr);
      float tmp[512 * 2];
      p.render(tmp, 512);
      CHECK(c.totalFrames == before, "%s callback fired after detach", path);
    }
  }

  // 5. (d) seek: play(ms>0) delivers exact frames and no stale data -- the
  // stream after a seek on a played-in player equals a fresh player's seek.
  {
    constexpr uint32_t kSeekFrames = 44100;
    Run fresh;
    if (doRun(data, path, kSeekFrames, kFixed512, 2000, fresh)) {
      Player p;
      if (openSong(p, data, path)) {
        ScopeCapture c0;
        p.setChannelScopeCallback(scopeCb, &c0);
        p.play(0);
        std::vector<float> o(44100 * 2u);
        renderChunks(p, &c0, o.data(), 44100, kRandom, path);
        ScopeCapture c; c.record = true;
        p.setChannelScopeCallback(scopeCb, &c);
        p.play(2000);
        std::vector<float> o2(kSeekFrames * 2u);
        renderChunks(p, &c, o2.data(), kSeekFrames, kRandom, path);
        CHECK(c.totalFrames == kSeekFrames, "%s seek frames %llu != %u", path,
              (unsigned long long)c.totalFrames, kSeekFrames);
        CHECK(memcmp(o2.data(), fresh.mix.data(), o2.size() * sizeof(float)) == 0,
              "%s mix after seek differs from fresh seek", path);
        for (int ch = 0; ch < 16; ch++)
          CHECK(sameStream(c.stream[ch], fresh.cap.stream[ch]),
                "%s ch%d scope after seek differs from fresh seek (stale data?)", path, ch);
      }
    }
  }

  // 6. (d) re-open on the same Player: callback persists, stream equals a
  // fresh player's, frame accounting is exact.
  {
    Player p;
    if (openSong(p, data, path)) {
      ScopeCapture c0;
      p.setChannelScopeCallback(scopeCb, &c0);
      p.play(0);
      std::vector<float> o(44100 * 2u);
      renderChunks(p, &c0, o.data(), 44100, kFixed512, path);
      CHECK(openSong(p, data, path), "%s re-open failed", path);
      ScopeCapture c; c.record = true;
      p.setChannelScopeCallback(scopeCb, &c);
      p.play(0);
      std::vector<float> o2(kTestFrames * 2u);
      renderChunks(p, &c, o2.data(), kTestFrames, kRandom, path);
      CHECK(c.totalFrames == kTestFrames, "%s re-open frames %llu != %u", path,
            (unsigned long long)c.totalFrames, kTestFrames);
      CHECK(memcmp(o2.data(), refOut.data(), refOut.size() * sizeof(float)) == 0,
            "%s mix after re-open differs from fresh", path);
      for (int ch = 0; ch < 16; ch++)
        CHECK(sameStream(c.stream[ch], A.cap.stream[ch]),
              "%s ch%d scope after re-open differs from fresh", path, ch);
    }
  }

  // 6b. AfterTail end-of-song behaviour
  checkAfterTail(data, path);

  // 7. canonicalData() returns a valid canonical v6 buffer matching the header
  {
    Player p;
    if (!openSong(p, data, path)) return;
    size_t canonLen = 0;
    const uint8_t *canon = p.canonicalData(&canonLen);
    CHECK(canon != nullptr && canonLen >= 16, "%s canonicalData invalid (len=%zu)", path, canonLen);
    if (canon && canonLen >= 16) {
      CHECK(readU32(canon) == readU32(data.data()), "%s canonical timediv mismatch", path);
      CHECK(readU32(canon + 4) == readU32(data.data() + 4), "%s canonical maxtime mismatch", path);
      Player pCanon;
      Result rr = pCanon.open(canon, canonLen);
      CHECK(rr == Result::OK || rr == Result::UnsupportedVersion,
            "%s re-open canonicalData failed", path);
      if (rr == Result::OK)
        CHECK(pCanon.fileVersion() == 6, "%s canonicalData detected as v%d != v6", path, pCanon.fileVersion());
    }
    printf("OK  %-24s v%d  canon=%zuB  activeScope=0x%04x\n",
           path, p.fileVersion(), canonLen, A.cap.nonNullMask);
  }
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
