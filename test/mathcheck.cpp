// mathcheck -- verifies the owned transcendentals (v2math.h) against the
// genuine x87 kernels at PC=24, the same precision regime the original synths
// run in (task 1.3 of portable-version-native-player).
//
// The x87 REFERENCE code below is test-only (x86 hosts); the portable library
// itself contains no asm. On non-x86 hosts this test is skipped -- the
// portable functions are fixed C++, so passing on one host proves the values
// for all hosts (that's the point of owning them).
//
// Pass criteria (design D4): float-bit equality except rounding-tie flips,
// which must be rare (tallied and reported; expected ~0 per millions).
// fsin comparison is informational only: the hardware fsin is itself
// CPU-vendor-dependent, so the portable sinf24 is a *reference*, not a clone.

#include "../src/v2math.h"
#include <fenv.h>
#ifdef _MSC_VER
#pragma fenv_access(on)
#endif

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <initializer_list>

#if defined(__i386__) || defined(__x86_64__)
#define HAVE_X87 1
#else
#define HAVE_X87 0
#endif

using namespace v2redux;

static uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

// deterministic LCG for test point generation
static uint64_t g_rng = 1;
static uint32_t rnd32() { g_rng = g_rng * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(g_rng >> 32); }
static float rndRange(float lo, float hi) { return lo + (hi - lo) * (rnd32() * (1.0f / 4294967296.0f)); }

#if HAVE_X87
static void setPc24()
{
  uint16_t cw;
  __asm__ __volatile__("fnstcw %0" : "=m"(cw));
  cw = (uint16_t)(cw & 0xF0FFu);   // PC=00 -> 24-bit significand, keep RC/masks
  __asm__ __volatile__("fldcw %0" : : "m"(cw));
}

static float x87_pow2(float y)
{
  float r;
  __asm__("fld1\n\t"
          "fld %%st(1)\n\t"
          "fprem\n\t"
          "f2xm1\n\t"
          "faddp %%st,%%st(1)\n\t"
          "fscale\n\t"
          "fstp %%st(1)\n\t"
          : "=t"(r) : "0"(y));
  return r;
}
static float x87_pow(float base, float e)
{
  float r;
  __asm__("fyl2x\n\t"
          "fld1\n\t fld %%st(1)\n\t fprem\n\t f2xm1\n\t"
          "faddp %%st,%%st(1)\n\t fscale\n\t fstp %%st(1)\n\t"
          : "=t"(r) : "0"(base), "u"(e) : "st(1)");
  return r;
}
static const float kFci12ref = 0.083333333333f;
static int32_t x87_oscfreq(float pno, float base)
{
  int32_t r;
  __asm__("fmuls %2\n\t"
          "fld1\n\t"
          "fld %%st(1)\n\t"
          "fprem\n\t"
          "f2xm1\n\t"
          "faddp %%st,%%st(1)\n\t"
          "fscale\n\t"
          "fstp %%st(1)\n\t"
          "fmuls %3\n\t"
          "fistpl %0\n\t"
          : "=m"(r) : "t"(pno), "m"(kFci12ref), "m"(base) : "st");
  return r;
}
static float x87_atan(float x)
{
  float r;
  __asm__("fld1\n\t fpatan\n\t" : "=t"(r) : "0"(x));
  return r;
}
static float x87_odgain2(float p1g, float gain1)
{
  float r;
  __asm__("fld1\n\t fpatan\n\t fdivrp %%st,%%st(1)\n\t"
          : "=t"(r) : "0"(gain1), "u"(p1g));
  return r;
}
static float x87_fsin(float x)
{
  float r;
  __asm__("fsin" : "=t"(r) : "0"(x));
  return r;
}
#endif // HAVE_X87

struct Tally {
  const char *name;
  long n = 0, mism = 0;
  int maxUlp = 0;
  float worstIn0 = 0, worstIn1 = 0;
  void note(float in0, float in1, float ref, float got)
  {
    n++;
    if (f2u(ref) == f2u(got)) return;
    mism++;
    int ulp = (int)llabs((long long)(int32_t)f2u(ref) - (long long)(int32_t)f2u(got));
    if (ulp > maxUlp) { maxUlp = ulp; worstIn0 = in0; worstIn1 = in1; }
  }
  void report() const
  {
    printf("%-12s n=%-9ld mismatch=%-7ld (%.2e)  maxUlp=%d",
           name, n, mism, n ? (double)mism / n : 0.0, maxUlp);
    if (mism) printf("  worst at (%.9g, %.9g)", worstIn0, worstIn1);
    printf("\n");
  }
};

// ---- mulf24 / addf24: single-rounding vs exact-rational reference ----------
#ifdef __SIZEOF_INT128__
typedef unsigned __int128 u128;
// round sign*M*2^E (M>0) to float, ties-to-even, incl. denormals/overflow
static float refRound(bool neg, u128 M, int E, bool trunc = false)
{
  if (M == 0) return neg ? -0.0f : 0.0f;
  int n = 0; for (u128 t = M; t; t >>= 1) n++;
  int shift = n - 24;
  if (E + shift < -149) shift = -149 - E;      // denormal grid
  double r;
  if (shift <= 0) r = ldexp((double)(uint64_t)M, E); // exact (M < 2^24)
  else {
    u128 q = M >> shift, rem = M & (((u128)1 << shift) - 1), half = (u128)1 << (shift - 1);
    if (!trunc && (rem > half || (rem == half && (q & 1)))) q++;
    r = ldexp((double)(uint64_t)q, E + shift);  // q <= 2^24: exact
  }
  if (trunc && r >= 340282366920938463463374607431768211456.0) r = 3.4028234663852886e38; // RZ never overflows to inf
  float f = (float)r;                           // r is a float value or 2^128 -> inf
  return neg ? -f : f;
}
static void decomp(double v, bool &neg, uint64_t &m, int &e)
{
  neg = v < 0; v = fabs(v);
  int ex; double fr = frexp(v, &ex);
  m = (uint64_t)ldexp(fr, 53); e = ex - 53;
}
static float refMul(float a, double c, bool trunc = false)
{
  bool na, nc; uint64_t ma, mc; int ea, ec;
  decomp((double)a, na, ma, ea); decomp(c, nc, mc, ec);
  return refRound(na != nc, (u128)ma * mc, ea + ec, trunc);
}
static bool refAdd(float a, double c, float &out, bool trunc = false)
{
  bool na, nc; uint64_t ma, mc; int ea, ec;
  decomp((double)a, na, ma, ea); decomp(c, nc, mc, ec);
  int e = ea < ec ? ea : ec;
  int sa = ea - e, sc = ec - e;
  if (sa > 70 || sc > 70) return false;        // keep within 128 bits
  u128 A = (u128)ma << sa, C = (u128)mc << sc;
  bool neg; u128 M;
  if (na == nc) { neg = na; M = A + C; }
  else if (A >= C) { neg = na; M = A - C; }
  else { neg = nc; M = C - A; }
  out = refRound(neg, M, e, trunc);
  return true;
}
static bool sameF(float a, float b) { return f2u(a) == f2u(b) || (a == b); }

static bool checkRounding()
{
  long n = 0, bad = 0, naiveBadMul = 0, naiveBadAdd = 0, skipped = 0;
  auto testMul = [&](float a, double c) {
    float ref = refMul(a, c), got = vm::mulf24(a, c), naive = (float)((double)a * c);
    n++; if (!sameF(ref, got)) { bad++; if (bad < 10) printf("mul mismatch a=%a c=%a ref=%a got=%a\n", a, c, ref, got); }
    if (!sameF(ref, naive)) naiveBadMul++;
  };
  auto testAdd = [&](float a, double c) {
    float ref, got = vm::addf24(a, c), naive = (float)((double)a + c);
    if (!refAdd(a, c, ref)) { skipped++; return; }
    n++; if (!sameF(ref, got)) { bad++; if (bad < 10) printf("add mismatch a=%a c=%a ref=%a got=%a\n", a, c, ref, got); }
    if (!sameF(ref, naive)) naiveBadAdd++;
  };
  auto rndFloat = [&]() {
    float f = rndRange(-4.0f, 4.0f);
    return (rnd32() & 7) == 0 ? f * 1e-3f : f;
  };
  auto rndDouble = [&]() {
    double d = ((double)rnd32() * 4294967296.0 + rnd32()) * (1.0 / 18446744073709551616.0);
    return (d * 4.0 - 2.0) * ((rnd32() & 3) == 0 ? 1e-4 : 1.0);
  };
  // random + the actual fastatan/fastsin constants
  const double K[] = { 1.0, 0.43157974, 0.76443945, 0.05831938, -0.431597974, 1.5707963267948966,
                       -0.00018542, 0.0083143, -0.16666 };
  for (long i = 0; i < 3000000; i++) {
    float a = rndFloat(); double c = rndDouble();
    testMul(a, c); testAdd(a, c);
    if (i % 16 == 0) for (double k : K) { testMul(a, k); testAdd(a, k); }
  }
  // constructed float-midpoint cases (25-bit odd mantissa): naive double rounding goes wrong
  for (long i = 0; i < 2000000; i++) {
    uint64_t mant = (2ull * ((1u << 23) | (rnd32() & 0x7FFFFF))) + 1;
    double m = ldexp((double)mant, (int)(rnd32() % 9) - 4 - 24);
    if (rnd32() & 1) m = -m;
    float a = rndFloat(); if (a == 0.0f) continue;
    testMul(a, m / (double)a);            // product lands on/near the midpoint
    float tiny = (float)ldexp(1.0 + rnd32() * (1.0 / 4294967296.0), -45 - (int)(rnd32() % 8));
    if (rnd32() & 1) tiny = -tiny;
    testAdd(tiny, m);                     // m + tiny: double rounds to the midpoint
  }
  // ---- targeted edge cases: overflow, float denormals, binade edges ----
  {
    const float FMAX = 3.4028234663852886e38f;
    // overflow: the reported repro (correct result is +inf, not FLT_MAX)
    testMul(0x1.f6478cp+127f, 0x1.1beecbba166d2p+1);
    // FLT_MAX/2^128 midpoint = FMAX + 2^103: exact, just below (e<0), just above (e>0)
    const double M103 = ldexp(1.0, 103);
    const double dl[] = { 0.0, -ldexp(1.0, 50), ldexp(1.0, 50), -ldexp(1.0, 51), ldexp(1.0, 51),
                          -ldexp(1.0, 70), ldexp(1.0, 70), -ldexp(1.0, 74), ldexp(1.0, 74) };
    for (double d : dl) for (float sg : { 1.0f, -1.0f }) { testAdd(sg * FMAX, sg * (M103 + d)); testAdd(sg * FMAX, sg * (M103 + 2 * d)); }
    // products at/over the top of the range, incl. odd-mantissa bit patterns that
    // look like a midpoint once past 2^128
    for (long i = 0; i < 400000; i++) {
      float a = (float)ldexp(1.0 + (rnd32() & 0x7FFFFF) * ldexp(1.0, -23), 127 - (int)(rnd32() & 1));
      double c = 1.0 + (double)(int)(rnd32() % 2000001 - 1000000) * 1e-6 + (rnd32() & 1) * 1.0;
      if (rnd32() & 1) { a = -a; }
      testMul(a, c);
      float b = (float)ldexp(1.0 + (rnd32() & 0x7FFFFF) * ldexp(1.0, -23), 104 + (int)(rnd32() & 1));
      testAdd(b, ldexp(1.0 + rnd32() * (1.0 / 4294967296.0), 102 + (int)(rnd32() & 3)));
    }
    // float-denormal results: grid 2^-149, midpoints (2j+1)*2^-150
    for (long i = 0; i < 400000; i++) {
      float a = rndFloat();
      if (a == 0.0f) continue;
      long j = (long)(rnd32() % 4000) + (rnd32() % 3 == 0 ? (1L << 20) : 0);
      double m = ldexp((double)(2 * j + 1), -150);          // exact midpoint
      if (rnd32() & 1) m = -m;
      testMul(a, m / (double)a);                            // lands on/near it
      testMul(a, nextafter(m / (double)a, 0.0));
      testMul(a, nextafter(m / (double)a, 1e300));
      float dn = (float)(ldexp((double)(int)(rnd32() % 2048), -149));
      testAdd(dn, ldexp((double)(int)(rnd32() % 2048) + 0.5, -149));
      testAdd(dn, m);
      testAdd(dn, nextafter(m, 1e300));
      testAdd(dn, nextafter(m, -1e300));
    }
    // binade edges: results just below/above powers of two, and midpoints there
    const double dk[] = { 0.0, ldexp(1.0, -40), -ldexp(1.0, -40), ldexp(1.0, -52), -ldexp(1.0, -52),
                          ldexp(1.0, -30), -ldexp(1.0, -30) };
    for (int p = -140; p <= 126; p++) {
      float P = (float)ldexp(1.0, p);
      float nb[] = { P, nextafterf(P, 0.0f), nextafterf(P, INFINITY), nextafterf(nextafterf(P, 0.0f), 0.0f) };
      for (float a : nb) {
        for (int q : { -26, -25, -24, -23 }) for (double d : dk) for (double sg : { 1.0, -1.0 }) {
          double c = sg * ldexp(1.0, p + q) * (1.0 + d);
          testAdd(a, c);
        }
        for (double d : dk) for (double u : { 1.0, 1.0 - ldexp(1.0, -24), 1.0 + ldexp(1.0, -24),
                                              1.0 - ldexp(1.0, -25), 1.0 + ldexp(1.0, -25),
                                              1.0 - ldexp(1.0, -23), 1.0 + ldexp(1.0, -23) })
          testMul(a, u * (1.0 + d));
      }
    }
  }
  printf("mulf24/addf24: %ld cases (%ld skipped), %ld mismatches vs exact; "
         "naive (float)(double) wrong on %ld mul + %ld add cases\n",
         n, skipped, bad, naiveBadMul, naiveBadAdd);
  if (bad) return false;
  if (naiveBadMul == 0 || naiveBadAdd == 0) { printf("FAIL: test never hit naive-wrong cases\n"); return false; }
  return true;
}

// RZ branch (Era::renderFpu chop): with vm::g_rz set and the rounding mode at
// round-toward-zero (what RenderFpuScope does), mulf24/addf24 must equal the
// exact result truncated toward zero to float.
static bool checkRoundingRZ()
{
  long n = 0, bad = 0, skipped = 0;
  const int oldRound = fegetround();
  fesetround(FE_TOWARDZERO);
  vm::g_rz = true;
  auto rndFloat = [&]() {
    float f = rndRange(-4.0f, 4.0f);
    return (rnd32() & 7) == 0 ? f * 1e-3f : f;
  };
  auto rndDouble = [&]() {
    double d = ((double)rnd32() * 4294967296.0 + rnd32()) * (1.0 / 18446744073709551616.0);
    return (d * 4.0 - 2.0) * ((rnd32() & 3) == 0 ? 1e-4 : 1.0);
  };
  auto testMul = [&](float a, double c) {
    float ref = refMul(a, c, true), got = vm::mulf24(a, c);
    n++; if (!sameF(ref, got)) { bad++; if (bad < 10) printf("RZ mul mismatch a=%a c=%a ref=%a got=%a\n", a, c, ref, got); }
  };
  auto testAdd = [&](float a, double c) {
    float ref, got = vm::addf24(a, c);
    if (!refAdd(a, c, ref, true)) { skipped++; return; }
    n++; if (!sameF(ref, got)) { bad++; if (bad < 10) printf("RZ add mismatch a=%a c=%a ref=%a got=%a\n", a, c, ref, got); }
  };
  for (long i = 0; i < 2000000; i++) {
    float a = rndFloat(); double c = rndDouble();
    testMul(a, c); testAdd(a, c);
  }
  // exactly-representable-in-float results, near-float results, float denormals, overflow
  for (long i = 0; i < 500000; i++) {
    float a = rndFloat();
    if (a == 0.0f) continue;
    float t = rndFloat();
    testMul(a, (double)t / (double)a);
    testMul(a, nextafter((double)t / (double)a, 1e300));
    testMul(a, nextafter((double)t / (double)a, -1e300));
    testAdd(a, (double)t - (double)a);
    testAdd(a, nextafter((double)t - (double)a, 1e300));
    testAdd(a, nextafter((double)t - (double)a, -1e300));
    float dn = (float)ldexp((double)(int)(rnd32() % 2048), -149);
    testAdd(dn, ldexp((double)(int)(rnd32() % 2048) + 0.5, -149));
    testMul(a, ldexp(rndDouble(), -120));
  }
  testMul(0x1.f6478cp+127f, 0x1.1beecbba166d2p+1);
  vm::g_rz = false;
  fesetround(oldRound);
  printf("mulf24/addf24 RZ: %ld cases (%ld skipped), %ld mismatches vs exact-truncated\n", n, skipped, bad);
  return bad == 0;
}
#else
static bool checkRoundingRZ() { return true; }
static bool checkRounding()
{
  printf("mulf24/addf24 exact-rounding check: SKIPPED (no __int128)\n");
  return true;
}
#endif

int main()
{
  if (!checkRounding()) { printf("FAIL\n"); return 1; }
  if (!checkRoundingRZ()) { printf("FAIL\n"); return 1; }
#if !HAVE_X87
  printf("mathcheck: non-x86 host, x87 reference unavailable -- skipped.\n"
         "(portable functions are fixed C++; verify on an x86 host.)\n");
  return 0;
#else
  setPc24();

  // ---- pow2f: grid + randoms over the synth's exponent range
  Tally tPow2{"pow2f"};
  for (long i = 0; i < 4000000; i++) {
    float y = rndRange(-32.0f, 32.0f);
    tPow2.note(y, 0, x87_pow2(y), vm::pow2f(y));
  }
  for (float y = -20.0f; y <= 20.0f; y += 0.0001f)  // dense deterministic grid
    tPow2.note(y, 0, x87_pow2(y), vm::pow2f(y));
  tPow2.report();

  // ---- oscfreqi: the fistp tie-sensitive path. v0 base const + a modern one.
  Tally tFreq{"oscfreqi"};
  const float bases[2] = { 3185015.0f, 12740060.0f };
  for (int b = 0; b < 2; b++) {
    for (long i = 0; i < 4000000; i++) {
      float pno = rndRange(-128.0f, 128.0f);
      int32_t ref = x87_oscfreq(pno, bases[b]);
      int32_t got = vm::oscfreqi(pno, bases[b]);
      tFreq.n++;
      if (ref != got) {
        tFreq.mism++;
        if (abs(ref - got) > tFreq.maxUlp) {
          tFreq.maxUlp = abs(ref - got);
          tFreq.worstIn0 = pno; tFreq.worstIn1 = bases[b];
        }
      }
    }
    // semitone/cent grid (corpus-realistic pitches)
    for (int cents = -64 * 128; cents <= 64 * 128; cents++) {
      float pno = (float)cents * (1.0f / 128.0f);
      int32_t ref = x87_oscfreq(pno, bases[b]);
      int32_t got = vm::oscfreqi(pno, bases[b]);
      tFreq.n++;
      if (ref != got) tFreq.mism++;
    }
  }
  tFreq.report();

  // ---- powf24 (env susmul / reverb gain decay domain)
  Tally tPow{"powf24"};
  for (long i = 0; i < 2000000; i++) {
    float base = rndRange(1e-4f, 4.0f);
    float e = rndRange(-32.0f, 32.0f);
    tPow.note(base, e, x87_pow(base, e), vm::powf24(base, e));
  }
  tPow.report();

  // ---- atanf24 (v0 waveshaper, per-sample domain)
  Tally tAtan{"atanf24"};
  for (long i = 0; i < 4000000; i++) {
    float x = rndRange(-64.0f, 64.0f);
    tAtan.note(x, 0, x87_atan(x), vm::atanf24(x));
  }
  for (float x = -4.0f; x <= 4.0f; x += 1e-5f)
    tAtan.note(x, 0, x87_atan(x), vm::atanf24(x));
  tAtan.report();

  // ---- odGain2 (overdrive setup, both eras)
  Tally tOd{"odGain2"};
  for (long i = 0; i < 2000000; i++) {
    float p1g = rndRange(0.0f, 1.0f);
    float g1 = rndRange(1e-3f, 64.0f);
    tOd.note(p1g, g1, x87_odgain2(p1g, g1), vm::odGain2(p1g, g1));
  }
  tOd.report();

  // ---- sinf24 vs hardware fsin: INFORMATIONAL (fsin is vendor-dependent)
  Tally tSin{"sinf24*"};
  for (long i = 0; i < 4000000; i++) {
    float x = rndRange(-8.0f, 8.0f);
    tSin.note(x, 0, x87_fsin(x), vm::sinf24(x));
  }
  tSin.report();
  printf("(* sinf24 row is informational: hardware fsin is itself "
         "CPU-vendor-dependent; ~1-ulp diffs expected)\n");

#if V2_XR_EXACT
  // ---- xr helpers (RENDERFPU_PC64_CHOP) vs the real x87 under CW 0x0f3f
  // (PC64 + chop). xrFistp / xrFmod are portable C++ models of fistp / fprem and
  // must be exact; xrPow2 / xrAtan run the real instructions here, so they are
  // checked against the always-compiled double fallbacks (xrPow2Dbl/xrAtanDbl:
  // what a non-x87 build runs), which must agree to ~2^-50 relative.
  {
    uint16_t saved; __asm__ __volatile__("fnstcw %0" : "=m"(saved));
    uint16_t cw = 0x0f3f; __asm__ __volatile__("fldcw %0" : : "m"(cw));
    long xbad = 0, xn = 0;
    auto x87fistp = [](long double v) { int32_t r; __asm__ __volatile__("fistpl %0" : "=m"(r) : "t"(v) : "st"); return r; };
    auto chkFistp = [&](long double v) {
      xn++;
      int32_t ref = x87fistp(v), got = vm::xrFistp(v);
      if (ref != got) { xbad++; if (xbad < 10) printf("xrFistp mismatch v=%La ref=%d got=%d\n", v, ref, got); }
    };
    const long double inf = __builtin_infl(), nan = __builtin_nanl("");
    const long double edge[] = { 0.0L, -0.0L, 0.5L, -0.5L, 0.9999999999L, -0.9999999999L, 1.0L, -1.0L,
      2147483647.0L, 2147483647.5L, 2147483647.9999L, 2147483648.0L, 2147483648.5L,
      -2147483647.0L, -2147483648.0L, -2147483648.5L, -2147483648.9999L, -2147483649.0L, -2147483649.5L,
      4294967296.0L, 1e30L, -1e30L, inf, -inf, nan };
    for (long double v : edge) chkFistp(v);
    for (long i = 0; i < 2000000; i++)
      chkFistp(((long double)rnd32() * 4294967296.0L + rnd32()) * (1.0L / 4294967296.0L) * (i & 1 ? -1.0L : 1.0L) * (i % 5 ? 1.0L : 3e9L / 4294967296.0L));
    printf("xrFistp: %ld cases, %ld mismatches vs x87 fistp(chop)\n", xn, xbad);

    long fbad = 0, fn = 0;
    const float twopi = 6.2831855f;
    for (long i = 0; i < 1000000; i++) {
      long double x = ((long double)rnd32() / 4294967296.0L - 0.5L) * (i % 3 ? 400.0L : 4e6L);
      long double ref = x, y = twopi;
      __asm__ __volatile__("1: fprem\n\t fnstsw %%ax\n\t testb $4,%%ah\n\t jnz 1b" : "+t"(ref) : "u"(y) : "ax", "cc");
      fn++;
      long double got = vm::xrFmod(x, y);
      if (memcmp(&ref, &got, 10) != 0) { fbad++; if (fbad < 10) printf("xrFmod mismatch x=%La ref=%La got=%La\n", x, ref, got); }
    }
    printf("xrFmod: %ld cases, %ld mismatches vs x87 fprem\n", fn, fbad);

    long pbad = 0, pn = 0; double pmax = 0;
    auto chkPow2 = [&](double x) {
      long double a = vm::xrPow2((long double)x);
      double b = vm::xrPow2Dbl(x);
      pn++;
      double rel = fabs(((double)a - b) / b);
      if (rel > pmax) pmax = rel;
      if (!(rel < 1e-14)) { pbad++; if (pbad < 10) printf("xrPow2 mismatch x=%a x87=%La dbl=%a\n", x, a, b); }
    };
    const double pe[] = { 0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 1e-10, -1e-10, 0.99999999, 31.5, -31.5, 126.0, -126.0, 127.5, -149.5, -300.25, 300.25, 1000.5, -1000.5 };
    for (double x : pe) chkPow2(x);
    for (long i = 0; i < 1000000; i++) chkPow2((rnd32() / 4294967296.0 - 0.5) * (i % 4 ? 80.0 : 2000.0));
    printf("xrPow2: %ld cases, %ld outside 1e-14 vs double fallback (max rel %.2e)\n", pn, pbad, pmax);

    long abad = 0, an = 0; double amax = 0;
    auto chkAtan = [&](double y) {
      long double a = vm::xrAtan((long double)y);
      double b = vm::xrAtanDbl(y);
      an++;
      double err = fabs((double)a - b);
      if (err > amax) amax = err;
      if (!(err <= 1e-15 * (fabs(b) > 1.0 ? fabs(b) : 1.0))) { abad++; if (abad < 10) printf("xrAtan mismatch y=%a x87=%La dbl=%a\n", y, a, b); }
    };
    const double ae[] = { 0.0, -0.0, 1.0, -1.0, 1e-300, 1e300, -1e300, 1e-8, 0.125, 8.0, 1e6, 3.0e15, __builtin_inf(), -__builtin_inf() };
    for (double y : ae) chkAtan(y);
    for (long i = 0; i < 1000000; i++) {
      double m = rnd32() / 4294967296.0 + 1e-9;
      chkAtan((i & 1 ? -m : m) * (i % 3 == 0 ? 1.0 : i % 3 == 1 ? 1e-4 : 1e4));
    }
    printf("xrAtan: %ld cases, %ld outside 1e-15 vs double fallback (max abs %.2e)\n", an, abad, amax);
    __asm__ __volatile__("fldcw %0" : : "m"(saved));
    if (xbad || fbad || pbad || abad) { printf("FAIL\n"); return 1; }
  }
#endif

  // pass/fail: the deterministic kernels must be tie-rare (< 1e-5 mismatch)
  bool ok = true;
  for (const Tally *t : { &tPow2, &tFreq, &tPow, &tAtan, &tOd })
    if (t->n && (double)t->mism / t->n > 1e-5) ok = false;
  printf(ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
#endif
}
