// gt.c - ground-truth dump of setup-time values from a demo image's OWN SetGlobals under a given x87 CW.
// Build per image with -D flags (see build.sh). Run: ./gt <image.bin> <song.v2m> <out.txt> cw1,cw2,...
#include <stdint.h>
typedef uint8_t u8; typedef uint32_t u32; typedef uint16_t u16;
#define ORACLE_IMG_SIZE IMG_SIZE
#define ORACLE_IMG_BASE IMG_BASE
#include "oracle.h"

#ifdef INIT8
static void (__attribute__((stdcall)) *p_init)(void*,int) = (void*)VA_INIT;
#else
static void (__attribute__((stdcall)) *p_init)(void*) = (void*)VA_INIT;
#endif
static void (__attribute__((stdcall)) *p_glob)(void*) = (void*)VA_GLOB;
#ifndef A_COMP
#define A_COMP 0
#endif
#ifndef A_COBASE
#define A_COBASE 0
#endif
#define MD0 REV_N
#define VL (MD0+7)
#define VH (VL+1)
#define CP0 (VH+1)
#define GN (A_COMP? CP0+9 : CP0)

static void* __attribute__((stdcall)) stub_alloc(int one,int size){(void)one;return calloc(1,size?size:1);}
static void* __attribute__((stdcall)) stub_ident(void*p){return p;}
static void  __attribute__((stdcall)) stub_free(void*p){free(p);}

#define NW (9+13+(A_COMP?17:0)+2)
static int dumpw(u32*w){ int n=0; const u32*r=(u32*)A_REV; for(int i=0;i<9;i++)w[n++]=r[i];
  r=(u32*)A_MD; for(int i=0;i<13;i++)w[n++]=r[i];
  if(A_COMP){ r=(u32*)A_COMP; for(int i=0;i<17;i++)w[n++]=r[i]; }
  w[n++]=*(u32*)A_LC; w[n++]=*(u32*)A_HC; return n; }

static unsigned cw_cur;
static void do_glob(const u8*g, u16 cw){
  u8 buf[64]; memset(buf,0,sizeof buf); memcpy(buf,g,GN);
  u16 chk=0, d=0x37f;
  __asm__ volatile("fnclex\n\t fldcw %0"::"m"(cw));
  p_glob(buf);
  __asm__ volatile("fnstcw %0":"=m"(chk));
  __asm__ volatile("fldcw %0"::"m"(d));
  if((chk|0x40)!=(cw|0x40)){ fprintf(stderr,"CW changed by SetGlobals: %04x -> %04x\n",cw,chk); }
}
static void do_init(void*pm,u16 cw){
  u16 chk=0,d=0x37f;
  __asm__ volatile("fnclex\n\t fldcw %0"::"m"(cw));
#ifdef INIT8
  p_init(pm,44100);
#else
  p_init(pm);
#endif
  __asm__ volatile("fnstcw %0":"=m"(chk));
  __asm__ volatile("fldcw %0"::"m"(d));
  if((chk|0x40)!=(cw|0x40)) fprintf(stderr,"CW changed by synthInit: %04x -> %04x\n",cw,chk);
}
static u32 rs=0x12345678u; static u32 rnd(void){ rs^=rs<<13; rs^=rs>>17; rs^=rs<<5; return rs; }

int main(int argc,char**argv){
  oracle_install_faults();
  oracle_map_image(argv[1], IMG_SIZE);
#ifdef PRE_WORD_VA
  *(u32*)(uintptr_t)PRE_WORD_VA = PRE_WORD_VAL;
#endif
#ifdef IAT_ALLOC
  *(u32*)(uintptr_t)IAT_ALLOC=(u32)(uintptr_t)&stub_alloc;
  *(u32*)(uintptr_t)IAT_ALLOC2=(u32)(uintptr_t)&stub_ident;
  *(u32*)(uintptr_t)IAT_FREE=(u32)(uintptr_t)&stub_free;
#endif
  // song: parse v2m (new header layout) for globals + patchmap
  FILE*vf=fopen(argv[2],"rb"); fseek(vf,0,SEEK_END); long vn=ftell(vf); fseek(vf,0,SEEK_SET);
  u8*vb=malloc(vn); fread(vb,1,vn,vf); fclose(vf);
  u8*d=vb; u32 gdnum=*(u32*)(d+8); d+=12; d+=10*gdnum;
  for(int ch=0;ch<16;ch++){ u32 nn=*(u32*)d; d+=4; if(nn){ d+=5*nn; u32 pc=*(u32*)d; d+=4; d+=4*pc; u32 pb=*(u32*)d; d+=4; d+=5*pb;
      for(int cn=0;cn<7;cn++){ u32 c=*(u32*)d; d+=4; d+=4*c; } } }
  u32 gsize=*(u32*)d; d+=4; u8*globals=d; d+=gsize; u32 psize=*(u32*)d; d+=4; u8*patchmap=d;
  fprintf(stderr,"[gt] song globals size=%u (expect %d) patchmap size=%u\n",gsize,GN,psize);
  FILE*out=fopen(argv[3],"w");
  fprintf(out,"# CPU: "); { FILE*c=fopen("/proc/cpuinfo","r"); char l[512]; while(c&&fgets(l,512,c)) if(!strncmp(l,"model name",10)){ char*p=strchr(l,':'); fprintf(out,"%s",p?p+2:l); break;} if(c)fclose(c);} 
  fprintf(out,"# image=%s NW=%d GN=%d REV_N=%d MD0=%d VL=%d VH=%d CP0=%d comp=%d song_gsize=%u\n",argv[1],NW,GN,REV_N,MD0,VL,VH,CP0,A_COMP?1:0,gsize);
  fprintf(out,"# SONG"); for(u32 i=0;i<gsize&&i<40;i++) fprintf(out," %u",globals[i]); fprintf(out,"\n");
  // baselines
  u8 base[3][64]; memset(base,0,sizeof base);
  memcpy(base[0],globals,GN<gsize?GN:gsize);
  for(int b=1;b<3;b++){ for(int i=0;i<GN;i++) base[b][i]=rnd()&127;
    if(A_COMP){ base[b][CP0+0]=1+(rnd()&1); base[b][CP0+1]=rnd()&1; base[b][CP0+2]=(b==1)?1+(rnd()&1):0; } }
  char*cws=strdup(argv[4]);
  for(char*t=strtok(cws,",");t;t=strtok(NULL,",")){
    u16 cw=(u16)strtoul(t,NULL,16);
    do_init(patchmap,cw);
    u32 cb=0,li=0,sn=0,cs=0,fr=0;
#if A_COBASE
    cb=*(u32*)A_COBASE; li=*(u32*)A_LIN; sn=*(u32*)A_SIN; cs=*(u32*)A_COS; fr=*(u32*)A_FRAME;
#endif
    fprintf(out,"I %04x %08x %08x %08x %08x %08x\n",cw,cb,li,sn,cs,fr);
    u32 w[64];
    // 1D sweeps
    for(int b=0;b<3;b++) for(int p=0;p<GN;p++) for(int v=0;v<128;v++){
      u8 g[64]; memcpy(g,base[b],GN); g[p]=v; do_glob(g,cw); dumpw(w);
      fprintf(out,"S %04x %d %d %d",cw,b,p,v); for(int i=0;i<NW;i++) fprintf(out," %08x",w[i]); fprintf(out,"\n"); }
    // comp 3D: threshold x outgain x autogain (song baseline)
    if(A_COMP) for(int ag=0;ag<2;ag++) for(int th=0;th<128;th++) for(int og=0;og<128;og++){
      u8 g[64]; memcpy(g,base[0],GN); g[CP0+2]=ag; g[CP0+4]=th; g[CP0+8]=og; do_glob(g,cw);
      const u32*c=(u32*)A_COMP; fprintf(out,"T %04x %d %d %d %08x %08x\n",cw,ag,th,og,c[2],c[4]); }
    // random full-vector validation
    for(int n=0;n<20000;n++){ u8 g[64]; for(int i=0;i<GN;i++) g[i]=rnd()&127; do_glob(g,cw); dumpw(w);
      fprintf(out,"X %04x",cw); for(int i=0;i<GN;i++) fprintf(out," %02x",g[i]); fprintf(out," :"); for(int i=0;i<NW;i++) fprintf(out," %08x",w[i]); fprintf(out,"\n"); }
  }
  fclose(out); return 0; }
