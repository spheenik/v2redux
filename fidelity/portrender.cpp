// portrender -- render a v2m through the v2redux port at a named era profile
// (or custom delta-override expression), to raw interleaved stereo float32
// (raw interleaved float32), for oracle A/B.
//
//   portrender <file.v2m> <out.f32> <seconds> [era_spec] [chan_mask_hex]
//
// era_spec (default auto):
//   auto | fr08 | flybye | fr014 | fr019 | fr022 | candytron | brullwurfel |
//   kkrieger2004 | 12dolls | werkkzeug1 | v5public | werkkzeug3 | release2004 |
//   v0..v6
//   The named demo profiles carry the host x87 setup mode traced from that
//   demo image (Era::withHostFpu): candytron/kkrieger2004 = PC24_DOWN,
//   fr014/flybye = PC53_CHOP, fr08/fr019/fr022 = PC24_NEAREST. (Applied HERE, not in
//   the library's eras:: profiles.) Override with "+hostfpu=default|nearest|
//   down|chop". "+renderfpu=nearest|pc24chop|pc64chop" selects the render-time
//   x87 CW (Era::renderFpu).
//   Optionally suffixed with "+DELTA_NAME=old|new" overrides, e.g.:
//   v6+DELTA_POLY_32=old+DELTA_NO_MOOG=old+DELTA_NO_VOICE_DCF=old
#include "v2redux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace v2redux;

struct DeltaName { const char *name; V2Delta d; };
static const DeltaName kDeltaNames[] = {
  { "ENV_CURVES",           DELTA_ENV_CURVES },
  { "FRAME256",             DELTA_FRAME256 },
  { "ENV_CLAMP_SUSREL",     DELTA_ENV_CLAMP_SUSREL },
  { "OSC_BOXFILTER",        DELTA_OSC_BOXFILTER },
  { "NOISE_LCG_MSVC",       DELTA_NOISE_LCG_MSVC },
  { "NATIVE_FSIN",          DELTA_NATIVE_FSIN },
  { "NATIVE_FPATAN",        DELTA_NATIVE_FPATAN },
  { "OSC_FREQ_CONST",       DELTA_OSC_FREQ_CONST },
  { "NO_DCOFFSET",          DELTA_NO_DCOFFSET },
  { "CRUSHER_SPLIT_GAIN1",  DELTA_CRUSHER_SPLIT_GAIN1 },
  { "PGMCHANGE_V0",         DELTA_PGMCHANGE_V0 },
  { "TICK_BEFORE_SET",      DELTA_TICK_BEFORE_SET },
  { "SUBFRAME_RENDER",      DELTA_SUBFRAME_RENDER },
  { "NO_VOICE_DCF",         DELTA_NO_VOICE_DCF },
  { "NO_MASTER_DCF",        DELTA_NO_MASTER_DCF },
  { "NO_MOOG",              DELTA_NO_MOOG },
  { "KEYSYNC_OSC_ONLY",     DELTA_KEYSYNC_OSC_ONLY },
  { "RVB_E_FULLPREC",       DELTA_RVB_E_FULLPREC },
  { "NO_COMP_BOOST",        DELTA_NO_COMP_BOOST },
  { "NO_AUX_BUSSES",        DELTA_NO_AUX_BUSSES },
  { "NO_RVB_LOWCUT",        DELTA_NO_RVB_LOWCUT },
  { "CC6_HICUT",            DELTA_CC6_HICUT },
  { "RDTSC_SEED",           DELTA_RDTSC_SEED },
  { "NO_FM_OSC",            DELTA_NO_FM_OSC },
  { "NO_CHAN_DCF",          DELTA_NO_CHAN_DCF },
  { "POLY_16",              DELTA_POLY_16 },
  { "POLY_32",              DELTA_POLY_32 },
  { "CHANMOD_NO_VOICE_SRC", DELTA_CHANMOD_NO_VOICE_SRC },
  { "NO_RONAN_CHANNEL",     DELTA_NO_RONAN_CHANNEL },
  { "SVF_NO_DCO_UNDO",      DELTA_SVF_NO_DCO_UNDO },
  { "NO_MODSRC_NOTE",       DELTA_NO_MODSRC_NOTE },
  { "LFO_SH_LCG_MSVC",      DELTA_LFO_SH_LCG_MSVC },
  { "RONAN_MEMSET_RESET",   DELTA_RONAN_MEMSET_RESET },
  { "RONAN_POW_FIST",       DELTA_RONAN_POW_FIST },
};

static bool findDelta(const char *s, V2Delta &out)
{
  if (!strncmp(s, "DELTA_", 6)) s += 6;
  for (size_t i = 0; i < sizeof(kDeltaNames) / sizeof(kDeltaNames[0]); i++) {
    if (!strcmp(s, kDeltaNames[i].name)) { out = kDeltaNames[i].d; return true; }
  }
  return false;
}

static Era pickBaseEra(const char *name)
{
  if (!strcmp(name, "fr08"))         return eras::fr08.withHostFpu(HOSTFPU_PC24_NEAREST);
  if (!strcmp(name, "flybye"))       return eras::flybye.withHostFpu(HOSTFPU_PC53_CHOP);
  if (!strcmp(name, "fr014"))        return eras::fr014.withHostFpu(HOSTFPU_PC53_CHOP);
  if (!strcmp(name, "fr019"))        return eras::fr019.withHostFpu(HOSTFPU_PC24_NEAREST);
  if (!strcmp(name, "fr022"))        return eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST);
  if (!strcmp(name, "candytron"))    return eras::candytron.withHostFpu(HOSTFPU_PC24_DOWN);
  if (!strcmp(name, "brullwurfel"))  return eras::brullwurfel.withHostFpu(HOSTFPU_PC53_CHOP);
  if (!strcmp(name, "kkrieger2004")) return eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN);
  if (!strcmp(name, "v5public"))     return eras::v5public;
  if (!strcmp(name, "12dolls"))      return eras::v5public.withHostFpu(HOSTFPU_PC53_NEAREST).withRonanShape(RONAN_SHAPE_12DOLLS);
  if (!strcmp(name, "werkkzeug1"))   return eras::werkkzeug1.withHostFpu(HOSTFPU_PC24_NEAREST); // + PC64_CHOP render (in the profile)
  if (!strcmp(name, "werkkzeug3"))   return eras::werkkzeug3;
  if (!strcmp(name, "release2004"))  return eras::release2004;
  if (!strcmp(name, "auto"))         return Era::Auto();
  if (name[0] == 'v' && name[1] >= '0' && name[1] <= '6' && name[2] == '\0')
    return Era::v(name[1] - '0');
  fprintf(stderr, "portrender: unknown base era '%s'\n", name);
  exit(4);
}

static Era pickEra(const char *spec)
{
  char *copy = strdup(spec);
  char *tok = strtok(copy, "+");
  Era era = tok ? pickBaseEra(tok) : Era::Auto();
  while ((tok = strtok(NULL, "+")) != NULL) {
    char *eq = strchr(tok, '=');
    if (!eq) { fprintf(stderr, "portrender: bad override '%s'\n", tok); exit(4); }
    *eq = '\0';
    const char *val = eq + 1;
    if (!strcmp(tok, "hostfpu")) {
      if      (!strcmp(val, "default")) era = era.withHostFpu(HOSTFPU_DEFAULT);
      else if (!strcmp(val, "nearest")) era = era.withHostFpu(HOSTFPU_PC24_NEAREST);
      else if (!strcmp(val, "down"))        era = era.withHostFpu(HOSTFPU_PC24_DOWN);
      else if (!strcmp(val, "chop"))        era = era.withHostFpu(HOSTFPU_PC53_CHOP);
      else if (!strcmp(val, "pc53nearest")) era = era.withHostFpu(HOSTFPU_PC53_NEAREST);
      else { fprintf(stderr, "portrender: bad hostfpu '%s'\n", val); exit(4); }
      continue;
    }
    if (!strcmp(tok, "renderfpu")) {   // render-time x87 CW (Era::renderFpu)
      if      (!strcmp(val, "nearest")) era = era.withRenderFpu(RENDERFPU_PC24_NEAREST);
      else if (!strcmp(val, "pc24chop")) era = era.withRenderFpu(RENDERFPU_PC24_CHOP);
      else if (!strcmp(val, "pc64chop")) era = era.withRenderFpu(RENDERFPU_PC64_CHOP);
      else { fprintf(stderr, "portrender: bad renderfpu '%s'\n", val); exit(4); }
      continue;
    }
    if (!strcmp(tok, "ronanshape")) {
      if      (!strcmp(val, "default")) era = era.withRonanShape(RONAN_SHAPE_DEFAULT);
      else if (!strcmp(val, "brullwurfel")) era = era.withRonanShape(RONAN_SHAPE_BRULLWURFEL);
      else if (!strcmp(val, "12dolls")) era = era.withRonanShape(RONAN_SHAPE_12DOLLS);
      else { fprintf(stderr, "portrender: bad ronanshape '%s'\n", val); exit(4); }
      continue;
    }
    V2Delta d;
    if (!findDelta(tok, d)) { fprintf(stderr, "portrender: unknown delta '%s'\n", tok); exit(4); }
    if (!strcmp(val, "old") || !strcmp(val, "Old") || !strcmp(val, "0"))
      era = era.with(d, Era::Old);
    else if (!strcmp(val, "new") || !strcmp(val, "New") || !strcmp(val, "1"))
      era = era.with(d, Era::New);
    else { fprintf(stderr, "portrender: bad delta value '%s'\n", val); exit(4); }
  }
  free(copy);
  return era;
}

int main(int argc, char **argv)
{
  if (argc < 4) {
    fprintf(stderr, "usage: portrender <file.v2m> <out.f32> <seconds> [era_spec] [chan_mask_hex]\n");
    return 1;
  }
  const char *in = argv[1], *out = argv[2];
  long total = (long)(atof(argv[3]) * 44100.0);
  Era era = (argc > 4) ? pickEra(argv[4]) : Era::Auto();
  uint32_t chanMask = (argc > 5) ? (uint32_t)strtoul(argv[5], NULL, 0) : 0xFFFFu;

  FILE *f = fopen(in, "rb");
  if (!f) { fprintf(stderr, "cannot open %s\n", in); return 1; }
  fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
  void *data = malloc((size_t)len);
  if (!data || fread(data, 1, (size_t)len, f) != (size_t)len) {
    fprintf(stderr, "short read\n"); return 2;
  }
  fclose(f);

  Player p;
  Result r = p.open(data, (size_t)len, era);
  free(data);
  if (r != Result::OK) {
    fprintf(stderr, "%s: open failed (result %d, v%d)\n", in, (int)r, p.fileVersion());
    return 3;
  }
  p.setChannelMask(chanMask);
  {
    const Era e = p.era();
    if (e.renderFpu != effectiveRenderFpu(e))
      fprintf(stderr, "portrender: WARNING: era '%s' requests render CW '%s' but it is only valid "
                      "on eras::werkkzeug1; rendering with '%s' instead\n",
              eraProfileName(e), renderFpuName(e.renderFpu), renderFpuName(effectiveRenderFpu(e)));
  }
  p.play(0);

  FILE *o = fopen(out, "wb");
  if (!o) { fprintf(stderr, "cannot write %s\n", out); return 1; }
  static float buf[2 * 4096];
  for (long done = 0; done < total; ) {
    long n = total - done < 4096 ? total - done : 4096;
    p.render(buf, (uint32_t)n);
    fwrite(buf, 2 * sizeof(float), (size_t)n, o);
    done += n;
  }
  fclose(o);
  return 0;
}
