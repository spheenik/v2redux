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

static int check(const char *f, uint32_t frames)
{
  std::vector<uint8_t> song = slurp(f);
  std::vector<float> def = render(song, false, 0, frames);
  std::vector<float> z = render(song, true, 0, frames);
  std::vector<float> s1 = render(song, true, 12345, frames);
  std::vector<float> s1b = render(song, true, 12345, frames);
  if (def != z) { printf("FAIL %s: setSeed(0) != default\n", f); return 1; }
  if (s1 != s1b) { printf("FAIL %s: same seed not reproducible\n", f); return 1; }
  if (s1 == def) { printf("FAIL %s: setSeed(12345) did not change the output\n", f); return 1; }
  printf("ok %s\n", f);
  return 0;
}

// usage: seedcheck <seconds> <song>...   Each song must make the seed audible.
// fr019 uses an S&H LFO within 20 s; flybye has no S&H LFO but an audible noise
// oscillator without keysync (its seed is not re-applied by any note-on re-init).
int main(int argc, char **argv)
{
  if (argc < 3) { fprintf(stderr, "usage: seedcheck <seconds> <song>...\n"); return 2; }
  uint32_t frames = 44100 * (uint32_t)atoi(argv[1]);
  int bad = 0;
  for (int i = 2; i < argc; i++) bad |= check(argv[i], frames);
  if (!bad) printf("seedcheck OK\n");
  return bad;
}
