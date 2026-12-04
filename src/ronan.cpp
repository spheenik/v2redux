// ronan -- portable port of the V2 speech synthesizer (fork of the original ronan.cpp).
//
// "ronan heisst in wirklichkeit lisa. ich war nur zu faul zum renamen." --kb
//
// Changes vs the original original:
//  - the three MSVC __asm helpers are replaced by v2math owned kernels
//    (fistp, the agner-fog pow via log2/exp2 cores, exp via exp2 core) and
//    libm cos by a cos built on the same Cody-Waite reduction as vm::sinCore
//    -- no approximating libm in the audio path
//  - all file-scope mutable state moved into syWRonan (per-instance,
//    multi-instance requirement): the samplerate block `g`, the post-EQ
//    coefficient set d_peq1, SetFrame's static scratch, Process's static
//    deltaframe. The decoded phoneme table stays file-scope: it is CONSTANT
//    data (idempotently re-decoded from rawphonemes on every init).
//  - guarded by V2_RONAN (default on, v2redux.h) instead of RONAN
//
// STATUS: WORKING (2026-06-06). The earlier "audibly off" voice was a single
// porting bug: reset() (called by a CC4 text-select mid-song) must, in the memset
// builds (candytron, kkrieger, 12dolls, ino, Werkkzeug3, VSTi 1.0), zero the
// whole sequencer/DSP state like the original memset(workspace,0) -- it was only
// resetting curp/spos, leaving wait4on stuck, so the phoneme sequencer lagged
// the candytron binary by one syllable for the entire song. Fixed (see reset()).
// The public V2 1.5 core (release2004, VSTi 1.5, applied mediocrity) has a LIGHT
// CC4 reset instead (era row DELTA_RONAN_MEMSET_RESET): reset(false).
// Verified vs the candytron speech oracle (the generic oracle's ch15 solo + synthSetLyrics):
// ch15 speech solo corr 0.99966 (rms 0.0016), whole-song josie corr 0.99916
// (rms 0.0090 = the music-bed eps floor). V2_RONAN defaults to 1 (speech songs
// route ch15 through the vocal tract; with it OFF that channel leaks raw noise);
// build a speech-silent variant with -DV2_RONAN=0.

#include "v2redux.h" // V2_RONAN

#if V2_RONAN

#include "v2core.h"  // portable type aliases (sF32, sU32, ...)
#include "v2math.h"

#include <math.h>    // fabsf only (exact); no approximating libm calls
#include <string.h>  // memset (reset())

namespace Ronan
{
using namespace v2redux;

	int mystrnicmp1(const char *a, const char *b)
	{
		sInt l=0;
		while (*a && *b)
			if ((*a++ | 0x20)!=(*b++ | 0x20))
				return 0;
			else
				l++;
		return *a?0:l;
	}

	static const sF32 PI = 3.1415926535897932384626433832795f;

	#include "phonemtab.h"

	// decoded phoneme table: constant data, written with identical values on
	// every ronanCBInit (delta-decode of rawphonemes) -- safe to share across
	// instances, all mutable STATE lives in syWRonan.
	static Phoneme phonemes[NPHONEMES];

	static const char *nix="";

	static const struct syldef
	{
		char syl[4];
		sS8  ptab[4];
	} syls[] = {
		{"sil",{50,-1,-1,-1}},
		{"ng",{38,-1,-1,-1}},
		{"th",{57,-1,-1,-1}},
		{"sh",{55,-1,-1,-1}},
		{"dh",{12,51,13,-1}},
		{"zh",{67,51,67,-1}},
		{"ch",{ 9,10,-1,-1}},
		{"ih",{25,-1,-1,-1}},
		{"eh",{16,-1,-1,-1}},
		{"ae",{ 1,-1,-1,-1}},
		{"ah",{60,-1,-1,-1}},
		{"oh",{39,-1,-1,-1}},
		{"uh",{42,-1,-1,-1}},
		{"ax",{ 0,-1,-1,-1}},
		{"iy",{17,-1,-1,-1}},
		{"er",{19,-1,-1,-1}},
		{"aa",{ 4,-1,-1,-1}},
		{"ao",{ 5,-1,-1,-1}},
		{"uw",{61,-1,-1,-1}},
		{"ey",{ 2,25,-1,-1}},
		{"ay",{28,25,-1,-1}},
		{"oy",{41,25,-1,-1}},
		{"aw",{45,46,-1,-1}},
		{"ow",{40,46,-1,-1}},
		{"ia",{26,27,-1,-1}},
		{"ea",{ 3,27,-1,-1}},
		{"ua",{43,27,-1,-1}},
		{"ll",{35,-1,-1,-1}},
		{"wh",{63,-1,-1,-1}},
		{"ix",{ 0,-1,-1,-1}},
		{"el",{34,-1,-1,-1}},
		{"rx",{53,-1,-1,-1}},
		{"h",{24,-1,-1,-1}},
		{"p",{47,48,49,-1}},
		{"t",{56,58,59,-1}},
		{"k",{31,32,33,-1}},
		{"b",{ 6, 7, 8,-1}},
		{"d",{11,14,15,-1}},
		{"g",{21,22,23,-1}},
		{"m",{36,-1,-1,-1}},
		{"n",{37,-1,-1,-1}},
		{"f",{20,-1,-1,-1}},
		{"s",{54,-1,-1,-1}},
		{"v",{62,51,62,-1}},
		{"z",{66,51,68,-1}},
		{"l",{34,-1,-1,-1}},
		{"r",{52,-1,-1,-1}},
		{"w",{63,-1,-1,-1}},
		{"q",{51,-1,-1,-1}},
		{"y",{65,-1,-1,-1}},
		{"j",{29,30,51,30}},
		{" ",{18,-1,-1,-1}},
	};
	#define NSYLS (sizeof(syls)/sizeof(syldef))

	// ---- owned transcendental helpers (replace the original __asm) -------------

	// the original sFtol: x87 fistp (round to nearest even)
	static inline sInt sFtol(const sF32 f) { return vm::fistp(f); }

	// the original sFPow (agner-fog x87 pow: fyl2x feeding a 2^frac*2^int split).
	// Same structure on the v2math double cores; base <= 0 returns 0 like the
	// asm's ftst/jz zero path (ronan never passes negatives).
	static sF64 sFPow(sF64 a, sF64 b)
	{
		if (!(a > 0.0)) return 0.0;
		double t = b * vm::log2Core((float)a);
		double ti = trunc(t);
		return ldexp(vm::exp2Core(t - ti), (int)ti);
	}

	// ---- x87 rounding policies ------------------------------------------------
	// The demo's Ronan is x87 code. Per op it rounds to the control word's
	// precision: R() after every fadd/fsub/fmul/fdiv, St() on a store to a
	// float. Transcendentals (fcos, f2xm1, fprem, fscale) are not rounded,
	// except that the 1+f2xm1 faddp is. Render/ProcessMIDI run PC24 nearest
	// (N24); the init-time code (SetSR, ronanCBInit's d_peq1 and "off" frames)
	// inherits the demo host's CW: candytron/kkrieger = 0x143f = PC24 round-
	// DOWN (D24), 12dolls = 0x027f = PC53 nearest (N53).
	// Rounding (N24/D24/N53) and code SHAPE are independent. Shape is a property
	// of the Ronan BUILD (Era::ronanShape), not of the CW, and holds at every
	// call site of that build (init, tick, CC4):
	//   REG=true  (RONAN_SHAPE_DEFAULT: candytron, kkrieger) keeps register
	//     values across stores (lerp -> fmul pitch, 1-b2 / -rr in ResDef::set)
	//     and multiplies db2lin by the FLOAT 1/6 (0x3e2aaaab);
	//   REG=false (RONAN_SHAPE_12DOLLS) re-reads the stored floats there and
	//     multiplies by the DOUBLE 1/6 (disassembled: ResDef::set @0x401a1b,
	//     db2lin @0x401aa6, one SetFrame @0x401b3b for init/tick/CC4).
	// (SetSR's fmul -0.5 is not a shape trait: multiplying by -0.5 is exact at
	// any precision, so it reads the same whether or not the quotient was stored.)
	// Under PC24 the store/register distinction vanishes (R == St); only the
	// 1/6 constant differs there.
	// literals (0x3e2aaaab as double; 1/6 rounded to nearest): no run-time divide under RZ
	static inline double inv6(bool reg) { return reg ? 0.1666666716337204 : 0.16666666666666666; }

	struct N24 { static double R(double v) { return (double)(sF32)v; }
	             static sF32 St(double v) { return (sF32)v; }
	             static double Pi() { return (double)PI; } };
	struct D24 {
		static double R(double v) { return (double)St(v); }
		static sF32 St(double v)
		{
			sF32 f=(sF32)v;
			if ((double)f>v) f=nextafterf(f,-INFINITY);
			return f;
		}
		static double Pi() { return 3.141592502593994; /* pi chopped to float, 0x40490fda; literal */ }
	};
	struct N53 { static double R(double v) { return v; }
	             static sF32 St(double v) { return (sF32)v; }
	             static double Pi() { return 3.14159265358979323846; } };

	static const double kLog2e = 1.4426950408889634074;

	// the asm's 2^x tail (pow(2,x) / exp): fprem split, f2xm1, faddp (rounded
	// to the CW precision), fscale (exact)
	template<class P> static double exp2P(double t)
	{
		double ti=trunc(t);
		return ldexp(P::R(vm::exp2Core(t-ti)),(int)ti);
	}

	// filter type 1: 2-pole resonator (coefficient set needs the per-instance
	// samplerate constants -- passed in, the original read file-scope `g`).
	// Mirrors the asm @0x4141e9 op for op (see exp2P/cos notes): r=e^(fcm*bw)
	// from t=round(x*log2e); fcos stays unrounded into the fmul by r.
	struct ResDef
	{
		sF32 a,b,c;  // coefficients

		template<class P,bool REG>
		void set(sF32 f, sF32 bw, sF32 gain, sF32 fcminuspi_sr, sF32 fc2pi_sr)
		{
			double x=P::R((double)fcminuspi_sr*(double)bw);
			double r=exp2P<P>(P::R(x*kLog2e));
			double rr=P::R(r*r);
			c=P::St(-rr);
			double y=P::R((double)fc2pi_sr*(double)f);
			double bb=P::R(vm::cosCore(y)*r);
			double b2=bb*2.0;            // fadd st,st: exact in the register
			b=P::St(b2);                 // fst dword [eax+4]
			// candytron @0x41421b: 1 - b2 - (-rr) on the REGISTER values (not the
			// stored floats); 12dolls @0x401a73 re-reads the stored b / c.
			// Identical under PC24 (R == store rounding).
			double t1=P::R(1.0-(REG?b2:(double)b));
			double t2=P::R(t1-(REG?-rr:(double)c));
			a=P::St(P::R(t2*(double)gain));
		}
	};

	struct Resonator
	{
		ResDef *def;
		sF32 p1, p2; // delay buffers

		inline void setdef(ResDef &a_def) { def=&a_def; }

		sF32 tick(sF32 in)
		{
			// asm @0x414231: (c*p2 + b*p1) + a*in
			sF32 x=def->c*p2+def->b*p1+def->a*in;
			p2=p1;
			p1=x;
			return x;
		}
	};

	// asm @0x414258: ((b-a)*x)+a, every op rounded
	// flerpR = the value left in st0 on return (the caller keeps using the
	// register: db2lin's fsub 70, the frequency's fmul pitch); flerpP = fstp float
	template<class P> static double flerpR(sF32 a,sF32 b,sF32 x)
	{ return P::R(P::R(P::R((double)b-(double)a)*(double)x)+(double)a); }
	template<class P> static sF32 flerpP(sF32 a,sF32 b,sF32 x)
	{ return P::St(flerpR<P>(a,b,x)); }
	static const sF32 f4=3200;
	static const sF32 f5=4000;
	static const sF32 f6=6000;
	static const sF32 bn=100;
	static const sF32 b4=200;
	static const sF32 b5=500;
	static const sF32 b6=800;

	struct syVRonan
	{
		ResDef rdef[7]; // nas,f1,f2,f3,f4,f5,f6;
		sF32 a_voicing;
		sF32 a_aspiration;
		sF32 a_frication;
		sF32 a_bypass;
	};

	struct syWRonan : syVRonan
	{
		syVRonan newframe;

		Resonator res[7];  // 0:nas, 1..6: 1..6

		sF32 lastin2;

		// settings
		const char *texts[64];
		sF32  pitch;
		sInt  framerate;

		// noise
		sU32 nseed;
		sF32 nout;

		// phonem seq
		sInt framecount;  // frame rate divider
		sInt spos;        // pos within syl definition (0..3)
		sInt scounter;    // syl duration divider
		sInt cursyl;      // current syl
		sInt durfactor;   // duration modifier
		sF32 invdur;      // 1.0 / current duration
		const char *baseptr; // pointer to start of text
		const char *ptr;  // pointer to text
		sInt curp1, curp2;  // current/last phonemes

		// sync
		sInt wait4on;
		sInt wait4off;

		// post EQ
		sF32 hpb1, hpb2;
		Resonator peq1;

		// per-instance samplerate block (the original file-scope `g`)
		sU32 samplerate;
		sF32 fcminuspi_sr;
		sF32 fc2pi_sr;

		// per-instance post-EQ coefficient set (the original static d_peq1)
		ResDef d_peq1;

		// the demo host's x87 mode for the init-time code (HostFpu)
		sInt hostfpu;
		sInt started; // set at the first tick/ctl: init-time state is then frozen
		sInt shape;   // RonanShape: the Ronan BUILD's code shape (Era::ronanShape)
		sInt lightreset; // CC4 text-select does the light reset (!DELTA_RONAN_MEMSET_RESET)

		template<class P> void setSR(sInt sr)
		{
			samplerate=(sU32)sr;
			// asm @0x4144c4: fpatan -> pi; fmul 4; fadd st,st; fdivp sr; fst
			// float; fmul -0.5 -- every op under the host CW
			double two_pi=P::R(P::R(P::Pi())*2.0);
			double q=P::R(two_pi/(double)sr);
			fc2pi_sr=P::St(q);                       // fst dword [0x6a9f08]
			fcminuspi_sr=P::St(P::R(q*-0.5));        // fmul on the REGISTER, not the stored float
		}
		template<class P,bool REG> void framesOff()
		{
			SetFrameS<P,REG>(phonemes[18],phonemes[18],0,*this); // off
			SetFrameS<P,REG>(phonemes[18],phonemes[18],0,newframe); // off
		}
		// (re)run the init-time arithmetic under the host's CW, in the binary's
		// order: SetSR, the "off" frames reset() leaves, d_peq1. The off frames
		// are built by the init reset() while the pitch global is still 0 (it is
		// set to 1 only afterwards @0x414564), so they are rebuilt with pitch=0;
		// once Ronan is live (started) they are NOT touched: only the constants.
		template<class P,bool REG> void initP()
		{
			setSR<P>((sInt)samplerate);
			if (!started)
			{
				sF32 sv=pitch; pitch=0;
				framesOff<P,REG>();
				pitch=sv;
			}
			d_peq1.template set<P,REG>(12000,4000,2.0f,fcminuspi_sr,fc2pi_sr);
		}
		// Rounding from the host CW (init only); shape from the build, orthogonal.
		// HOSTFPU_PC53_CHOP (fr014/flybye) is NOT modelled for Ronan: no corpus
		// demo runs Ronan's init under PC53 chop, so it (like DEFAULT and
		// PC24_NEAREST, which ARE exact) takes the N24 path -- an approximation
		// for CHOP only.
		template<bool REG> void initHostS()
		{
			if (hostfpu==HOSTFPU_PC24_DOWN) initP<D24,REG>();
			else if (hostfpu==HOSTFPU_PC53_NEAREST) initP<N53,REG>();
			else initP<N24,REG>();
		}
		void initHost()
		{
			if (shape==RONAN_SHAPE_12DOLLS) initHostS<false>(); else initHostS<true>();
		}
		// render-time SetFrame (tick / CC4): N24 rounding, the build's shape
		void SetFrameN24(const Phoneme &p1s, const Phoneme &p2s, const sF32 x, syVRonan &dest)
		{
			if (shape==RONAN_SHAPE_12DOLLS) SetFrameS<N24,false>(p1s,p2s,x,dest);
			else SetFrameS<N24,true>(p1s,p2s,x,dest);
		}

		// asm @0x41426b: 2^(((lerp)-70)*(float)(1/6)) -- a multiply by the
		// float constant 0x3e2aaaab, not a divide by 6
		template<class P,bool REG> sF32 db2lin(sF32 db1, sF32 db2, sF32 x)
		{
			double e=P::R(P::R(flerpR<P>(db1,db2,x)-70.0)*inv6(REG));
			return P::St(exp2P<P>(e));
		}

		// P = the CW the caller runs under (N24 at render time, the host CW at init)
		template<class P,bool REG>
		void SetFrameS(const Phoneme &p1s, const Phoneme &p2s, const sF32 x, syVRonan &dest)
		{
			// (the original keeps p1/p2 + the pointer tables static; locals here --
			// same values, per-instance/thread safe)
			Phoneme p1,p2;

			const sF32 * const p1f[]={&p1.fnf,&p1.f1f,&p1.f2f,&p1.f3f,&f4    ,&f5     ,&f6};
			const sF32 * const p1b[]={&bn    ,&p1.f1b,&p1.f2b,&p1.f3b,&b4    ,&b5     ,&b6};
			const sF32 * const p1a[]={&p1.a_n,&p1.a_1,&p1.a_2,&p1.a_3,&p1.a_4,&p1.a_56,&p1.a_56};

			const sF32 * const p2f[]={&p2.fnf,&p2.f1f,&p2.f2f,&p2.f3f,&f4    ,&f5     ,&f6};
			const sF32 * const p2b[]={&bn    ,&p2.f1b,&p2.f2b,&p2.f3b,&b4    ,&b5     ,&b6};
			const sF32 * const p2a[]={&p2.a_n,&p2.a_1,&p2.a_2,&p2.a_3,&p2.a_4,&p2.a_56,&p2.a_56};

			p1=p1s;
			p2=p2s;

			for (sInt i=0; i<7; i++)
				dest.rdef[i].template set<P,REG>(P::St(P::R((REG?flerpR<P>(*p1f[i],*p2f[i],x):(double)flerpP<P>(*p1f[i],*p2f[i],x))*(double)pitch)),
				                 flerpP<P>(*p1b[i],*p2b[i],x),
				                 db2lin<P,REG>(*p1a[i],*p2a[i],x),fcminuspi_sr,fc2pi_sr);

			dest.a_voicing=db2lin<P,REG>(p1.a_voicing,p2.a_voicing,x);
			dest.a_aspiration=db2lin<P,REG>(p1.a_aspiration,p2.a_aspiration,x);
			dest.a_frication=db2lin<P,REG>(p1.a_frication,p2.a_frication,x);
			dest.a_bypass=db2lin<P,REG>(p1.a_bypass,p2.a_bypass,x);
		}

		#define NOISEGAIN 0.25f
		sF32 noise()
		{
			union { sU32 i; sF32 f; } val;

			// random...
			nseed=(nseed*196314165)+907633515;

			// convert to float between 2.0 and 4.0
			val.i=(nseed>>9)|0x40000000;

			// slight low pass filter...
			nout=(val.f-3.0f)+0.75f*nout;
			return nout*NOISEGAIN;
		}

		// full=true: the init reset and the memset builds' CC4 text-select (see
		// DELTA_RONAN_MEMSET_RESET). full=false: the public V2 1.5 light reset.
		void reset(bool full)
		{
			if (!full)
			{
				// Light reset (applied mediocrity @0x418229): the res[] defs are
				// never zeroed, so only the "off" frames are rebuilt (at the
				// CURRENT pitch) and curp/spos set. wait4on/wait4off, framecount,
				// scounter, cursyl, durfactor, invdur and the filter state are
				// left as they are: a wait4on set by a leading "!" before the CC4
				// survives it, so the first note-on only clears that stale flag.
				framesOff<N24,true>();
				curp1=curp2=18;
				spos=4;
				return;
			}

			// The memset reset (candytron/kkrieger/12dolls/ino/werkkzeug3/VSTi 1.0:
			// candytron `rep stosd` 0x5b dwords @0x1445d) zeroes ALL sequencer
			// + DSP state (wait4on/wait4off, framecount/scounter/spos, the filter
			// delay lines, baseptr/ptr, ...). A CC4
			// text-select calls reset() mid-song and must clear wait4on, else the
			// phoneme sequencer stays stalled and the speech lags by a syllable.
			// In the original, texts/pitch/framerate/the samplerate block/d_peq1
			// are file-scope, so its memset leaves them intact. Here they live
			// inside syWRonan (per-instance), so they are saved and restored
			// around the memset to reproduce that.
			const char *sv_texts[64];
			for (sInt i=0; i<64; i++) sv_texts[i]=texts[i];
			sF32 sv_pitch=pitch; sInt sv_framerate=framerate;
			sU32 sv_sr=samplerate; sF32 sv_fcm=fcminuspi_sr, sv_fc2=fc2pi_sr;
			ResDef sv_peq=d_peq1; sInt sv_hf=hostfpu, sv_st=started, sv_sh=shape, sv_lr=lightreset;

			memset((void*)this, 0, sizeof(*this));

			for (sInt i=0; i<64; i++) texts[i]=sv_texts[i];
			pitch=sv_pitch; framerate=sv_framerate;
			samplerate=sv_sr; fcminuspi_sr=sv_fcm; fc2pi_sr=sv_fc2; d_peq1=sv_peq; hostfpu=sv_hf; started=sv_st; shape=sv_sh; lightreset=sv_lr;

			for (sInt i=0; i<7; i++) res[i].setdef(rdef[i]);
			peq1.setdef(d_peq1);
			// a CC4 text-select resets under N24 with the current pitch; the init
			// reset's frames are rebuilt by initHost() (host CW, pitch 0)
			if (shape==RONAN_SHAPE_12DOLLS) framesOff<N24,false>(); else framesOff<N24,true>();
			curp1=curp2=18;
			spos=4;
		}
	};

} // namespace Ronan

using namespace Ronan;

extern "C" void __stdcall ronanCBSetSR(syWRonan *wsptr,sInt sr)
{
	wsptr->setSR<N24>(sr);
}

// the Ronan build's code shape (RonanShape, Era::ronanShape); re-runs the init
// arithmetic like ronanCBSetHostFpu. Same call-order contract.
extern "C" void __stdcall ronanCBSetShape(syWRonan *wsptr,sInt shape)
{
	wsptr->shape=shape;
	wsptr->initHost();
}

// CC4 text-select reset flavor: nonzero = the light reset (DELTA_RONAN_MEMSET_RESET
// new), 0 = the memset reset. Pure flag; the init reset is always the full one.
extern "C" void __stdcall ronanCBSetLightReset(syWRonan *wsptr,sInt light)
{
	wsptr->lightreset=light;
}

// the demo host's x87 mode (HostFpu) for the init-time arithmetic; re-runs it.
// Call after synthInit, before anything renders (mirrors synthSetHostFpu).
extern "C" void __stdcall ronanCBSetHostFpu(syWRonan *wsptr,sInt mode)
{
	wsptr->hostfpu=mode;
	wsptr->initHost();
}

extern "C" void __stdcall ronanCBInit(syWRonan *wsptr)
{
	// convert phoneme table to a usable format (constant result; see above)
	const sS8 *ptr=(const sS8*)rawphonemes;
	sS32 val=0;
	for (sInt f=0; f<(PTABSIZE/NPHONEMES); f++)
	{
		sF32 *dest=((sF32*)phonemes)+f;
		for (sInt p=0; p<NPHONEMES; p++)
		{
			*dest=multipliers[f]*(sF32)(val+=*ptr++);
			dest+=PTABSIZE/NPHONEMES;
		}
	}

	// NOTE re-init: in the binary pitch is a global OUTSIDE the workspace, so a
	// second init would see the stale pitch (1.0) when it builds the off frames;
	// the port always builds them with pitch 0 (first-init behaviour).
	wsptr->started=0;
	wsptr->reset(true); // init always zeroes the state first

	wsptr->framerate=3;
	wsptr->pitch=1.0f;

	if (!wsptr->texts[0])
		wsptr->baseptr=wsptr->ptr=nix;
	else
		wsptr->baseptr=wsptr->ptr=wsptr->texts[0];

	wsptr->lastin2=0;

	wsptr->initHost(); // setSR + off frames (pitch 0) + d_peq1 under the host CW
}

extern "C" void __stdcall ronanCBTick(syWRonan *wsptr)
{
	wsptr->started=1;
	if (wsptr->wait4off || wsptr->wait4on) return;

	if (!wsptr->ptr) return;

	if (wsptr->framecount<=0)
	{
		wsptr->framecount=wsptr->framerate;
		// let current phoneme expire
		if (wsptr->scounter<=0)
		{
			// set to next phoneme
			wsptr->spos++;
			if (wsptr->spos >=4 || syls[wsptr->cursyl].ptab[wsptr->spos]==-1)
			{
				// go to next syllable

				if ((wsptr->ptr==0) || (wsptr->ptr[0]==0)) // empty text: silence!
				{
					wsptr->durfactor=1;
					wsptr->framecount=1;
					wsptr->cursyl=NSYLS-1;
					wsptr->spos=0;
					wsptr->ptr=wsptr->baseptr;
				}
				else if (*wsptr->ptr=='!') // wait for noteon
				{
					wsptr->framecount=0;
					wsptr->scounter=0;
					wsptr->wait4on=1;
					wsptr->ptr++;
					return;
				}
				else if (*wsptr->ptr=='_') // noteoff
				{
					wsptr->framecount=0;
					wsptr->scounter=0;
					wsptr->wait4off=1;
					wsptr->ptr++;
					return;
				}

				if (*wsptr->ptr && *wsptr->ptr!='!' && *wsptr->ptr!='_')
				{
					wsptr->durfactor=0;
					while (*wsptr->ptr>='0' && *wsptr->ptr<='9') wsptr->durfactor=10*wsptr->durfactor+(*wsptr->ptr++ - '0');
					if (!wsptr->durfactor) wsptr->durfactor=1;

					sInt fs,len=1,len2;
					for (fs=0; fs<(sInt)NSYLS-1; fs++)
					{
						const syldef &s=syls[fs];
						if ((len2=mystrnicmp1(s.syl,wsptr->ptr)))
						{
							len=len2;
							break;
						}
					}
					wsptr->cursyl=fs;
					wsptr->spos=0;
					wsptr->ptr+=len;
				}
			}

			wsptr->curp1=wsptr->curp2;
			wsptr->curp2=syls[wsptr->cursyl].ptab[wsptr->spos];
			wsptr->scounter=sFtol(phonemes[wsptr->curp2].duration*wsptr->durfactor);
			if (!wsptr->scounter) wsptr->scounter=1;
			wsptr->invdur=1.0f/((sF32)wsptr->scounter*wsptr->framerate);
		}
		wsptr->scounter--;
	}

	wsptr->framecount--;
	sF32 x=(sF32)(wsptr->scounter*wsptr->framerate+wsptr->framecount)*wsptr->invdur;
	const Phoneme &p1=phonemes[wsptr->curp1];
	const Phoneme &p2=phonemes[wsptr->curp2];
	x=(sF32)sFPow(x,(sF32)p1.rank/(sF32)p2.rank);
	wsptr->SetFrameN24(p2,(fabsf(p2.rank-p1.rank)>8.0f)?p2:p1,x,wsptr->newframe);
}

extern "C" void __stdcall ronanCBNoteOn(syWRonan *wsptr)
{
	wsptr->wait4on=0;
}

extern "C" void __stdcall ronanCBNoteOff(syWRonan *wsptr)
{
	wsptr->wait4off=0;
}

extern "C" void __stdcall ronanCBSetCtl(syWRonan *wsptr,sU32 ctl, sU32 val)
{
	wsptr->started=1;
	// controller 4, 0-63			: set text #
	// controller 4, 64-127		: set frame rate
	// controller 5					: set pitch
	switch (ctl)
	{
	case 4:
		if (val<63)
		{
			wsptr->reset(!wsptr->lightreset);

			if (wsptr->texts[val])
				wsptr->ptr=wsptr->baseptr=wsptr->texts[val];
			else
				wsptr->ptr=wsptr->baseptr=nix;
		}
		else
			wsptr->framerate=val-63;
		break;
	case 5:
		wsptr->pitch=(sF32)sFPow(2.0f,(val-64.0f)/128.0f);
		break;

	}
}

extern "C" void __stdcall ronanCBProcess(syWRonan *wsptr,sF32 *buf, sU32 len)
{
	syVRonan deltaframe; // per-call scratch (the original keeps it static)

	// prepare interpolation
	{
		sF32 *src1=(sF32*)wsptr;
		sF32 *src2=(sF32*)&wsptr->newframe;
		sF32 *dest=(sF32*)&deltaframe;
		sF32 mul  =1.0f/(sF32)len;
		for (sU32 i=0; i<(sizeof(syVRonan)/sizeof(sF32)); i++)
			dest[i]=(src2[i]-src1[i])*mul;
	}

	for (sU32 i=0; i<len; i++)
	{
		// interpolate all values
		{
			sF32 *src=(sF32*)&deltaframe;
			sF32 *dest=(sF32*)wsptr;
			for (sU32 j=0; j<(sizeof(syVRonan)/sizeof(sF32)); j++)
				dest[j]+=src[j];
		}

		sF32 in=buf[2*i];

		// add aspiration noise
		in=in*wsptr->a_voicing+wsptr->noise()*wsptr->a_aspiration;

		// process complete input signal with f1/nasal filters
		sF32 out=wsptr->res[0].tick(in)+wsptr->res[1].tick(in);

		// differentiate input signal, add frication noise
		sF32 lin=in;
		in=(wsptr->noise()*wsptr->a_frication)+in-wsptr->lastin2;
		wsptr->lastin2=lin;

		// process diff/fric input signal with f2..f6 and bypass (phase inverted)
		for (sInt r=2; r<7; r++)
			out=wsptr->res[r].tick(in)-out;

		out=in*wsptr->a_bypass-out;

		// high pass filter
		wsptr->hpb1+=0.012f*(out=out-wsptr->hpb1);
		wsptr->hpb2+=0.012f*(out=out-wsptr->hpb2);

		// EQ
		out=wsptr->peq1.tick(out)-out;

		buf[2*i]=buf[2*i+1]=out;
	}
}

// the engine's speech blob is 64KB ("that should be enough" --synth.asm);
// the real state must fit it
static_assert(sizeof(syWRonan) <= 64*1024, "syWRonan exceeds the engine blob");

extern "C" void* __stdcall synthGetSpeechMem(void *a_pthis);

extern "C" void __stdcall synthSetLyrics(void *a_pthis,const char **a_ptr)
{
	syWRonan *wsptr=(syWRonan*)synthGetSpeechMem(a_pthis);
	for (sInt i=0; i<64; i++) wsptr->texts[i]=a_ptr[i];
	wsptr->baseptr=wsptr->ptr=wsptr->texts[0];
}

#endif // V2_RONAN
