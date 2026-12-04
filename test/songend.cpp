// lengthMs() caching and the SongEnd modes (setSongEnd). Usage:
//   songend <embedded-corpus-dir> <pzero.v2m>
// Songs are entered a few seconds before their loop point (play(fromMs) is a
// sequencer fast-forward, no DSP), so every corpus song is covered cheaply.

#include "../src/v2redux.h"
#include "../src/v2sanitize.h"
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
    const uint32_t from = (uint32_t)std::max<long long>(0, len - 3000);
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
    CHECK(t1.open(d.data(), d.size()) == v2redux::Result::OK &&
          t2.open(d.data(), d.size()) == v2redux::Result::OK, "%s: open t1/t2", name.c_str());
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
    // precise end, frame by frame: isPlaying() is true right before endFrame,
    // false at endFrame and stays false (the loop does not stop at the first false)
    bool capped = E > L + cap - 100; // ran into the cap (hung notes / long tail)
    // A capped song ends on the linear fade, checked exactly below; its last 100 ms
    // are ref * <= 0.05, so a loud never-decaying tail (brullwurfel b11, ~0.2) sits
    // just above -40 dBFS there without any hard cut.
    float endPk = peakOf(o1, E > 4410 ? E - 4410 : 0, E);
    CHECK(capped || endPk < 0.01f, "%s: last 100 ms peak %.5f (>= -40 dBFS): hard cut", name.c_str(), endPk);
    Player t3;
    CHECK(t3.open(d.data(), d.size()) == v2redux::Result::OK, "%s: open t3", name.c_str());
    t3.setSongEnd(Player::SongEnd::AfterTail, CAP);
    t3.play(from);
    uint64_t endFrame = 0; // frames rendered when isPlaying() first went false
    {
      float fr[2];
      bool seenEnd = false, stayed = true;
      for (uint64_t done = 0; done < L + cap + 50; done++) {
        bool pl = t3.isPlaying();
        if (!pl && !seenEnd) { seenEnd = true; endFrame = done; }
        if (pl && seenEnd) stayed = false;
        t3.render(fr, 1);
      }
      CHECK(seenEnd && stayed, "%s: isPlaying() did not end cleanly", name.c_str());
      CHECK(endFrame > 0 && endFrame >= L, "%s: ended before the loop point (%llu)", name.c_str(),
            (unsigned long long)endFrame);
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
      CHECK(endFrame < L + cap, "%s: uncapped song ended at the cap", name.c_str());
      CHECK(endFrame >= E, "%s: isPlaying() ended before the last audible frame", name.c_str());
    }
    printf("%-18s len %6.1fs  tail %6.0f ms%s%s\n", name.c_str(), len / 1000.0,
           (double)(E - L) * 1000.0 / SR, capped ? "  CAPPED+FADE" : "",
           name == "kkrieger.v2m" ? "  (hung notes)" : "");
    if (name == "kkrieger.v2m")
      CHECK(capped, "kkrieger: expected to hit the cap (hung notes)");

    if (name == "kkrieger.v2m") {
      const uint64_t loopAbsU = start + L;
      // expected AfterTail output for plain-render sample `ref` at tail frame t
      auto expect = [&](float v, uint64_t t, uint64_t capF) {
        uint64_t fl = capF < 88200 ? capF : 88200;
        return t >= capF - fl ? v * ((float)(capF - t) / (float)fl) : v;
      };

      // play(fromMs) landing inside the fade window still fades (no jump to
      // unity gain and no hard cut at the cap)
      {
        uint32_t sf = (uint32_t)((loopAbsU + cap - SR) * 1000 / SR); // ~1 s before the cap
        uint64_t sfFrames = (uint64_t)sf * SR / 1000;
        Player ps, pr;
        CHECK(ps.open(d.data(), d.size()) == v2redux::Result::OK &&
              pr.open(d.data(), d.size()) == v2redux::Result::OK, "seek: open");
        ps.setSongEnd(Player::SongEnd::AfterTail, CAP);
        ps.play(sf); pr.play(sf);
        const uint64_t N = SR + 2000;
        std::vector<float> os = renderChunks(ps, N, 1), rs = renderChunks(pr, N, 0);
        bool okG = true;
        uint64_t n = 0; // frames until the end
        while (n < N && !(os[2 * n] == 0.0f && os[2 * n + 1] == 0.0f && sfFrames + n >= loopAbsU + cap)) {
          uint64_t t = sfFrames + n - loopAbsU;
          if (os[2 * n] != expect(rs[2 * n], t, cap) || os[2 * n + 1] != expect(rs[2 * n + 1], t, cap)) okG = false;
          n++;
        }
        CHECK(okG, "seek into fade window: output is not ref * linear gain");
        CHECK(n == loopAbsU + cap - sfFrames, "seek into fade window: ended after %llu frames", (unsigned long long)n);
        CHECK(!ps.isPlaying(), "seek into fade window: still playing");
        CHECK(peakOf(os, n > 4410 ? n - 4410 : 0, n) < 0.01f, "seek into fade window: hard cut at the cap");
        CHECK(fabsf(os[0]) < 0.6f * std::max(fabsf(rs[0]), 1e-3f) + 1e-6f, "seek into fade window: no gain at the first frame");
        // seeking at/after loop + cap ends immediately
        ps.play((uint32_t)((loopAbsU + cap + SR) * 1000 / SR));
        float fr[2]; ps.render(fr, 1);
        CHECK(!ps.isPlaying(), "seek beyond loop + cap: still playing");
      }

      // short caps: the fade covers the whole tail (0 < cap < 2000 ms)
      {
        const uint32_t C1 = 1000;
        const uint64_t cap1 = (uint64_t)C1 * SR / 1000;
        Player p1;
        CHECK(p1.open(d.data(), d.size()) == v2redux::Result::OK, "cap1: open");
        p1.setSongEnd(Player::SongEnd::AfterTail, C1);
        p1.play(from);
        std::vector<float> o = renderChunks(p1, L + cap1 + 3000, 1);
        bool ok = true;
        for (uint64_t t = 0; t < cap1 && ok; t++) {
          size_t i = (size_t)(L + t) * 2;
          ok = o[i] == expect(ref[i], t, cap1) && o[i + 1] == expect(ref[i + 1], t, cap1);
        }
        CHECK(ok, "maxTailMs=1000: not a linear fade over the whole tail");
        size_t e1 = (size_t)(L + cap1);
        CHECK(peakOf(o, e1 - 4410, e1) < 0.01f, "maxTailMs=1000: hard cut");
        CHECK(peakOf(o, e1, e1 + 3000) == 0.0f, "maxTailMs=1000: output after the cap");
        CHECK(!p1.isPlaying(), "maxTailMs=1000: still playing");
      }

      // switching to AfterTail mid-tail (after the fade point of a 15 s cap
      // would not have been reached yet: here 5 s into the tail, then again
      // inside the fade window)
      for (uint64_t switchT : {(uint64_t)5 * SR, cap - 44100}) {
        Player pm;
        CHECK(pm.open(d.data(), d.size()) == v2redux::Result::OK, "switch: open");
        pm.play(from);
        std::vector<float> o = renderChunks(pm, L + switchT, 1);
        CHECK(pm.isPlaying() == false, "switch: AtLoopPoint should be over");
        pm.setSongEnd(Player::SongEnd::AfterTail, CAP);
        CHECK(pm.isPlaying(), "switch: AfterTail should be playing mid-tail");
        std::vector<float> o2 = renderChunks(pm, cap - switchT + 3000, 1);
        bool ok = true;
        for (uint64_t t = switchT; t < cap && ok; t++) {
          size_t i = (size_t)(L + t) * 2, j = (size_t)(t - switchT) * 2;
          ok = o2[j] == expect(ref[i], t, cap) && o2[j + 1] == expect(ref[i + 1], t, cap);
        }
        CHECK(ok, "switch to AfterTail at %llu: not ref * linear gain", (unsigned long long)switchT);
        size_t en = (size_t)(cap - switchT);
        CHECK(peakOf(o2, en - 4410, en) < 0.01f, "switch to AfterTail: hard cut");
        CHECK(!pm.isPlaying(), "switch to AfterTail: still playing");
      }
    }
  }

  // ---- re-open: no tail state inherited from the previous song --------------
  if (files.size() >= 2) {
    std::vector<uint8_t> da = slurp(dir + "/" + files[0]), db = slurp(dir + "/" + files.back());
    Player p, fresh;
    CHECK(p.open(da.data(), da.size()) == v2redux::Result::OK, "reopen: open A");
    p.setSongEnd(Player::SongEnd::AfterTail, 500);
    fresh.setSongEnd(Player::SongEnd::AfterTail, 500);
    uint32_t lenA = (uint32_t)p.lengthMs();
    p.play(lenA > 1000 ? lenA - 1000 : 0);
    std::vector<float> junk(2 * 4096);
    for (int i = 0; i < 40 && p.isPlaying(); i++) p.render(junk.data(), 4096); // A ends (tailEnded)
    CHECK(!p.isPlaying(), "reopen: A did not end");
    CHECK(p.open(db.data(), db.size()) == v2redux::Result::OK, "reopen: open B");
    CHECK(fresh.open(db.data(), db.size()) == v2redux::Result::OK, "reopen: open fresh B");
    CHECK(p.isPlaying() == fresh.isPlaying(), "reopen: isPlaying() before play() differs from a fresh player");
    uint32_t na[16], nb[16];
    p.getChannelNoteOns(na); fresh.getChannelNoteOns(nb);
    CHECK(!memcmp(na, nb, sizeof na), "reopen: note-on counters differ from a fresh player");
    for (int i = 0; i < 16; i++) CHECK(na[i] == 0, "open: note-on counter %d is %u", i, na[i]);
    uint32_t lenB = (uint32_t)p.lengthMs(), fromB = lenB > 2000 ? lenB - 2000 : 0;
    p.play(fromB); fresh.play(fromB);
    CHECK(p.isPlaying() && fresh.isPlaying(), "reopen: not playing after play()");
    const uint64_t N = (uint64_t)SR * 5;
    std::vector<float> a = renderChunks(p, N, 0), b = renderChunks(fresh, N, 1);
    CHECK(!memcmp(a.data(), b.data(), a.size() * 4), "reopen: render differs from a fresh player");
    CHECK(p.isPlaying() == fresh.isPlaying(), "reopen: end state differs from a fresh player");
  }

  // ---- maxTailMs = 0 ends exactly at the loop point (= AtLoopPoint) ----------
  {
    std::vector<uint8_t> d = slurp(argv[2]);
    Player a, b;
    CHECK(a.open(d.data(), d.size()) == v2redux::Result::OK &&
          b.open(d.data(), d.size()) == v2redux::Result::OK, "cap0: open");
    b.setSongEnd(Player::SongEnd::AfterTail, 0);
    uint32_t from = (uint32_t)std::max<long long>(0, a.lengthMs() - 1000);
    a.play(from); b.play(from);
    float fa[2], fb[2];
    uint64_t na = 0, nb = 0;
    while (a.isPlaying() && na < (uint64_t)SR * 10) { a.render(fa, 1); na++; }
    while (b.isPlaying() && nb < (uint64_t)SR * 10) { b.render(fb, 1); nb++; }
    CHECK(na > 0 && na == nb, "maxTailMs=0 ends after %llu frames, AtLoopPoint after %llu",
          (unsigned long long)nb, (unsigned long long)na);
    b.play(from);
    std::vector<float> o = renderChunks(b, na + 2000, 1);
    CHECK(peakOf(o, (size_t)na, (size_t)na + 2000) == 0.0f, "maxTailMs=0: output after the loop point");
  }

  // ---- full playthrough from 0 (reverb state fully built): the tail ends ----
  // before the cap, and not with a hard cut. fr022_final = shortest corpus
  // song with a long (~11 s) tail.
  {
    std::vector<uint8_t> d = slurp(dir + "/fr022_final.v2m");
    Player p;
    CHECK(p.open(d.data(), d.size()) == v2redux::Result::OK, "playthrough: open");
    p.setSongEnd(Player::SongEnd::AfterTail, CAP);
    p.play(0);
    const uint64_t loopF = (uint64_t)p.lengthMs() * SR / 1000, cap = (uint64_t)CAP * SR / 1000;
    std::vector<float> o;
    std::vector<float> chunk(2 * 4096);
    while (p.isPlaying() && o.size() < 2 * (loopF + cap + 4096)) {
      p.render(chunk.data(), 4096);
      o.insert(o.end(), chunk.begin(), chunk.end());
    }
    size_t E = o.size() / 2;
    while (E > 0 && o[2 * E - 2] == 0.0f && o[2 * E - 1] == 0.0f) E--;
    CHECK(!p.isPlaying(), "playthrough: still playing");
    CHECK(E > loopF + SR && E < loopF + cap - 2 * SR, "playthrough: tail %.1f s, expected a long tail ending before the cap",
          ((double)E - (double)loopF) / SR);
    CHECK(peakOf(o, E - 4410, E) < 0.01f, "playthrough: last 100 ms peak %.5f (hard cut)", peakOf(o, E - 4410, E));
    printf("playthrough fr022_final: tail %.0f ms\n", ((double)E - (double)loopF) * 1000.0 / SR);
  }

  // Non-finite output policy (src/v2sanitize.h): Player::render replaces NaN/Inf
  // with 0.0f before the AfterTail quiet detection (no repo song produces NaN, so
  // the sanitizer is tested directly; render() calls it on every path).
  {
    float buf[8] = { 0.5f, NAN, -INFINITY, -0.25f, INFINITY, 1e-30f, -NAN, 0.0f };
    uint32_t bad = v2redux::detail::sanitizeSamples(buf, 8);
    CHECK(bad == 4, "sanitize: replaced %u, expected 4", bad);
    CHECK(buf[0] == 0.5f && buf[3] == -0.25f && buf[5] == 1e-30f, "sanitize: finite samples must be untouched");
    CHECK(buf[1] == 0.0f && buf[2] == 0.0f && buf[4] == 0.0f && buf[6] == 0.0f, "sanitize: non-finite must become 0");
    bool allFinite = true;
    for (float v : buf) allFinite = allFinite && isfinite(v);
    CHECK(allFinite, "sanitize: output still non-finite");
    // a NaN-only tail is silence for the quiet check (peak 0 < 0.001)
    float tail[64]; for (float &v : tail) v = NAN;
    v2redux::detail::sanitizeSamples(tail, 64);
    float pk = 0; for (float v : tail) pk = std::max(pk, fabsf(v));
    CHECK(pk < 0.001f, "sanitize: NaN tail must read as quiet");
  }

  printf(g_fail ? "FAIL: %d check(s)\n" : "PASS: songend\n", g_fail);
  return g_fail ? 1 : 0;
}
