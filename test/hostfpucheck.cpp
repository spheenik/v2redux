// hostfpucheck -- the host x87 setup mode (Era::withHostFpu) applies the
// traced tables to the GLOBAL FX instances only, and only inside its domain.
// Includes v2core.cpp directly (like the original port.cpp) to reach V2Synth's
// reverb/delay/compr state; links only ronan.cpp.
#include "../src/v2core.cpp"
#include <stdio.h>
#include <vector>

static int fails = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } \
  } while (0)

static unsigned bitsf(float f) { unsigned u; memcpy(&u, &f, 4); return u; }

struct Rig {
  std::vector<char> mem;
  V2Synth *s;
  Rig(int base, HostFpu m, int sr = 44100) : mem(synthGetSize() + 64)
  {
    void *syn = (void *)(((uintptr_t)mem.data() + 63) & ~(uintptr_t)63);
    memset(syn, 0, synthGetSize());
    static unsigned char patchmap[1024];
    synthInit(syn, patchmap, sr);
    synthSetEra(syn, base, 0u, 0u);
    if (m != HOSTFPU_DEFAULT) synthSetHostFpu(syn, (int)m);
    s = (V2Synth *)syn;
  }
  // full Era (override masks + host mode), e.g. eras::brullwurfel
  Rig(const Era &e, int sr = 44100) : mem(synthGetSize() + 64)
  {
    void *syn = (void *)(((uintptr_t)mem.data() + 63) & ~(uintptr_t)63);
    memset(syn, 0, synthGetSize());
    static unsigned char patchmap[1024];
    synthInit(syn, patchmap, sr);
    synthSetEra(syn, e.base, e.overridden, e.forcedNew);
    if (e.hostFpu != HOSTFPU_DEFAULT) synthSetHostFpu(syn, (int)e.hostFpu);
    s = (V2Synth *)syn;
  }
  // globals: rvb{revtime,highcut,lowcut,vol} md{amount,fb,ll,rl,mrate,mdepth,mphase}
  //          vlowcut vhighcut comp{mode,stereo,autogain,lookahead,thresh,ratio,att,rel,outgain}
  void set(int revtime, int highcut, int lowcut, int vol, int amount, int fb,
           int mrate, int mdepth, int autogain, int look, int thr, int att,
           int rel, int outgain)
  {
    unsigned char g[32] = {0};
    g[0] = revtime; g[1] = highcut; g[2] = lowcut; g[3] = vol;
    g[4] = amount; g[5] = fb; g[8] = mrate; g[9] = mdepth; g[10] = 64;
    g[13] = 1; g[15] = autogain; g[16] = look; g[17] = thr; g[18] = 64;
    g[19] = att; g[20] = rel; g[21] = outgain;
    synthSetGlobals(s, g);
  }
};

static void checkTable(const hostfpu::Table &T, const Era &e, bool lowcut)
{
  const int v[] = { 0, 1, 37, 64, 100, 127 };
  for (int a : v) for (int b : { 0, 5, 90, 127 }) {
    Rig r(e);
    r.set(a, a, b, a, b, a, a, b, 0, a, a, b, a, b);
    V2Synth *s = r.s;
    CHECK(bitsf(s->reverb.gainc[0]) == T.rvGainc0[a] && bitsf(s->reverb.gainc[3]) == T.rvGainc3[a], "gainc %d", a);
    CHECK(bitsf(s->reverb.gaina[1]) == T.rvGaina1[a], "gaina %d", a);
    CHECK(bitsf(s->reverb.gainin) == T.rvGainin[a] && bitsf(s->reverb.damp) == T.rvDamp[a], "gainin/damp %d", a);
    if (lowcut) CHECK(bitsf(s->reverb.lowcut) == T.rvLowcut[b], "lowcut %d", b);
    CHECK((unsigned)s->delay.mfreq == T.mdMfreq[a] && s->delay.mmaxoffs == T.mdMmaxoffs[b], "mfreq/mmaxoffs");
    CHECK(bitsf(s->delay.fbval) == T.mdFbval[a], "fbval %d", a);
    CHECK(bitsf(s->delay.dryout) == T.mdDryout[b] && bitsf(s->delay.wetout) == T.mdEffout[b], "dry/eff %d", b);
    CHECK(s->compr.dblen == T.cpDblen[a], "dblen %d", a);
    CHECK(bitsf(s->compr.invol) == T.cpInvol[a], "invol %d", a);
    CHECK(bitsf(s->compr.outvol) == hostfpu::outvol0(T, a, b), "outvol0 %d %d", a, b);
    r.set(a, a, b, a, b, a, a, b, 1, a, a, b, a, b);
    CHECK(bitsf(r.s->compr.outvol) == T.cpOutvol1[b], "outvol1 %d", b);
    CHECK(bitsf(r.s->compr.attack) == T.cpAttack[b] && bitsf(r.s->compr.release) == T.cpRelease[a], "att/rel");
  }
}

static void checkTable(const hostfpu::Table &T, int base, HostFpu m, bool lowcut)
{
  checkTable(T, Era::v(base).withHostFpu(m), lowcut);
}

// FNV-1a 64 over the full [threshold][outgain] outvol0 grid as seen through the
// accessor the port uses; must equal the hash of the ground-truth JSON grid.
static void checkOutvol0Hash(const char *name, const hostfpu::Table &T)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for (int j = 0; j < 128; j++)
    for (int k = 0; k < 128; k++) {
      uint32_t w = hostfpu::outvol0(T, j, k);
      for (int sh = 0; sh < 32; sh += 8) { h ^= (w >> sh) & 0xffu; h *= 0x100000001b3ull; }
    }
  CHECK(h == T.cpOutvol0Hash, "%s outvol0 full-grid hash %016llx != %016llx", name,
        (unsigned long long)h, (unsigned long long)T.cpOutvol0Hash);
}

// ---- golden values: copied from the ground-truth JSONs (NOT the header) -------
// gt/tbl_candytron.json (CW 143f) -> PC24_DOWN; gt/tbl_fr014.json (CW 1e3f) ->
// PC53_CHOP. Key paths: tables[cw][<word>]["values"][<param>] and
// outvol3d[cw]["autogain0"|"autogain1"]["outvol[threshold][outgain]"][thr][og].
struct Golden {
  unsigned gainc0_50, gainc3_100, gaina1_37, gainin_90, damp_70, lowcut_60;
  unsigned mfreq_110, mmaxoffs_120, fbval_100, dry_90, eff_90;
  unsigned invol_40, att_60, rel_50, dblen_30;
  unsigned ov0_40_70, ov0_100_20, ov1_70, ov1_20;
};
// candytron, tables["143f"]
static const Golden kGoldDown = {
  0x3f729468u,  // rv_gainc0[50]
  0x3f7ae15au,  // rv_gainc3[100]
  0x3f7e952cu,  // rv_gaina1[37]
  0x3f340000u,  // rv_gainin[90]
  0x3f0bffffu,  // rv_damp[70]   (differs from fr014's 3f0c0000)
  0x3d45c0ffu,  // rv_lowcut[60]
  0x000b5d24u,  // md_mfreq[110]
  0x000003bfu,  // md_mmaxoffs[120]
  0x3f100000u,  // md_fbval[100]
  0x3f180000u,  // md_dryout[90]
  0x3ed00000u,  // md_effout[90]
  0x416ac0c8u,  // cp_invol[40]
  0x3ca5fed6u,  // cp_attack[60]
  0x3c5744fcu,  // cp_release[50]
  0x0000052au,  // cp_dblen[30]
  0x3db504f1u,  // outvol3d.143f.autogain0 [thr 40][og 70]  (non-diagonal)
  0x3e85aac2u,  // outvol3d.143f.autogain0 [thr 100][og 20] (non-diagonal)
  0x3fa5fed6u,  // outvol3d.143f.autogain1 [0][og 70]
  0x3e1837f0u,  // outvol3d.143f.autogain1 [0][og 20]
};
// fr014, tables["1e3f"] (no low-cut stage: lowcut unused)
static const Golden kGoldChop = {
  0x3f729468u, 0x3f7ae15au, 0x3f7e952cu, 0x3f340000u,
  0x3f0c0000u,  // rv_damp[70]
  0u,
  0x000b5d24u, 0x000003bfu, 0x3f100000u, 0x3f180000u, 0x3ed00000u,
  0x416ac0c6u,  // cp_invol[40]
  0x3ca5fed6u, 0x3c5744fcu, 0x0000052au,
  0x3db504f3u,  // outvol3d.1e3f.autogain0 [40][70]
  0x3e85aac3u,  // outvol3d.1e3f.autogain0 [100][20]
  0x3fa5fed6u,  // outvol3d.1e3f.autogain1 [0][70]
  0x3e1837f0u,  // outvol3d.1e3f.autogain1 [0][20]
};
// 12dolls, tables["027f"] (PC53 nearest, Win32 default)
static const Golden kGoldPc53Nearest = {
  0x3f729469u,  // rv_gainc0[50]
  0x3f7ae15bu,  // rv_gainc3[100]
  0x3f7e952cu,  // rv_gaina1[37]
  0x3f340000u,  // rv_gainin[90]
  0x3f0c0000u,  // rv_damp[70]
  0x3d45c100u,  // rv_lowcut[60]
  0x000b5d25u,  // md_mfreq[110]
  0x000003bfu,  // md_mmaxoffs[120]
  0x3f100000u,  // md_fbval[100]
  0x3f180000u,  // md_dryout[90]
  0x3ed00000u,  // md_effout[90]
  0x416ac0c7u,  // cp_invol[40]
  0x3ca5fed7u,  // cp_attack[60]
  0x3c5744fdu,  // cp_release[50]
  0x0000052bu,  // cp_dblen[30]
  0x3db504f3u,  // outvol3d.027f.autogain0 [40][70]
  0x3e85aac3u,  // outvol3d.027f.autogain0 [100][20]
  0x3fa5fed7u,  // outvol3d.027f.autogain1 [0][70]
  0x3e1837f0u,  // outvol3d.027f.autogain1 [0][20]
};

// candytron, tables["1e3f"] (PC53 chop, v5 "lin" code variant; fr-024/fr-029)
static const Golden kGoldChopV5 = {
  0x3f729468u, 0x3f7ae15au, 0x3f7e952cu, 0x3f340000u,
  0x3f0bffffu,  // rv_damp[70]
  0x3d45c0ffu,  // rv_lowcut[60]
  0x000b5d24u, 0x000003bfu, 0x3f100000u, 0x3f180000u, 0x3ed00000u,
  0x416ac0c6u,  // cp_invol[40]
  0x3ca5fed6u, 0x3c5744fcu, 0x0000052au,
  0x3db504f3u,  // outvol3d.1e3f.autogain0 [40][70]
  0x3e85aac3u,  // outvol3d.1e3f.autogain0 [100][20]
  0x3fa5fed6u,  // outvol3d.1e3f.autogain1 [0][70]
  0x3e1837f0u,  // outvol3d.1e3f.autogain1 [0][20]
};

static void checkGolden(const Golden &g, const Era &e, bool lowcut)
{
  // (revtime, highcut, lowcut, vol, amount, fb, mrate, mdepth, autogain, look, thr, att, rel, outgain)
  { Rig r(e);
    r.set(50, 70, 60, 90, 90, 100, 110, 120, 0, 30, 40, 60, 50, 70);
    V2Synth *s = r.s;
    CHECK(bitsf(s->reverb.gainc[0]) == g.gainc0_50, "golden gainc0[50]");
    CHECK(bitsf(s->reverb.gainin) == g.gainin_90, "golden gainin[90]");
    CHECK(bitsf(s->reverb.damp) == g.damp_70, "golden damp[70] %08x", bitsf(s->reverb.damp));
    if (lowcut) CHECK(bitsf(s->reverb.lowcut) == g.lowcut_60, "golden lowcut[60]");
    CHECK((unsigned)s->delay.mfreq == g.mfreq_110, "golden mfreq[110]");
    CHECK((unsigned)s->delay.mmaxoffs == g.mmaxoffs_120, "golden mmaxoffs[120]");
    CHECK(bitsf(s->delay.fbval) == g.fbval_100, "golden fbval[100]");
    CHECK(bitsf(s->delay.dryout) == g.dry_90 && bitsf(s->delay.wetout) == g.eff_90, "golden dry/eff[90]");
    CHECK(bitsf(s->compr.invol) == g.invol_40, "golden invol[40]");
    CHECK(bitsf(s->compr.attack) == g.att_60, "golden attack[60]");
    CHECK(bitsf(s->compr.release) == g.rel_50, "golden release[50]");
    CHECK(s->compr.dblen == g.dblen_30, "golden dblen[30]");
    CHECK(bitsf(s->compr.outvol) == g.ov0_40_70, "golden outvol0[40][70] %08x", bitsf(s->compr.outvol)); }
  { Rig r(e); r.set(100, 70, 60, 90, 90, 100, 110, 120, 0, 30, 100, 60, 50, 20);
    CHECK(bitsf(r.s->reverb.gainc[3]) == g.gainc3_100, "golden gainc3[100]");
    CHECK(bitsf(r.s->compr.outvol) == g.ov0_100_20, "golden outvol0[100][20]"); }
  { Rig r(e); r.set(37, 70, 60, 90, 90, 100, 110, 120, 0, 30, 40, 60, 50, 70);
    CHECK(bitsf(r.s->reverb.gaina[1]) == g.gaina1_37, "golden gaina1[37]"); }
  { Rig r(e); r.set(50, 70, 60, 90, 90, 100, 110, 120, 1, 30, 40, 60, 50, 70);
    CHECK(bitsf(r.s->compr.outvol) == g.ov1_70, "golden outvol1[70]"); }
  { Rig r(e); r.set(50, 70, 60, 90, 90, 100, 110, 120, 1, 30, 100, 60, 50, 20);
    CHECK(bitsf(r.s->compr.outvol) == g.ov1_20, "golden outvol1[20]"); }
}


static void checkGolden(const Golden &g, int base, HostFpu m, bool lowcut)
{
  checkGolden(g, Era::v(base).withHostFpu(m), lowcut);
}

// per-channel chorus/comp never use the tables: identical to default math
static void checkChannelUntouched(int base, HostFpu m)
{
  Rig a(base, m), b(base, HOSTFPU_DEFAULT);
  syVModDel md = {}; md.amount = 90; md.fb = 100; md.llength = 40; md.rlength = 50;
  md.mrate = 110; md.mdepth = 120; md.mphase = 64;
  syVComp cp = {}; cp.mode = 1; cp.autogain = 0; cp.lookahead = 30; cp.threshold = 40;
  cp.ratio = 64; cp.attack = 60; cp.release = 50; cp.outgain = 70;
  for (Rig *r : { &a, &b }) {
    r->s->chansw[0].chorus.set(&md);
    r->s->chansw[0].comp.set(&cp);
  }
  V2ModDel &x = a.s->chansw[0].chorus, &y = b.s->chansw[0].chorus;
  V2Comp &c = a.s->chansw[0].comp, &d = b.s->chansw[0].comp;
  CHECK(x.mfreq == y.mfreq && x.mmaxoffs == y.mmaxoffs && x.mphase == y.mphase &&
        bitsf(x.fbval) == bitsf(y.fbval) && bitsf(x.dryout) == bitsf(y.dryout) &&
        bitsf(x.wetout) == bitsf(y.wetout), "channel chorus differs (mode %d)", (int)m);
  CHECK(c.dblen == d.dblen && bitsf(c.invol) == bitsf(d.invol) &&
        bitsf(c.outvol) == bitsf(d.outvol) && bitsf(c.attack) == bitsf(d.attack) &&
        bitsf(c.release) == bitsf(d.release), "channel comp differs (mode %d)", (int)m);
}

// fr-028 brullwurfel musicdisk engine under its host CW 0x1e3f (src/v2eradb.h kBrullwurfel)
static const Era kBrull = eras::brullwurfel.withHostFpu(HOSTFPU_PC53_CHOP);

int main()
{
  checkTable(hostfpu::kPc24Down, 5, HOSTFPU_PC24_DOWN, true);
  checkTable(hostfpu::kPc53Chop, 3, HOSTFPU_PC53_CHOP, false);
  checkTable(hostfpu::kPc53Chop, 1, HOSTFPU_PC53_CHOP, false);
  checkTable(hostfpu::kPc53Nearest, 5, HOSTFPU_PC53_NEAREST, true);
  checkTable(hostfpu::kPc53ChopV5, 5, HOSTFPU_PC53_CHOP, true);
  checkTable(hostfpu::kPc53ChopLin, kBrull, true);

  checkOutvol0Hash("PC24_DOWN", hostfpu::kPc24Down);
  checkOutvol0Hash("PC53_CHOP", hostfpu::kPc53Chop);
  checkOutvol0Hash("PC53_NEAREST", hostfpu::kPc53Nearest);
  checkOutvol0Hash("PC53_CHOP_V5", hostfpu::kPc53ChopV5);
  checkOutvol0Hash("PC53_CHOP_LIN", hostfpu::kPc53ChopLin);

  checkGolden(kGoldDown, 5, HOSTFPU_PC24_DOWN, true);
  checkGolden(kGoldChop, 3, HOSTFPU_PC53_CHOP, false);
  checkGolden(kGoldChop, 1, HOSTFPU_PC53_CHOP, false);
  checkGolden(kGoldPc53Nearest, 5, HOSTFPU_PC53_NEAREST, true);
  checkGolden(kGoldChopV5, 5, HOSTFPU_PC53_CHOP, true);
  // brullwurfel's own set code traced at CW 0x1e3f: the same table words as
  // candytron's at the golden probes (the two cores differ in the init constants
  // and the global moddel's truncation, checked below)
  checkGolden(kGoldChopV5, kBrull, true);
  checkChannelUntouched(5, HOSTFPU_PC24_DOWN);
  checkChannelUntouched(3, HOSTFPU_PC53_CHOP);
  checkChannelUntouched(5, HOSTFPU_PC53_NEAREST);
  checkChannelUntouched(5, HOSTFPU_PC53_CHOP);

  // 12 dolls lookahead=15: PC53-nearest -> 661 (0x295), default/PC24-nearest -> 662 (0x296)
  { Rig p53(5, HOSTFPU_PC53_NEAREST), def(5, HOSTFPU_DEFAULT);
    p53.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 15, 40, 50, 60, 70);
    def.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 15, 40, 50, 60, 70);
    CHECK(p53.s->compr.dblen == 661u && def.s->compr.dblen == 662u,
          "la=15 pc53=%u def=%u", p53.s->compr.dblen, def.s->compr.dblen); }

  // init constants only for PC24_DOWN
  { Rig r(5, HOSTFPU_PC24_DOWN);
    CHECK(bitsf(r.s->instance.SRfclinfreq) == hostfpu::kPc24DownLin, "lin");
    CHECK(bitsf(r.s->instance.SRfcobasefrq) == hostfpu::kPc24DownCobase, "cobase");
    CHECK(bitsf(r.s->instance.SRfcBoostSin) == hostfpu::kPc24DownBoostSin, "sin");
    CHECK(bitsf(r.s->instance.SRfcBoostCos) == hostfpu::kPc24DownBoostCos, "cos"); }
  { Rig r(3, HOSTFPU_DEFAULT), q(3, HOSTFPU_PC53_CHOP);
    CHECK(bitsf(r.s->instance.SRfclinfreq) == 0x3f800000u, "default lin");
    CHECK(bitsf(q.s->instance.SRfclinfreq) == 0x3f800000u, "chop (v3) leaves consts"); }
  { Rig q(5, HOSTFPU_PC53_CHOP);
    CHECK(bitsf(q.s->instance.SRfclinfreq) == hostfpu::kPc53ChopV5Lin, "v5 chop lin");
    CHECK(bitsf(q.s->instance.SRfcobasefrq) == hostfpu::kPc53ChopV5Cobase, "v5 chop cobase");
    CHECK(bitsf(q.s->instance.SRfcBoostSin) == hostfpu::kPc53ChopV5BoostSin, "v5 chop sin");
    CHECK(bitsf(q.s->instance.SRfcBoostCos) == hostfpu::kPc53ChopV5BoostCos, "v5 chop cos"); }
  // Table selection at host PC53_CHOP: the v5 candytron core (fr-024/fr-029) vs the
  // early-v5 old-osc core (brullwurfel), keyed on the old NOISE_LCG_MSVC +
  // OSC_FREQ_CONST rows; each has its own init constants (cobase differs by 2x)
  { Rig q(kBrull), v5(5, HOSTFPU_PC53_CHOP);
    CHECK(q.s->instance.hostTable() == &hostfpu::kPc53ChopLin, "brullwurfel era -> ChopLin");
    CHECK(v5.s->instance.hostTable() == &hostfpu::kPc53ChopV5, "candytron-core v5 -> ChopV5");
    CHECK(bitsf(q.s->instance.SRfclinfreq) == hostfpu::kPc53ChopLinLin, "lin chop lin");
    CHECK(bitsf(q.s->instance.SRfcobasefrq) == hostfpu::kPc53ChopLinCobase, "lin chop cobase");
    CHECK(bitsf(q.s->instance.SRfcBoostSin) == hostfpu::kPc53ChopLinBoostSin, "lin chop sin");
    CHECK(bitsf(q.s->instance.SRfcBoostCos) == hostfpu::kPc53ChopLinBoostCos, "lin chop cos");
    CHECK(hostfpu::kPc53ChopLinCobase != hostfpu::kPc53ChopV5Cobase, "ChopLin/V5 cobase must differ");
    // only one of the two old rows -> not the brullwurfel core
    CHECK(Rig(Era::v(5).with(DELTA_NOISE_LCG_MSVC, Era::Old).withHostFpu(HOSTFPU_PC53_CHOP))
              .s->instance.hostTable() == &hostfpu::kPc53ChopV5, "single old row must stay ChopV5");
  }
  // Domain: each table only for the core family it was traced on. The brullwurfel
  // core was traced at CW 0x1e3f only; the kkrieger/Werkkzeug1 cores never at 0x1e3f.
  {
    const Era brull = eras::brullwurfel;
    CHECK(Rig(brull.withHostFpu(HOSTFPU_PC24_DOWN)).s->instance.hostTable() == nullptr,
          "brullwurfel + PC24_DOWN must not get the candytron table");
    CHECK(Rig(brull.withHostFpu(HOSTFPU_PC53_NEAREST)).s->instance.hostTable() == nullptr,
          "brullwurfel + PC53_NEAREST must not get the 12dolls table");
    CHECK(Rig(eras::kkrieger2004.withHostFpu(HOSTFPU_PC53_CHOP)).s->instance.hostTable() == nullptr,
          "kkrieger2004 + PC53_CHOP is untraced");
    CHECK(Rig(eras::werkkzeug1.withHostFpu(HOSTFPU_PC53_CHOP)).s->instance.hostTable() == nullptr,
          "werkkzeug1 + PC53_CHOP is untraced");
    CHECK(Rig(eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN)).s->instance.hostTable() == &hostfpu::kPc24Down,
          "kkrieger2004 + PC24_DOWN is the traced kkrieger table");
    CHECK(Rig(eras::kkrieger2004.withHostFpu(HOSTFPU_PC53_NEAREST)).s->instance.hostTable() == &hostfpu::kPc53Nearest,
          "kkrieger2004 + PC53_NEAREST is the traced 12dolls table");
  }
  { Rig r(5, HOSTFPU_DEFAULT), q(5, HOSTFPU_PC53_NEAREST);
    CHECK(bitsf(r.s->instance.SRfclinfreq) == 0x3f800000u, "default lin");
    CHECK(bitsf(q.s->instance.SRfclinfreq) == 0x3f800000u, "nearest leaves consts"); }

  // fallback: wrong code variant / other sample rate => identical to default math
  { Rig a(3, HOSTFPU_PC24_DOWN), b(3, HOSTFPU_DEFAULT);   // v3 era vs lin-variant tables
    a.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    b.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    CHECK(memcmp(&a.s->reverb.gainc, &b.s->reverb.gainc, 16) == 0 &&
          a.s->delay.mfreq == b.s->delay.mfreq &&
          bitsf(a.s->compr.outvol) == bitsf(b.s->compr.outvol), "variant fallback"); }
  { Rig a(5, HOSTFPU_PC24_DOWN, 22050), b(5, HOSTFPU_DEFAULT, 22050);
    a.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    b.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    CHECK(memcmp(&a.s->reverb.gainc, &b.s->reverb.gainc, 16) == 0 &&
          bitsf(a.s->reverb.damp) == bitsf(b.s->reverb.damp) &&
          bitsf(a.s->instance.SRfclinfreq) == bitsf(b.s->instance.SRfclinfreq), "samplerate fallback"); }

  // v6 code variant is out of the PC24_DOWN domain: default math
  { Rig a(6, HOSTFPU_PC24_DOWN), b(6, HOSTFPU_DEFAULT);
    a.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    b.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    CHECK(memcmp(&a.s->reverb.gainc, &b.s->reverb.gainc, 16) == 0 &&
          bitsf(a.s->reverb.damp) == bitsf(b.s->reverb.damp) &&
          bitsf(a.s->compr.outvol) == bitsf(b.s->compr.outvol) &&
          bitsf(a.s->instance.SRfclinfreq) == bitsf(b.s->instance.SRfclinfreq), "v6 DOWN fallback"); }
  // PC24_NEAREST only at 44100: at 22050 the old-FULLPREC era keeps default math
  { Rig a(0, HOSTFPU_PC24_NEAREST, 22050), b(0, HOSTFPU_DEFAULT, 22050);
    a.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    b.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    CHECK(memcmp(&a.s->reverb.gainc, &b.s->reverb.gainc, 16) == 0 &&
          memcmp(&a.s->reverb.gaina, &b.s->reverb.gaina, 8) == 0, "nearest 22050 fallback"); }

  // PC24_NEAREST at an old-FULLPREC era: global reverb == the non-fullprec path
  { Rig a(0, HOSTFPU_PC24_NEAREST);
    a.set(50, 60, 70, 80, 90, 100, 110, 120, 0, 30, 40, 50, 60, 70);
    sF32 e = a.s->instance.SRfclinfreq * sqr(64.0f / 51.0f);
    CHECK(bitsf(a.s->reverb.gainc[0]) == bitsf(v2_powf(0.966384599f, e)), "nearest e path"); }

  if (fails) { printf("hostfpucheck: %d FAIL\n", fails); return 1; }
  printf("hostfpucheck: OK\n");
  return 0;
}
