// Generic runtime-configured 32-bit x86 V2 oracle harness.
//
// Drives ANY unpacked period V2 demo binary directly on host hardware x87
// (no per-binary recompilation needed): supports all three V2 synth ABIs
// (sr_ret = 8, 16, 20), arbitrary PE image bases (0x400000, 0x7c0000,
// 0x800000, ...), per-intro host x87 control word (--host-cw / V2_HOST_CW),
// runtime rdtsc pinning (0f 31 -> 31 c0), optional IAT alloc stubs, and
// Ronan lyrics wiring (stdcall or regparm-eax).
//
// Build:
//   gcc -m32 -no-pie -O0 oracle/generic_oracle.c -Ioracle -o fidelity/oracles/generic_oracle
//
// Usage:
//   generic_oracle --image <flat.bin> --v2m <song.v2m> --out <out.f32>
//     --init 0x... --glob 0x... --midi 0x... --rend 0x...
//     [--base 0x400000] [--map-size 0x...] [--sr-ret 8|16|20]
//     [--host-cw 0x027f] [--inst-size 0x300000]
//     [--lyrics 0x...] [--lyrics-abi stdcall|eax]
//     [--rdtsc 0x...,0x...] [--patch 0xVA:newhex[=expectedoldhex] ...]
//     [--iat-alloc 0x...] [--iat-alloc2 0x...] [--iat-free 0x...]
//     [--secs 40] [--chunk 2048]

#include <errno.h>
#include "oracle.h"

typedef uint8_t  u8;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint64_t u64;

typedef enum {
    ABI_RET8 = 0,  // single-instance early v0..v4: synthInit(pm), synthRender(buf, smp)
    ABI_RET16,     // single-instance v5/v6-hybrid: synthInit(pm, sr), synthRender(buf, smp, 0, 0)
    ABI_RET20,     // multi-instance v6 release2004: pthis first arg on all calls
} SynthAbi;

typedef struct {
    void (*init)(void *pm);
    void (*globals)(void *g);
    void (*midi)(void *m);
    void (*render)(void *buf, int smp);
    void (*lyrics)(const char **ptrs);
    int  needs_pthis;
} SynthOps;

// Runtime synth configuration
static uint32_t g_img_base  = 0x400000u;
static size_t   g_img_size  = 0;
static u32 g_va_init        = 0;
static u32 g_va_glob        = 0;
static u32 g_va_midi        = 0;
static u32 g_va_rend        = 0;
static u32 g_va_lyrics      = 0;
static int g_lyrics_eax     = 0;
static u32 g_inst_size      = 0x300000u;
static void *g_pthis        = NULL;

static void * __attribute__((stdcall)) stub_alloc(int flags, int size)
{
    (void)flags;
    return calloc(1, size ? (size_t)size : 1u);
}
static void * __attribute__((stdcall)) stub_ident(void *p) { return p; }
static void   __attribute__((stdcall)) stub_free(void *p)  { free(p); }

static void init_ret8(void *pm)
{
    ((void (__attribute__((stdcall)) *)(void *))(uintptr_t)g_va_init)(pm);
}
static void init_ret16(void *pm)
{
    ((void (__attribute__((stdcall)) *)(void *, int))(uintptr_t)g_va_init)(pm, 44100);
}
static void init_ret20(void *pm)
{
    ((void (__attribute__((stdcall)) *)(void *, void *, int))(uintptr_t)g_va_init)(g_pthis, pm, 44100);
}
static void glob_single(void *g)
{
    ((void (__attribute__((stdcall)) *)(void *))(uintptr_t)g_va_glob)(g);
}
static void glob_multi(void *g)
{
    ((void (__attribute__((stdcall)) *)(void *, void *))(uintptr_t)g_va_glob)(g_pthis, g);
}
static void midi_single(void *m)
{
    ((void (__attribute__((stdcall)) *)(void *))(uintptr_t)g_va_midi)(m);
}
static void midi_multi(void *m)
{
    ((void (__attribute__((stdcall)) *)(void *, void *))(uintptr_t)g_va_midi)(g_pthis, m);
}
static void rend_ret8(void *buf, int smp)
{
    ((void (__attribute__((stdcall)) *)(void *, int))(uintptr_t)g_va_rend)(buf, smp);
}
static void rend_ret16(void *buf, int smp)
{
    ((void (__attribute__((stdcall)) *)(void *, int, int, int))(uintptr_t)g_va_rend)(buf, smp, 0, 0);
}
static void rend_ret20(void *buf, int smp)
{
    ((void (__attribute__((stdcall)) *)(void *, void *, int, int, int))(uintptr_t)g_va_rend)(g_pthis, buf, smp, 0, 0);
}
static void lyrics_single(const char **ptrs)
{
    if (!g_va_lyrics) return;
    if (g_lyrics_eax) {
        // MSVC LTCG custom convention (e.g. fr-030 Candytron): ptrs in EAX, plain `ret`
        __asm__ __volatile__(
            "mov %0, %%eax\n\t"
            "mov %1, %%ecx\n\t"
            "call *%%ecx\n\t"
            :
            : "g"(ptrs), "g"(g_va_lyrics)
            : "eax", "ecx", "edx", "esi", "edi", "cc", "memory");
    } else {
        ((void (__attribute__((stdcall)) *)(const char **))(uintptr_t)g_va_lyrics)(ptrs);
    }
}
static void lyrics_multi(const char **ptrs)
{
    if (!g_va_lyrics) return;
    ((void (__attribute__((stdcall)) *)(void *, const char **))(uintptr_t)g_va_lyrics)(g_pthis, ptrs);
}

static const SynthOps kAbiOps[3] = {
    [ABI_RET8]  = { init_ret8,  glob_single, midi_single, rend_ret8,  lyrics_single, 0 },
    [ABI_RET16] = { init_ret16, glob_single, midi_single, rend_ret16, lyrics_single, 0 },
    [ABI_RET20] = { init_ret20, glob_multi,  midi_multi,  rend_ret20, lyrics_multi,  1 },
};
static const SynthOps *g_ops = &kAbiOps[ABI_RET16];

static void call_synth_init(void *pm)             { g_ops->init(pm); }
static void call_synth_globals(void *g)           { g_ops->globals(g); }
static void call_synth_midi(void *m)              { g_ops->midi(m); }
static void call_synth_render(void *buf, int smp) { g_ops->render(buf, smp); }
static void call_synth_lyrics(const char **ptrs)  { g_ops->lyrics(ptrs); }

// ---- V2M sequencer (matches v2redux src/v2seq.cpp) -------------------------
typedef struct { u32 ccnum; u8 *ccptr; } bcctl;
typedef struct {
    u32 notenum; u8 *noteptr;
    u32 pcnum;   u8 *pcptr;
    u32 pbnum;   u8 *pbptr;
    bcctl ctl[7];
} basech;

static struct {
    u8 *patchmap; u8 *globals;
    u32 timediv, timediv2, maxtime;
    u8 *gptr; u32 gdnum;
    basech chan[16];
    const char *speechdata;
    const char *speechptrs[256];
} base;

static struct {
    int running, silent;
    u32 time, nexttime;
    u8 *gptr; u32 gnt, gnr, usecs, num, den, tpq, bar, beat, tick;
    struct {
        u8 *noteptr; u32 notenr, notent; u8 lastnte, lastvel;
        u8 *pcptr;   u32 pcnr, pcnt;     u8 lastpc;
        u8 *pbptr;   u32 pbnr, pbnt;     u8 lastpb0, lastpb1;
        struct { u8 *ccptr; u32 ccnt, ccnr; u8 lastcc; } ctl[7];
    } chan[16];
    u32 cursmpl, smpldelta, smplrem;
} state;

static u8 midibuf[4096];
static u32 g_spsize = 0;

#define GETDELTA(p,w)      ((u32)((p)[0] + ((p)[w] << 8) + ((p)[2*(w)] << 16)))
#define UPDATENT(n,v,p,w)  do { if ((n) < (w)) { (v) = state.time + GETDELTA((p),(w)); if ((v) < state.nexttime) state.nexttime = (v); } } while (0)
#define UPDATENT2(n,v,p,w) do { if ((n) < (w) && GETDELTA((p),(w))) { (v) = state.time + GETDELTA((p),(w)); } } while (0)
#define UPDATENT3(n,v,p,w) do { if ((n) < (w) && (v) < state.nexttime) state.nexttime = (v); } while (0)
#define PUTSTAT(s)         do { u8 bla = (s); if (laststat != bla) { laststat = bla; *mptr++ = bla; } } while (0)

static void ssInitBase(u8 *d, size_t len)
{
    u8 *end = d + len;
    memset(&base, 0, sizeof base);
    base.timediv  = *(u32 *)d;
    base.timediv2 = 10000u * base.timediv;
    base.maxtime  = *(u32 *)(d + 4);
    base.gdnum    = *(u32 *)(d + 8);
    d += 12;
    base.gptr = d;
    d += 10u * base.gdnum;
    for (int ch = 0; ch < 16; ch++) {
        basech *c = &base.chan[ch];
        c->notenum = *(u32 *)d; d += 4;
        if (c->notenum) {
            c->noteptr = d; d += 5u * c->notenum;
            c->pcnum = *(u32 *)d; d += 4;
            c->pcptr = d; d += 4u * c->pcnum;
            c->pbnum = *(u32 *)d; d += 4;
            c->pbptr = d; d += 5u * c->pbnum;
            for (int cn = 0; cn < 7; cn++) {
                c->ctl[cn].ccnum = *(u32 *)d; d += 4;
                c->ctl[cn].ccptr = d; d += 4u * c->ctl[cn].ccnum;
            }
        }
    }
    u32 gsize = *(u32 *)d; d += 4;
    base.globals = d; d += gsize;
    u32 psize = *(u32 *)d; d += 4;
    base.patchmap = d; d += psize;

    for (int i = 0; i < 256; i++) base.speechptrs[i] = " ";
    g_spsize = 0;
    if (d + 4 <= end) {
        u32 spsize = *(u32 *)d; d += 4;
        if (spsize > 0 && spsize <= 8192 && d + spsize <= end) {
            g_spsize = spsize;
            base.speechdata = (const char *)d;
            u32 *p32 = (u32 *)base.speechdata;
            u32 n = *p32++;
            if (n > 256) n = 256;
            for (u32 i = 0; i < n; i++)
                base.speechptrs[i] = base.speechdata + p32[i];
        }
    }
}

static void ssReset(void)
{
    memset(&state, 0, sizeof state);
    state.time = 0;
    state.nexttime = (u32)-1;
    state.gptr = base.gptr;
    state.gnr = 0;
    UPDATENT(state.gnr, state.gnt, state.gptr, base.gdnum);
    for (int ch = 0; ch < 16; ch++) {
        basech *bc = &base.chan[ch];
        if (!bc->notenum) continue;
        state.chan[ch].noteptr = bc->noteptr;
        UPDATENT(state.chan[ch].notenr, state.chan[ch].notent, state.chan[ch].noteptr, bc->notenum);
        state.chan[ch].pcptr = bc->pcptr;
        UPDATENT(state.chan[ch].pcnr, state.chan[ch].pcnt, state.chan[ch].pcptr, bc->pcnum);
        state.chan[ch].pbptr = bc->pbptr;
        UPDATENT(state.chan[ch].pbnr, state.chan[ch].pbnt, state.chan[ch].pbptr, bc->pbnum);
        for (int cn = 0; cn < 7; cn++) {
            state.chan[ch].ctl[cn].ccptr = bc->ctl[cn].ccptr;
            UPDATENT(state.chan[ch].ctl[cn].ccnr, state.chan[ch].ctl[cn].ccnt,
                     state.chan[ch].ctl[cn].ccptr, bc->ctl[cn].ccnum);
        }
    }
    state.usecs = 500000u * 441u;
    state.num = 4; state.den = 4; state.tpq = 8;
    state.bar = 0; state.beat = 0; state.tick = 0;
    state.smplrem = 0;

    call_synth_init(base.patchmap);
    call_synth_globals(base.globals);
    call_synth_lyrics(base.speechptrs);
}

static void ssTick(void)
{
    if (!state.running) return;
    state.tick += state.nexttime - state.time;
    while (state.tick >= base.timediv) { state.tick -= base.timediv; state.beat++; }
    u32 qpb = (state.num * 4u / state.den);
    while (state.beat >= qpb) { state.beat -= qpb; state.bar++; }
    state.time = state.nexttime;
    state.nexttime = (u32)-1;
    u8 *mptr = midibuf;
    u32 laststat = (u32)-1;

    if (state.gnr < base.gdnum && state.time == state.gnt) {
        state.usecs = (*(u32 *)(state.gptr + 3u * base.gdnum + 4u * state.gnr)) * 441u;
        state.num = state.gptr[7u * base.gdnum + state.gnr];
        state.den = state.gptr[8u * base.gdnum + state.gnr];
        state.tpq = state.gptr[9u * base.gdnum + state.gnr];
        state.gnr++;
        UPDATENT2(state.gnr, state.gnt, state.gptr + state.gnr, base.gdnum);
    }
    UPDATENT3(state.gnr, state.gnt, state.gptr + state.gnr, base.gdnum);

    for (int ch = 0; ch < 16; ch++) {
        basech *bc = &base.chan[ch];
        if (!bc->notenum) continue;
        if (state.chan[ch].pcnr < bc->pcnum && state.time == state.chan[ch].pcnt) {
            PUTSTAT((u8)(0xc0 | ch));
            *mptr++ = (state.chan[ch].lastpc += state.chan[ch].pcptr[3u * bc->pcnum]);
            state.chan[ch].pcnr++;
            state.chan[ch].pcptr++;
            UPDATENT2(state.chan[ch].pcnr, state.chan[ch].pcnt, state.chan[ch].pcptr, bc->pcnum);
        }
        UPDATENT3(state.chan[ch].pcnr, state.chan[ch].pcnt, state.chan[ch].pcptr, bc->pcnum);

        for (int cn = 0; cn < 7; cn++) {
            bcctl *bcc = &bc->ctl[cn];
            if (state.chan[ch].ctl[cn].ccnr < bcc->ccnum && state.time == state.chan[ch].ctl[cn].ccnt) {
                PUTSTAT((u8)(0xb0 | ch));
                *mptr++ = (u8)(cn + 1);
                *mptr++ = (state.chan[ch].ctl[cn].lastcc += state.chan[ch].ctl[cn].ccptr[3u * bcc->ccnum]);
                state.chan[ch].ctl[cn].ccnr++;
                state.chan[ch].ctl[cn].ccptr++;
                UPDATENT2(state.chan[ch].ctl[cn].ccnr, state.chan[ch].ctl[cn].ccnt,
                          state.chan[ch].ctl[cn].ccptr, bcc->ccnum);
            }
            UPDATENT3(state.chan[ch].ctl[cn].ccnr, state.chan[ch].ctl[cn].ccnt,
                      state.chan[ch].ctl[cn].ccptr, bcc->ccnum);
        }

        if (state.chan[ch].pbnr < bc->pbnum && state.time == state.chan[ch].pbnt) {
            PUTSTAT((u8)(0xe0 | ch));
            *mptr++ = (state.chan[ch].lastpb0 += state.chan[ch].pbptr[3u * bc->pbnum]);
            *mptr++ = (state.chan[ch].lastpb1 += state.chan[ch].pbptr[4u * bc->pbnum]);
            state.chan[ch].pbnr++;
            state.chan[ch].pbptr++;
            UPDATENT2(state.chan[ch].pbnr, state.chan[ch].pbnt, state.chan[ch].pbptr, bc->pbnum);
        }
        UPDATENT3(state.chan[ch].pbnr, state.chan[ch].pbnt, state.chan[ch].pbptr, bc->pbnum);

        while (state.chan[ch].notenr < bc->notenum && state.time == state.chan[ch].notent) {
            PUTSTAT((u8)(0x90 | ch));
            *mptr++ = (state.chan[ch].lastnte += state.chan[ch].noteptr[3u * bc->notenum]);
            *mptr++ = (state.chan[ch].lastvel += state.chan[ch].noteptr[4u * bc->notenum]);
            state.chan[ch].notenr++;
            state.chan[ch].noteptr++;
            UPDATENT2(state.chan[ch].notenr, state.chan[ch].notent, state.chan[ch].noteptr, bc->notenum);
        }
        UPDATENT3(state.chan[ch].notenr, state.chan[ch].notent, state.chan[ch].noteptr, bc->notenum);
    }
    *mptr++ = 0xfd;
    call_synth_midi(midibuf);
    if (state.nexttime == (u32)-1) state.running = 0;
}

static void ssRender(float *outbuf, u32 len)
{
    if (state.running && !state.silent) {
        while (len) {
            u32 torender = (len > state.smpldelta) ? state.smpldelta : len;
            if (torender) call_synth_render(outbuf, (int)torender);
            outbuf += 2u * torender;
            len -= torender;
            state.smpldelta -= torender;
            state.cursmpl += torender;
            if (!state.smpldelta) {
                ssTick();
                if (state.running) {
                    u64 prod = (u64)(state.nexttime - state.time) * (u64)state.usecs;
                    u32 q = (u32)(prod / base.timediv2);
                    u32 r = (u32)(prod % base.timediv2);
                    u32 nr = state.smplrem + r;
                    u32 carry = (nr < state.smplrem) ? 1u : 0u;
                    state.smplrem = nr;
                    state.smpldelta = q + carry;
                } else {
                    state.smpldelta = (u32)-1;
                }
            }
        }
    } else {
        memset(outbuf, 0, len * 2u * sizeof(float));
        state.cursmpl += len;
    }
}

static u32 parse_u32(const char *s)
{
    char *end = NULL;
    errno = 0;
    unsigned long long v = (*s >= '0' && *s <= '9') ? strtoull(s, &end, 0) : 0;
    if (end == NULL || end == s || *end != '\0' || errno != 0 || v > 0xFFFFFFFFull) {
        fprintf(stderr, "[oracle] invalid number '%s'\n", s);
        exit(2);
    }
    return (u32)v;
}

typedef struct {
    u32 va;
    u8  bytes[64];
    u8  expect[64];
    unsigned len;
    int has_expect;
} BytePatch;

static int parse_hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static int parse_patch(const char *spec, BytePatch *out)
{
    const char *colon = strchr(spec, ':');
    if (!colon || colon == spec || !colon[1]) return 0;
    char va_buf[64];
    size_t vlen = (size_t)(colon - spec);
    if (vlen >= sizeof va_buf) return 0;
    memcpy(va_buf, spec, vlen);
    va_buf[vlen] = '\0';
    out->va = parse_u32(va_buf);
    const char *hex = colon + 1;
    const char *eq = strchr(hex, '=');
    size_t hlen = eq ? (size_t)(eq - hex) : strlen(hex);
    if ((hlen & 1u) != 0 || hlen == 0 || hlen / 2u > sizeof out->bytes) return 0;
    out->len = (unsigned)(hlen / 2u);
    out->has_expect = 0;
    for (unsigned i = 0; i < out->len; i++) {
        int hi = parse_hex_nibble(hex[2u * i]);
        int lo = parse_hex_nibble(hex[2u * i + 1u]);
        if (hi < 0 || lo < 0) return 0;
        out->bytes[i] = (u8)((hi << 4) | lo);
    }
    if (eq) {
        const char *eh = eq + 1;
        if (strlen(eh) != hlen) return 0;
        for (unsigned i = 0; i < out->len; i++) {
            int hi = parse_hex_nibble(eh[2u * i]);
            int lo = parse_hex_nibble(eh[2u * i + 1u]);
            if (hi < 0 || lo < 0) return 0;
            out->expect[i] = (u8)((hi << 4) | lo);
        }
        out->has_expect = 1;
    }
    return 1;
}

static void usage(const char *argv0)
{
    fprintf(stderr,
        "Usage: %s --image <flat.bin> --v2m <song.v2m> --out <out.f32>\n"
        "         --init 0x... --glob 0x... --midi 0x... --rend 0x...\n"
        "         [--base 0x400000] [--map-size 0x...] [--sr-ret 8|16|20]\n"
        "         [--host-cw 0x027f] [--inst-size 0x300000]\n"
        "         [--lyrics 0x...] [--lyrics-abi stdcall|eax]\n"
        "         [--rdtsc 0x...,0x...] [--patch 0xVA:newhex[=expectedoldhex] ...]\n"
        "         [--iat-alloc 0x...] [--iat-alloc2 0x...] [--iat-free 0x...]\n"
        "         [--secs 40] [--chunk 2048]\n"
        "\n"
        "Env: V2_HOST_CW=<hex> overrides --host-cw (e.g. 0x037f for Linux PC64).\n",
        argv0);
}

int main(int argc, char **argv)
{
    const char *img_path = NULL;
    const char *v2m_path = NULL;
    const char *out_path = NULL;
    double secs = 40.0;
    u32 chunk = 2048;
    u32 rdtsc_sites[128];
    unsigned rdtsc_count = 0;
    BytePatch patches[64];
    unsigned patch_count = 0;
    int sr_ret = 16;
    uint16_t host_cw = 0x027fu; // Win32 CRT default (PC53, round-to-nearest)
    u32 iat_alloc = 0, iat_alloc2 = 0, iat_free = 0;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage(argv[0]);
            return 0;
        }
        else if (!strcmp(argv[i], "--image") && i + 1 < argc) img_path = argv[++i];
        else if (!strcmp(argv[i], "--v2m") && i + 1 < argc) v2m_path = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) out_path = argv[++i];
        else if (!strcmp(argv[i], "--base") && i + 1 < argc) g_img_base = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--map-size") && i + 1 < argc) g_img_size = (size_t)parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--init") && i + 1 < argc) g_va_init = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--glob") && i + 1 < argc) g_va_glob = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--midi") && i + 1 < argc) g_va_midi = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--rend") && i + 1 < argc) g_va_rend = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--sr-ret") && i + 1 < argc) sr_ret = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--host-cw") && i + 1 < argc) {
            u32 cw = parse_u32(argv[++i]);
            if (cw > 0xFFFFu) { fprintf(stderr, "[oracle] --host-cw out of range '%s'\n", argv[i]); return 2; }
            host_cw = (uint16_t)cw;
        }
        else if (!strcmp(argv[i], "--inst-size") && i + 1 < argc) g_inst_size = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--lyrics") && i + 1 < argc) g_va_lyrics = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--lyrics-abi") && i + 1 < argc) {
            const char *a = argv[++i];
            if (!strcmp(a, "eax"))          g_lyrics_eax = 1;
            else if (!strcmp(a, "stdcall")) g_lyrics_eax = 0;
            else {
                fprintf(stderr, "[oracle] unsupported --lyrics-abi %s (expected stdcall or eax)\n", a);
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--iat-alloc") && i + 1 < argc)  iat_alloc  = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--iat-alloc2") && i + 1 < argc) iat_alloc2 = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--iat-free") && i + 1 < argc)   iat_free   = parse_u32(argv[++i]);
        else if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--chunk") && i + 1 < argc) chunk = (u32)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--rdtsc") && i + 1 < argc) {
            char *copy = strdup(argv[++i]);
            char *tok = strtok(copy, ",");
            while (tok && rdtsc_count < 128) {
                if (*tok) rdtsc_sites[rdtsc_count++] = parse_u32(tok);
                tok = strtok(NULL, ",");
            }
            free(copy);
        } else if (!strcmp(argv[i], "--patch") && i + 1 < argc) {
            const char *spec = argv[++i];
            if (patch_count >= 64 || !parse_patch(spec, &patches[patch_count])) {
                fprintf(stderr, "[oracle] invalid --patch '%s' (expected 0xVA:newhex[=expectedoldhex])\n", spec);
                return 2;
            }
            patch_count++;
        } else {
            fprintf(stderr, "[oracle] unknown arg: %s\n", argv[i]);
            usage(argv[0]);
            return 2;
        }
    }

    if (!img_path || !v2m_path || !out_path || !g_va_init || !g_va_glob || !g_va_midi || !g_va_rend) {
        fprintf(stderr, "[oracle] missing required args\n");
        usage(argv[0]);
        return 2;
    }

    if (sr_ret == 8)       g_ops = &kAbiOps[ABI_RET8];
    else if (sr_ret == 16) g_ops = &kAbiOps[ABI_RET16];
    else if (sr_ret == 20) g_ops = &kAbiOps[ABI_RET20];
    else {
        fprintf(stderr, "[oracle] unsupported --sr-ret %d (expected 8, 16, or 20)\n", sr_ret);
        return 2;
    }

    if (g_img_size == 0) {
        FILE *imf = fopen(img_path, "rb");
        if (!imf) { fprintf(stderr, "[oracle] cannot open %s\n", img_path); return 1; }
        fseek(imf, 0, SEEK_END);
        long imsz = ftell(imf);
        fclose(imf);
        if (imsz <= 0) { fprintf(stderr, "[oracle] empty image %s\n", img_path); return 1; }
        g_img_size = ((size_t)imsz + 0x10000u + 4095u) & ~4095u;
    }

    oracle_install_faults();
    oracle_map_image_at(img_path, g_img_base, g_img_size);
    oracle_pin_rdtsc(rdtsc_sites, rdtsc_count);

    for (unsigned i = 0; i < patch_count; i++) {
        uint64_t p_lo = (uint64_t)patches[i].va;
        uint64_t p_hi = p_lo + (uint64_t)patches[i].len;
        if (p_lo < (uint64_t)g_img_base || p_hi > (uint64_t)g_img_base + (uint64_t)g_img_size) {
            fprintf(stderr, "[oracle] --patch @0x%x (+%u) outside mapped image [0x%x..0x%zx)\n",
                    patches[i].va, patches[i].len, g_img_base, (size_t)g_img_base + g_img_size);
            return 1;
        }
        if (patches[i].has_expect &&
            memcmp((void *)(uintptr_t)patches[i].va, patches[i].expect, patches[i].len) != 0) {
            fprintf(stderr, "[oracle] --patch @0x%x: image bytes differ from expected original; aborting\n",
                    patches[i].va);
            return 2;
        }
        memcpy((void *)(uintptr_t)patches[i].va, patches[i].bytes, patches[i].len);
        fprintf(stderr, "[oracle] patched %u byte(s) @0x%x\n", patches[i].len, patches[i].va);
    }

    if (iat_alloc)  *(u32 *)(uintptr_t)iat_alloc  = (u32)(uintptr_t)&stub_alloc;
    if (iat_alloc2) *(u32 *)(uintptr_t)iat_alloc2 = (u32)(uintptr_t)&stub_ident;
    if (iat_free)   *(u32 *)(uintptr_t)iat_free   = (u32)(uintptr_t)&stub_free;

    if (g_ops->needs_pthis) {
        size_t alloc_sz = g_inst_size ? (size_t)g_inst_size + 0x10000u : 0x300000u;
        g_pthis = calloc(1, alloc_sz);
        if (!g_pthis) { fprintf(stderr, "[oracle] OOM pthis\n"); return 1; }
    }

    FILE *vf = fopen(v2m_path, "rb");
    if (!vf) { fprintf(stderr, "[oracle] cannot open v2m %s\n", v2m_path); return 1; }
    fseek(vf, 0, SEEK_END);
    long vn = ftell(vf);
    fseek(vf, 0, SEEK_SET);
    if (vn <= 0) { fclose(vf); fprintf(stderr, "[oracle] empty v2m %s\n", v2m_path); return 1; }
    u8 *vbuf = (u8 *)malloc((size_t)vn + 16u);
    if (!vbuf) { fclose(vf); return 1; }
    memset(vbuf, 0, (size_t)vn + 16u);
    if (fread(vbuf, 1, (size_t)vn, vf) != (size_t)vn) { fclose(vf); free(vbuf); return 1; }
    fclose(vf);

    ssInitBase(vbuf, (size_t)vn);
    fprintf(stderr, "[oracle] v2m %ld bytes, timediv=%u maxtime=%u spsize=%u lyrics=0x%08x\n",
            vn, base.timediv, base.maxtime, g_spsize, g_va_lyrics);

    oracle_load_host_cw(host_cw, "generic_oracle");
    ssReset();
    state.cursmpl = 0;
    state.smpldelta = 0;
    state.running = 1;
    state.silent = 0;

    u32 total = (u32)(secs * 44100.0);
    if (chunk == 0 || chunk > 8192) chunk = 2048;
    float *buf = (float *)malloc(8192u * 2u * sizeof(float));
    if (!buf) { free(vbuf); free(g_pthis); return 1; }
    FILE *out = fopen(out_path, "wb");
    if (!out) { fprintf(stderr, "[oracle] cannot write %s\n", out_path); free(buf); free(vbuf); free(g_pthis); return 1; }

    u32 done = 0;
    double peak = 0.0;
    while (done < total) {
        u32 n = (total - done < chunk) ? (total - done) : chunk;
        ssRender(buf, n);
        for (u32 i = 0; i < n * 2u; i++) {
            double a = buf[i] < 0 ? -buf[i] : buf[i];
            if (a > peak) peak = a;
        }
        fwrite(buf, 2u * sizeof(float), n, out);
        done += n;
        if (!state.running) {
            // Render synth tail after song end so frame count matches portrender.
            while (done < total) {
                u32 tn = (total - done < chunk) ? (total - done) : chunk;
                call_synth_render(buf, (int)tn);
                for (u32 i = 0; i < tn * 2u; i++) {
                    double a = buf[i] < 0 ? -buf[i] : buf[i];
                    if (a > peak) peak = a;
                }
                fwrite(buf, 2u * sizeof(float), tn, out);
                done += tn;
            }
            break;
        }
    }
    fclose(out);
    fprintf(stderr, "[oracle] rendered %.2fs (%u frames) peak=%.4f\n",
            (double)done / 44100.0, done, peak);
    free(buf);
    free(vbuf);
    free(g_pthis);
    return 0;
}
