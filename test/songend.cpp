// lengthMs() caching and the SongEnd modes (setSongEnd). Usage:
//   songend <embedded-corpus-dir> <pzero.v2m>
// Songs are entered a few seconds before their loop point (play(fromMs) is a
// sequencer fast-forward, no DSP), so every corpus song is covered cheaply.

#include "../src/v2redux.h"
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>

using v2redux::Player;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static std::vector<uint8_t> slurp(const std::string &p)
{
  FILE *f = fopen(p.c_str(), "rb");
  if (!f) { fprintf(stderr, "cannot open %s\n", p.c_str()); exit(1); }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  std::vector<uint8_t> v((size_t)n);
  if (fread(v.data(), 1, v.size(), f) != v.size()) exit(1);
  fclose(f);
  return v;
}

// render exactly `total` frames in chunks; mode 0 = fixed `step`, 1 = varying
static std::vector<float> renderChunks(Player &p, uint64_t total, int mode)
{
  std::vector<float> out((size_t)total * 2);
  uint64_t done = 0, rng = 12345;
  while (done < total) {
    uint32_t n = 4096;
    if (mode == 1) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; n = 1 + (uint32_t)((rng >> 33) % 5000); }
    if (n > total - done) n = (uint32_t)(total - done);
    p.render(&out[(size_t)done * 2], n);
    done += n;
  }
  return out;
}

static float peakOf(const std::vector<float> &v, size_t f0, size_t f1)
{
  float m = 0;
  for (size_t i = f0 * 2; i < f1 * 2; i++) m = std::max(m, fabsf(v[i]));
  return m;
}

int main(int argc, char **argv)
{
  if (argc < 3) { fprintf(stderr, "usage: songend <embedded dir> <pzero.v2m>\n"); return 2; }
  const std::string dir = argv[1];
  const uint32_t CAP = 15000, SR = 44100;

  // ---- lengthMs(): cached, no side effects ----------------------------------
  {
    std::vector<uint8_t> d = slurp(argv[2]);
    Player a, b;
    CHECK(a.lengthMs() == 0, "lengthMs before open != 0");
    if (a.open(d.data(), d.size()) != v2redux::Result::OK ||
        b.open(d.data(), d.size()) != v2redux::Result::OK) return 2;
    long long len = a.lengthMs();
    CHECK(len > 0 && b.lengthMs() == len, "lengthMs unstable");
    a.play(0); b.play(0);
    const uint32_t N = SR * 4;
    std::vector<float> ra(2 * N), rb(2 * N);
    for (uint32_t done = 0; done < N; done += 900) {
      a.render(&ra[2 * done], 900);
      CHECK(a.lengthMs() == len, "lengthMs changed during playback");
      b.render(&rb[2 * done], 900);
    }
    CHECK(!memcmp(ra.data(), rb.data(), ra.size() * 4), "lengthMs() call during playback changed the render");
    CHECK(a.lengthMs() == len, "lengthMs changed after playback");
    printf("lengthMs pzero = %lld\n", len);
  }

  std::vector<std::string> files;
  if (DIR *dp = opendir(dir.c_str())) {
    while (dirent *e = readdir(dp)) {
      std::string n = e->d_name;
      if (n.size() > 4 && n.substr(n.size() - 4) == ".v2m") files.push_back(n);
    }
    closedir(dp);
  }
  std::sort(files.begin(), files.end());
  CHECK(!files.empty(), "no corpus songs in %s", dir.c_str());

  for (const std::string &name : files) {
    std::vector<uint8_t> d = slurp(dir + "/" + name);
    Player p;
    if (p.open(d.data(), d.size()) != v2redux::Result::OK) { CHECK(false, "%s: open", name.c_str()); continue; }
    const long long len = p.lengthMs();
    const uint32_t from = (uint32_t)(len - 3000);
    const uint64_t start = (uint64_t)from * SR / 1000;

    // AtLoopPoint: isPlaying() false at the loop point. Single-frame renders
    // locate it exactly; it must be within one render chunk (4096) of lengthMs.
    p.play(from);
    CHECK(p.isPlaying(), "%s: not playing after play()", name.c_str());
    uint64_t L = 0; // frames from the seek point to the loop point
    {
      float fr[2];
      while (p.isPlaying() && L < (uint64_t)SR * 10) { p.render(fr, 1); L++; }
    }
    int64_t loopAbs = (int64_t)(start + L), lenFrames = (int64_t)len * SR / 1000;
    CHECK(loopAbs <= lenFrames + 44 && loopAbs >= lenFrames - 44 - 44100 / 1000,
          "%s: AtLoopPoint end %lld frames vs lengthMs %lld", name.c_str(), (long long)loopAbs, (long long)lenFrames);
    CHECK(L < (uint64_t)SR * 10, "%s: never stopped", name.c_str());

    // reference: plain render (AtLoopPoint) of the loop + cap frames
    const uint64_t cap = (uint64_t)CAP * SR / 1000, total = L + cap + 5000;
    p.play(from);
    std::vector<float> ref = renderChunks(p, total, 0);

    // AfterTail, two chunk partitions
    Player t1, t2;
    t1.open(d.data(), d.size()); t2.open(d.data(), d.size());
    t1.setSongEnd(Player::SongEnd::AfterTail, CAP);
    t2.setSongEnd(Player::SongEnd::AfterTail, CAP);
    t1.play(from); t2.play(from);
    CHECK(t1.isPlaying(), "%s: AfterTail not playing after play()", name.c_str());
    std::vector<float> o1 = renderChunks(t1, total, 0), o2 = renderChunks(t2, total, 1);
    CHECK(!memcmp(o1.data(), o2.data(), o1.size() * 4), "%s: AfterTail not chunk-size invariant", name.c_str());
    CHECK(!t1.isPlaying() && !t2.isPlaying(), "%s: AfterTail still playing after loop+cap", name.c_str());

    // identical to the plain render up to the loop point
    CHECK(!memcmp(o1.data(), ref.data(), (size_t)L * 8), "%s: AfterTail differs before loop point", name.c_str());

    size_t E = total; // end = after the last non-zero frame
    while (E > 0 && o1[2 * E - 2] == 0.0f && o1[2 * E - 1] == 0.0f) E--;
    CHECK(E >= L, "%s: ended before the loop point", name.c_str());
    CHECK(E <= L + cap, "%s: ends %llu frames after the loop point (cap %llu)", name.c_str(),
          (unsigned long long)(E - L), (unsigned long long)cap);
    float endPk = peakOf(o1, E > 4410 ? E - 4410 : 0, E);
    CHECK(endPk < 0.01f, "%s: last 100 ms peak %.5f (>= -40 dBFS): hard cut", name.c_str(), endPk);

    // precise end: still playing one frame before, over right at the end
    bool capped = E > L + cap - 100; // ran into the cap (hung notes / long tail)
    Player t3; t3.open(d.data(), d.size());
    t3.setSongEnd(Player::SongEnd::AfterTail, CAP);
    t3.play(from);
    std::vector<float> scratch(2 * (L + cap));
    uint64_t endFrame = 0; // total frames rendered when isPlaying() first went false
    {
      uint64_t done = 0;
      while (t3.isPlaying() && done < L + cap + 10) { t3.render(&scratch[0], 1); done++; if (done >= L + cap) break; }
      endFrame = done;
    }
    if (capped) {
      CHECK(endFrame == L + cap, "%s: capped end at %llu, expected %llu", name.c_str(),
            (unsigned long long)endFrame, (unsigned long long)(L + cap));
      // fade: unfaded before cap-2000 ms, ref * linear gain inside it
      const uint64_t fl = 88200, fs = cap - fl;
      bool pre = !memcmp(&o1[(size_t)L * 2], &ref[(size_t)L * 2], (size_t)fs * 8);
      CHECK(pre, "%s: capped song altered before the fade", name.c_str());
      bool fadeOk = true;
      for (uint64_t k = 0; k < fl && fadeOk; k++) {
        float g = (float)(fl - k) / (float)fl;
        size_t i = (size_t)(L + fs + k) * 2;
        fadeOk = o1[i] == ref[i] * g && o1[i + 1] == ref[i + 1] * g;
      }
      CHECK(fadeOk, "%s: fade-out not the expected linear ramp", name.c_str());
    } else {
      CHECK(endFrame <= L + cap, "%s: end after cap", name.c_str());
    }
    printf("%-18s len %6.1fs  tail %6.0f ms%s%s\n", name.c_str(), len / 1000.0,
           (double)(E - L) * 1000.0 / SR, capped ? "  CAPPED+FADE" : "",
           name == "kkrieger.v2m" ? "  (hung notes)" : "");
    if (name == "kkrieger.v2m")
      CHECK(capped, "kkrieger: expected to hit the cap (hung notes)");
  }

  printf(g_fail ? "FAIL: %d check(s)\n" : "PASS: songend\n", g_fail);
  return g_fail ? 1 : 0;
}
