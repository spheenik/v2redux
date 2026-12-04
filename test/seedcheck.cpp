// setSeed must reach the LFO sample-and-hold seed: for a song that uses an S&H
// LFO, setSeed(nonzero) changes the output, setSeed(0) equals the default, and
// the same nonzero seed is reproducible.

#include "../src/v2redux.h"
#include <stdio.h>
#include <stdlib.h>
#include <vector>

static std::vector<uint8_t> slurp(const char *p)
{
  FILE *f = fopen(p, "rb");
  if (!f) { fprintf(stderr, "cannot open %s\n", p); exit(1); }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  std::vector<uint8_t> v((size_t)n);
  if (fread(v.data(), 1, v.size(), f) != v.size()) exit(1);
  fclose(f);
  return v;
}

static std::vector<float> render(const std::vector<uint8_t> &song, bool useSeed, uint64_t seed, uint32_t frames)
{
  v2redux::Player p;
  if (p.open(song.data(), song.size()) != v2redux::Result::OK) exit(2);
  if (useSeed) p.setSeed(seed);
  p.play(0);
  std::vector<float> out(2 * frames);
  p.render(out.data(), frames);
  return out;
}

int main(int argc, char **argv)
{
  const char *f = argc > 1 ? argv[1] : "corpus/embedded/fr019.v2m"; // S&H LFO used within 20 s
  const uint32_t FRAMES = 44100 * (argc > 2 ? atoi(argv[2]) : 20);
  std::vector<uint8_t> song = slurp(f);
  std::vector<float> def = render(song, false, 0, FRAMES);
  std::vector<float> z = render(song, true, 0, FRAMES);
  std::vector<float> s1 = render(song, true, 12345, FRAMES);
  std::vector<float> s1b = render(song, true, 12345, FRAMES);
  if (def != z) { printf("FAIL: setSeed(0) != default\n"); return 1; }
  if (s1 != s1b) { printf("FAIL: same seed not reproducible\n"); return 1; }
  if (s1 == def) { printf("FAIL: setSeed(12345) did not change the output\n"); return 1; }
  printf("seedcheck OK\n");
  return 0;
}
