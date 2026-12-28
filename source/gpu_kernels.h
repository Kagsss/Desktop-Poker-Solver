// GPU programs for the solver (OpenCL C). Compiled by the graphics driver when a solve starts.
// Storage of one decision point on one board: [regrets nA*n][average nA*n][scales n], all 16-bit.
// Every hand has its own power-of-two scale for its regrets and for its average, so no pass over the whole range is needed.
static const char* GPU_SRC = R"CLSRC(
#define E 32
#ifndef WG
#define WG 64
#endif
#ifdef NOHINT
#define UNROLL
#else
#define UNROLL __attribute__((opencl_unroll_hint(16)))
#endif
// Each work item handles four neighbouring hands with vector loads: every row is padded to a multiple of 16 hands.
inline float4 sc_of(uint4 e){ return as_float4(e<<23); }              // 0 -> 0.0
inline uint4 sc_for(float4 mx, int bits){                             // biased exponent so that mx/scale < 2^bits
  int4 e=as_int4((as_uint4(mx)>>23)&255u)-(bits-1); return as_uint4(max(e,(int4)(0))); }
inline float4 inv_of(uint4 e){ return select((float4)(0.0f),as_float4((254u-e)<<23),e!=(uint4)(0u)); }
inline float4 rnd(uint i, uint seed){ uint4 z=((uint4)(i,i+1,i+2,i+3)+seed)*0x9E3779B9u; z^=z>>15; z*=0x2C1B3C6Du; z^=z>>12; return convert_float4(z>>8)*(1.0f/16777216.0f); }
#define US4(p) ((__global ushort4*)(p))
#define F4(p) ((__global float4*)(p))

// How one decision point is stored: regrets, then the average, then one scale of each per hand. RB and AB are bytes per number.
// With 8-bit numbers both scales share one byte: 15 steps of a factor 4 below a fixed top (RTOP, ATOP). 16-bit numbers use whole powers of two.
#ifndef RB
#define RB 2
#endif
#ifndef AB
#define AB 2
#endif
#ifndef RTOP
#define RTOP 12.0f
#endif
#ifndef ATOP
#define ATOP 1.0f
#endif
inline float4 q_sc(uint4 e,float top){ return select(native_exp2(convert_float4(e)*2.0f+(top-30.0f)),(float4)(0.0f),e==(uint4)(0u)); }
inline float4 q_inv(uint4 e,float top){ return select(native_exp2((30.0f-top)-convert_float4(e)*2.0f),(float4)(0.0f),e==(uint4)(0u)); }
inline uint4 q_for(float4 mx,float bits,float top){ float4 t=clamp(ceil((native_log2(fmax(mx,(float4)(1e-30f)))-bits-top)*0.5f+15.0f),1.0f,15.0f); return select(convert_uint4(t),(uint4)(0u),mx<=0.0f); }
inline uint4 x8(uint4 v){ return (v&15u)|((v&0xF0u)<<4); }
#define B8 ((__global uchar*)b)
#define R16L(a) convert_float4(*(__global short4*)(b+(a)*n+h))
#define R16S(a,v) *(__global short4*)(b+(a)*n+h)=convert_short4(convert_int4(floor(fmin(v,(float4)(32767.0f)))))
#define R8L(a) convert_float4(*(__global char4*)(B8+(a)*n+h))
#define R8S(a,v) *(__global char4*)(B8+(a)*n+h)=convert_char4(convert_int4(clamp(floor(v),-128.0f,127.0f)))
#define A16L(o) convert_float4(*(__global ushort4*)(B8+(o)+2*h))
#define A16S(o,v) *(__global ushort4*)(B8+(o)+2*h)=convert_ushort4(convert_int4(fmin(v,(float4)(65535.0f))))
#define A8L(o) convert_float4(*(__global uchar4*)(B8+(o)+h))
#define A8S(o,v) *(__global uchar4*)(B8+(o)+h)=convert_uchar4(convert_int4(fmin(v,(float4)(255.0f))))
#if RB==1
#define EXL(K) x8(convert_uint4(*(__global uchar4*)(B8+(K)*n*2+h)))
#define EXS(K,v) { uint4 w_=(v); *(__global uchar4*)(B8+(K)*n*2+h)=convert_uchar4((w_&15u)|((w_>>4)&0xF0u)); }
#define BLK(k) (((k)*2+1)*n/2)
#else
#define EXL(K) convert_uint4(*(__global ushort4*)(b+2*(K)*n+h))
#define EXS(K,v) *(__global ushort4*)(b+2*(K)*n+h)=convert_ushort4(v)
#define BLK(k) ((2*(k)+1)*n)
#endif
#if RB==1
#define LDR(a) R8L(a)
#define STR(a,v) R8S(a,v)
#define RSC(e) q_sc(e,RTOP)
#define RINV(e) q_inv(e,RTOP)
#define RFOR(m) q_for(m,6.99f,RTOP)
#else
#define LDR(a) R16L(a)
#define STR(a,v) R16S(a,v)
#define RSC(e) sc_of(e)
#define RINV(e) inv_of(e)
#define RFOR(m) sc_for(m,15)
#endif
#if AB==1
#define LDA(a,K) A8L((K)*n*RB+(a)*n)
#define STA(a,K,v) A8S((K)*n*RB+(a)*n,v)
#define ASC(e) q_sc(e,ATOP)
#define AINV(e) q_inv(e,ATOP)
#define AFOR(m) q_for(m,7.99f,ATOP)
#else
#define LDA(a,K) A16L((K)*n*RB+(a)*n*2)
#define STA(a,K,v) A16S((K)*n*RB+(a)*n*2,v)
#define ASC(e) sc_of(e)
#define AINV(e) inv_of(e)
#define AFOR(m) sc_for(m,16)
#endif
// ---- forward: reach of the acting player after each action
#define FWD(K) inline void fwd##K(__global const int* e,int n,int S,int NS,int h,int s,__global ushort* b,__global float* scr,int own,int useAvg,uint seed){ \
  float4 x[K]; float4 sum=(float4)(0.0f); \
  float4 r=*F4(scr+(e[2]*S+s)*NS+h); \
  if(useAvg){ UNROLL for(int a=0;a<K;a++){ x[a]=LDA(a,K); sum+=x[a]; } } \
  else { UNROLL for(int a=0;a<K;a++){ x[a]=fmax(LDR(a),(float4)(0.0f)); sum+=x[a]; } } \
  int4 ok=sum>0.0f; float4 m=select((float4)(0.0f),r/sum,ok), u=select(r*(1.0f/K),(float4)(0.0f),ok); \
  UNROLL for(int a=0;a<K;a++) x[a]=x[a]*m+u; \
  UNROLL for(int a=0;a<K;a++) if(!own||((e[3]>>a)&1)) *F4(scr+(e[8+a]*S+s)*NS+h)=x[a]; }

// ---- backward at the traverser's decisions: value, and new regrets (or the best action when measuring exploitability)
#define BWD(K) inline void bwd##K(__global const int* e,int n,int S,int NS,int h,int s,__global ushort* b,__global float* scr,int br,float posD,float negD,float strD,uint seed){ \
  float4 v[K]; UNROLL for(int a=0;a<K;a++) v[a]=*F4(scr+(e[20+a]*S+s)*NS+h); \
  if(br){ float4 m=v[0]; UNROLL for(int a=1;a<K;a++) m=fmax(m,v[a]); *F4(scr+(e[4]*S+s)*NS+h)=m; return; } \
  float4 x[K]; float4 sum=(float4)(0.0f), V=(float4)(0.0f), W=(float4)(0.0f); uint4 ex=EXL(K); float4 sc=RSC(ex&255u); \
  UNROLL for(int a=0;a<K;a++){ x[a]=LDR(a); float4 p=fmax(x[a],(float4)(0.0f)); sum+=p; V+=v[a]*p; W+=v[a]; } \
  V=select(W*(1.0f/K),V/sum,sum>0.0f); \
  *F4(scr+(e[4]*S+s)*NS+h)=V; float4 mx=(float4)(0.0f); \
  { float4 r=*F4(scr+(e[2]*S+s)*NS+h); int4 ok=sum>0.0f; float4 m=select((float4)(0.0f),r/sum,ok), u=select(r*(1.0f/K),(float4)(0.0f),ok), as=ASC(ex>>8)*strD, y[K]; \
    UNROLL for(int a=0;a<K;a++){ y[a]=LDA(a,K)*as+fmax(x[a],(float4)(0.0f))*m+u; mx=fmax(mx,y[a]); } \
    uint4 ne=AFOR(mx); float4 iv=AINV(ne); \
    UNROLL for(int a=0;a<K;a++) STA(a,K,y[a]*iv+rnd((uint)(e[5]+s*131+a*n+h),seed)); \
    ex=ne<<8; mx=(float4)(0.0f); } \
  UNROLL for(int a=0;a<K;a++){ x[a]=x[a]*sc*select((float4)(negD),(float4)(posD),x[a]>0.0f)+v[a]-V; mx=fmax(mx,fabs(x[a])); } \
  uint4 ne=RFOR(mx); float4 iv=RINV(ne); \
  UNROLL for(int a=0;a<K;a++) STR(a,x[a]*iv+rnd((uint)(e[5]+s*131+a*n+h),seed^0x5bd1e995u)); \
  EXS(K,ex|ne); }

#if MAXA>=12
#define CASES(F,...) switch(e[1]){case 1:F##1(__VA_ARGS__);break;case 2:F##2(__VA_ARGS__);break;case 3:F##3(__VA_ARGS__);break;case 4:F##4(__VA_ARGS__);break;case 5:F##5(__VA_ARGS__);break;case 6:F##6(__VA_ARGS__);break;case 7:F##7(__VA_ARGS__);break;case 8:F##8(__VA_ARGS__);break;case 9:F##9(__VA_ARGS__);break;case 10:F##10(__VA_ARGS__);break;case 11:F##11(__VA_ARGS__);break;case 12:F##12(__VA_ARGS__);break;}
#define GEN(F) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) F(12)
#elif MAXA>=6
#define CASES(F,...) switch(e[1]){case 1:F##1(__VA_ARGS__);break;case 2:F##2(__VA_ARGS__);break;case 3:F##3(__VA_ARGS__);break;case 4:F##4(__VA_ARGS__);break;case 5:F##5(__VA_ARGS__);break;case 6:F##6(__VA_ARGS__);break;}
#define GEN(F) F(1) F(2) F(3) F(4) F(5) F(6)
#else
#define CASES(F,...) switch(e[1]){case 1:F##1(__VA_ARGS__);break;case 2:F##2(__VA_ARGS__);break;case 3:F##3(__VA_ARGS__);break;case 4:F##4(__VA_ARGS__);break;}
#define GEN(F) F(1) F(2) F(3) F(4)
#endif
GEN(FWD)
GEN(BWD)

__kernel void fwd(__global const int* tbl,int ls,int n,int S,int NS,uint base,__global ushort* st,__global float* scr,int own,int useAvg,uint seed){
  int h=4*(int)get_global_id(0), s=get_global_id(1); if(h>=n) return; __global const int* e=tbl+(ls+(int)get_global_id(2))*E;
  __global ushort* b=st+(base+(uint)e[0]*(uint)S+(uint)s*(uint)BLK(e[1]));
  CASES(fwd,e,n,S,NS,h,s,b,scr,own,useAvg,seed) }

__kernel void bwd(__global const int* tbl,int ls,int n,int S,int NS,uint base,__global ushort* st,__global float* scr,int br,float posD,float negD,float strD,uint seed){
  int h=4*(int)get_global_id(0), s=get_global_id(1); if(h>=n) return; __global const int* e=tbl+(ls+(int)get_global_id(2))*E;
  __global ushort* b=st+(base+(uint)e[0]*(uint)S+(uint)s*(uint)BLK(e[1]));
  CASES(bwd,e,n,S,NS,h,s,b,scr,br,posD,negD,strD,seed) }

// ---- the same for the earlier streets, which always keep 16 bits
#define EXLu(K) convert_uint4(*(__global ushort4*)(b+2*(K)*n+h))
#define EXSu(K,v) *(__global ushort4*)(b+2*(K)*n+h)=convert_ushort4(v)
#define BLKu(k) ((2*(k)+1)*n)
#define LDRu(a) R16L(a)
#define STRu(a,v) R16S(a,v)
#define LDAu(a,K) A16L((K)*n*2+(a)*n*2)
#define STAu(a,K,v) A16S((K)*n*2+(a)*n*2,v)
#define RSCu(e) sc_of(e)
#define ASCu(e) sc_of(e)
#define RINVu(e) inv_of(e)
#define AINVu(e) inv_of(e)
#define RFORu(m) sc_for(m,15)
#define AFORu(m) sc_for(m,16)
#define FWDU(K) inline void fwdu##K(__global const int* e,int n,int S,int NS,int h,int s,__global ushort* b,__global float* scr,int own,int useAvg,uint seed){ \
  float4 x[K]; float4 sum=(float4)(0.0f); \
  float4 r=*F4(scr+(e[2]*S+s)*NS+h); \
  if(useAvg){ UNROLL for(int a=0;a<K;a++){ x[a]=LDAu(a,K); sum+=x[a]; } } \
  else { UNROLL for(int a=0;a<K;a++){ x[a]=fmax(LDRu(a),(float4)(0.0f)); sum+=x[a]; } } \
  int4 ok=sum>0.0f; float4 m=select((float4)(0.0f),r/sum,ok), u=select(r*(1.0f/K),(float4)(0.0f),ok); \
  UNROLL for(int a=0;a<K;a++) x[a]=x[a]*m+u; \
  UNROLL for(int a=0;a<K;a++) if(!own||((e[3]>>a)&1)) *F4(scr+(e[8+a]*S+s)*NS+h)=x[a]; }

#define BWDU(K) inline void bwdu##K(__global const int* e,int n,int S,int NS,int h,int s,__global ushort* b,__global float* scr,int br,float posD,float negD,float strD,uint seed){ \
  float4 v[K]; UNROLL for(int a=0;a<K;a++) v[a]=*F4(scr+(e[20+a]*S+s)*NS+h); \
  if(br){ float4 m=v[0]; UNROLL for(int a=1;a<K;a++) m=fmax(m,v[a]); *F4(scr+(e[4]*S+s)*NS+h)=m; return; } \
  float4 x[K]; float4 sum=(float4)(0.0f), V=(float4)(0.0f), W=(float4)(0.0f); uint4 ex=EXLu(K); float4 sc=RSCu(ex&255u); \
  UNROLL for(int a=0;a<K;a++){ x[a]=LDRu(a); float4 p=fmax(x[a],(float4)(0.0f)); sum+=p; V+=v[a]*p; W+=v[a]; } \
  V=select(W*(1.0f/K),V/sum,sum>0.0f); \
  *F4(scr+(e[4]*S+s)*NS+h)=V; float4 mx=(float4)(0.0f); \
  { float4 r=*F4(scr+(e[2]*S+s)*NS+h); int4 ok=sum>0.0f; float4 m=select((float4)(0.0f),r/sum,ok), u=select(r*(1.0f/K),(float4)(0.0f),ok), as=ASCu(ex>>8)*strD, y[K]; \
    UNROLL for(int a=0;a<K;a++){ y[a]=LDAu(a,K)*as+fmax(x[a],(float4)(0.0f))*m+u; mx=fmax(mx,y[a]); } \
    uint4 ne=AFORu(mx); float4 iv=AINVu(ne); \
    UNROLL for(int a=0;a<K;a++) STAu(a,K,y[a]*iv+rnd((uint)(e[5]+s*131+a*n+h),seed)); \
    ex=ne<<8; mx=(float4)(0.0f); } \
  UNROLL for(int a=0;a<K;a++){ x[a]=x[a]*sc*select((float4)(negD),(float4)(posD),x[a]>0.0f)+v[a]-V; mx=fmax(mx,fabs(x[a])); } \
  uint4 ne=RFORu(mx); float4 iv=RINVu(ne); \
  UNROLL for(int a=0;a<K;a++) STRu(a,x[a]*iv+rnd((uint)(e[5]+s*131+a*n+h),seed^0x5bd1e995u)); \
  EXSu(K,ex|ne); }

GEN(FWDU)
GEN(BWDU)

__kernel void fwdu(__global const int* tbl,int ls,int n,int S,int NS,uint base,__global ushort* st,__global float* scr,int own,int useAvg,uint seed){
  int h=4*(int)get_global_id(0), s=get_global_id(1); if(h>=n) return; __global const int* e=tbl+(ls+(int)get_global_id(2))*E;
  __global ushort* b=st+(base+(uint)e[0]*(uint)S+(uint)s*(uint)BLKu(e[1]));
  CASES(fwdu,e,n,S,NS,h,s,b,scr,own,useAvg,seed) }

__kernel void bwdu(__global const int* tbl,int ls,int n,int S,int NS,uint base,__global ushort* st,__global float* scr,int br,float posD,float negD,float strD,uint seed){
  int h=4*(int)get_global_id(0), s=get_global_id(1); if(h>=n) return; __global const int* e=tbl+(ls+(int)get_global_id(2))*E;
  __global ushort* b=st+(base+(uint)e[0]*(uint)S+(uint)s*(uint)BLKu(e[1]));
  CASES(bwdu,e,n,S,NS,h,s,b,scr,br,posD,negD,strD,seed) }

// opponent's decision: his actions are already in the reach, so the values just add up
__kernel void bopp(__global const int* tbl,int ls,int n,int S,int NS,__global float* scr){
  int h=4*(int)get_global_id(0), s=get_global_id(1); if(h>=n) return; __global const int* e=tbl+(ls+(int)get_global_id(2))*E;
  float4 v=*F4(scr+(e[20]*S+s)*NS+h); for(int a=1;a<e[1];a++) v+=*F4(scr+(e[20+a]*S+s)*NS+h); *F4(scr+(e[4]*S+s)*NS+h)=v; }

// ---- a card is dealt: copy the reach of the hands that are still possible, in the order of the new board
__kernel void deal(__global const int* tbl,int ls,int n,int S,int s0,int NS,int SP,int NSP,__global const int* par,int ordN,__global const ushort* ord,__global const float* up,__global float* scr,int col){
  int x=get_global_id(0), s=get_global_id(2); if(x>=NS) return; __global const int* e=tbl+(ls+(int)get_global_id(1))*E;
  float r=0; if(x<n){ uint h=ord[(s0+s)*ordN+x]; if(h!=0xFFFFu) r=up[(e[col]*SP+par[s0+s])*NSP+(int)h]; }
  scr[(e[col+1]*S+s)*NS+x]=r; }

// ---- and back: add up the values over every card that can come
__kernel void chance(__global const int* tbl,int ls,int n,int S,int s0,int NS,int SP,int t0,int NSP,__global const int* cst,__global const int* cen,__global const ushort* perm,__global const ushort* inv,__global float* up,__global const float* scr,float sc){
  int h=get_global_id(0); if(h>=n) return; int t=t0+(int)get_global_id(1); __global const int* e=tbl+(ls+(int)get_global_id(2))*E;
  float v=0; for(int k=cst[t];k<cst[t+1];k++){ int sl=cen[2*k], pm=cen[2*k+1]; int g=pm<0?h:(int)perm[pm*n+h]; uint x=inv[sl*n+g]; if(x!=0xFFFFu) v+=scr[(e[4]*S+sl-s0)*NS+(int)x]; }
  up[(e[5]*SP+t)*NSP+h]=v*sc; }

// ---- showdown: one work group per (decision line, board). Hands lie in order of strength.
// F: running total of the opponent's weight over the lists of hands that hold each card, one list after another. P: the same over all hands.
// Every hand then gets its answer from a few lookups. All reads from the card's main memory are issued together, so nothing waits in line.
#define SCAN2(A) barrier(CLK_LOCAL_MEM_FENCE); for(int d=1;d<WG;d<<=1){ if(l&d) A[l]+=A[(l&~(d-1))-1]; barrier(CLK_LOCAL_MEM_FENCE); }
#define PICK(i) ((i)==0xFFFFu?0.0f:P[i])      // the opponent's weights are copied to local memory first: scattered reads are cheap there
// CLN, PN, NI0/NI1: table sizes, fixed when this is compiled
#define FC (CLN/WG/4)
#define PC (PN/WG)
// One group loads a board's tables into registers once and then goes through up to JB decision lines with them.
#ifndef JB
#define JB 8
#endif
#define NR ((NSLAST+WG-1)/WG)
#define NRU ((NSUP+WG-1)/WG)
__kernel __attribute__((reqd_work_group_size(WG,1,1)))
void sd(__global const int* restrict tbl,int ls,int cnt,int nI,int S,int s0,int NS,__global const uint4* restrict rec,__global const ushort* restrict cst,__global const ushort4* restrict cl,__global float* scr,__local float* P,__local float* F,__local float2* cu,__local float2* L,int nO){
  int l=get_local_id(0), s=get_group_id(2), g=s0+s, j0=(int)get_group_id(1)*JB, j1=min(j0+JB,cnt);
  uint4 r[NR]; ushort4 ix[FC]; int c0=0, c1=0;
  UNROLL for(int k=0;k<NR;k++) r[k]=l+k*WG<nI?rec[g*nI+l+k*WG]:(uint4)(0xFFFFFFFFu);
  { __global const ushort4* q=cl+g*(CLN/4)+l*FC; UNROLL for(int k=0;k<FC;k++) ix[k]=q[k]; }
  if(l<52){ c0=cst[g*53+l]; c1=cst[g*53+l+1]; }
  for(int jb=j0;jb<j1;jb++){ __global const int* e=tbl+(ls+jb)*E; __global const float* ro=scr+(e[2]*S+s)*NS;
    float4 fv[FC]; float pv[PC]; float fa=0, pa=0;
    UNROLL for(int k=0;k<PC;k++){ int j=l*PC+k; pv[k]=j<nO?ro[j]:0.0f; }
    barrier(CLK_LOCAL_MEM_FENCE); UNROLL for(int k=0;k<PC;k++) P[l*PC+k]=pv[k]; barrier(CLK_LOCAL_MEM_FENCE);
    UNROLL for(int k=0;k<FC;k++) fv[k]=(float4)(PICK(ix[k].x),PICK(ix[k].y),PICK(ix[k].z),PICK(ix[k].w));
    float hT=as_float(e[6]), c=as_float(e[7]), fm=as_float(e[8]); int hf=e[5]>=0;
    UNROLL for(int k=0;k<FC;k++) fa+=fv[k].x+fv[k].y+fv[k].z+fv[k].w;
    UNROLL for(int k=0;k<PC;k++) pa+=pv[k];
    barrier(CLK_LOCAL_MEM_FENCE); L[l]=(float2)(fa,pa); SCAN2(L)
    float2 a0=l?L[l-1]:(float2)(0.0f); fa=a0.x; pa=a0.y; float tot=L[WG-1].y;
    UNROLL for(int k=0;k<FC;k++){ int j=(l*FC+k)*4; F[j]=fa; fa+=fv[k].x; F[j+1]=fa; fa+=fv[k].y; F[j+2]=fa; fa+=fv[k].z; F[j+3]=fa; fa+=fv[k].w; }
    UNROLL for(int k=0;k<PC;k++){ P[l*PC+k]=pa; pa+=pv[k]; }
    if(l==WG-1){ F[CLN]=fa; P[PN]=pa; } barrier(CLK_LOCAL_MEM_FENCE);
    if(l<52){ float f0=F[c0], f1=F[c1]; cu[l]=(float2)(2.0f*hT*f0+c*(f1-f0),-(f1-f0)); }
    barrier(CLK_LOCAL_MEM_FENCE);
    __global float* o=scr+(e[4]*S+s)*NS+l; __global float* fo=scr+(e[5]*S+s)*NS+l; float v[NR], f[NR];
    UNROLL for(int k=0;k<NR;k++){ uint ab=r[k].s3&0xFFFFu; v[k]=0; f[k]=0; if(ab!=0xFFFFu){ float2 z=cu[ab&255]+cu[ab>>8]; uint q=r[k].s3>>16; float sm=q!=0xFFFFu?P[q+1]-P[q]:0.0f;
        v[k]=hT*(P[r[k].s0&0xFFFFu]+P[r[k].s0>>16]-F[r[k].s1&0xFFFFu]-F[r[k].s1>>16]-F[r[k].s2&0xFFFFu]-F[r[k].s2>>16])+z.x-c*tot+(hT-c)*sm; f[k]=fm*(tot+z.y+sm); } }
    UNROLL for(int k=0;k<NR;k++) if(l+k*WG<nI) o[k*WG]=v[k];
    if(hf) UNROLL for(int k=0;k<NR;k++) if(l+k*WG<nI) fo[k*WG]=f[k]; } }

// ---- someone folded: the pot goes to the other player whatever the cards
__kernel __attribute__((reqd_work_group_size(WG,1,1)))
void fold(__global const int* restrict tbl,int ls,int cnt,int nI,int S,int s0,int NS,__global const uint4* restrict rec,__global const ushort* restrict cst,__global const ushort4* restrict cl,__global float* scr,__local float* F,__local float* cs,__local float* L,__local float* P,int nO){
  int l=get_local_id(0), s=get_group_id(2), g=s0+s, j0=(int)get_group_id(1)*JB, j1=min(j0+JB,cnt);
  uint r[NR]; ushort4 ix[FC]; int c0=0, c1=0;
  UNROLL for(int k=0;k<NR;k++) r[k]=l+k*WG<nI?rec[g*nI+l+k*WG].s3:0xFFFFFFFFu;
  { __global const ushort4* q=cl+g*(CLN/4)+l*FC; UNROLL for(int k=0;k<FC;k++) ix[k]=q[k]; }
  if(l<52){ c0=cst[g*53+l]; c1=cst[g*53+l+1]; }
  for(int jb=j0;jb<j1;jb++){ __global const int* e=tbl+(ls+jb)*E; __global const float* ro=scr+(e[2]*S+s)*NS;
    float4 fv[FC]; float sm[NR], fa=0;
    { float t[PC]; UNROLL for(int k=0;k<PC;k++){ int j=l*PC+k; t[k]=j<nO?ro[j]:0.0f; } barrier(CLK_LOCAL_MEM_FENCE); UNROLL for(int k=0;k<PC;k++) P[l*PC+k]=t[k]; barrier(CLK_LOCAL_MEM_FENCE); }
    UNROLL for(int k=0;k<NR;k++){ uint q=r[k]>>16; sm[k]=PICK(q); }
    UNROLL for(int k=0;k<FC;k++) fv[k]=(float4)(PICK(ix[k].x),PICK(ix[k].y),PICK(ix[k].z),PICK(ix[k].w));
    UNROLL for(int k=0;k<FC;k++) fa+=fv[k].x+fv[k].y+fv[k].z+fv[k].w;
    barrier(CLK_LOCAL_MEM_FENCE); L[l]=fa; SCAN2(L) fa=l?L[l-1]:0.0f; float tot=0.5f*L[WG-1], m=as_float(e[6]);
    UNROLL for(int k=0;k<FC;k++){ int j=(l*FC+k)*4; F[j]=fa; fa+=fv[k].x; F[j+1]=fa; fa+=fv[k].y; F[j+2]=fa; fa+=fv[k].z; F[j+3]=fa; fa+=fv[k].w; }
    if(l==WG-1) F[CLN]=fa; barrier(CLK_LOCAL_MEM_FENCE);
    if(l<52) cs[l]=F[c1]-F[c0];
    barrier(CLK_LOCAL_MEM_FENCE);
    __global float* o=scr+(e[4]*S+s)*NS+l;
    UNROLL for(int k=0;k<NR;k++) if(l+k*WG<nI){ uint ab=r[k]&0xFFFFu; o[k*WG]=ab!=0xFFFFu?m*(tot-cs[ab&255]-cs[ab>>8]+sm[k]):0.0f; } } }
// the same for the earlier streets, where the lists are a little longer
#define FCU (CLNU/WG/4)
#define PCU NRU
__kernel __attribute__((reqd_work_group_size(WG,1,1)))
void foldu(__global const int* restrict tbl,int ls,int cnt,int nI,int S,int s0,int NS,__global const uint4* restrict rec,__global const ushort* restrict cst,__global const ushort4* restrict cl,__global float* scr,__local float* F,__local float* cs,__local float* L,__local float* P,int nO){
  int l=get_local_id(0), s=get_group_id(2), g=s0+s, j0=(int)get_group_id(1)*JB, j1=min(j0+JB,cnt);
  uint r[NRU]; ushort4 ix[FCU]; int c0=0, c1=0;
  UNROLL for(int k=0;k<NRU;k++) r[k]=l+k*WG<nI?rec[g*nI+l+k*WG].s3:0xFFFFFFFFu;
  { __global const ushort4* q=cl+g*(CLNU/4)+l*FCU; UNROLL for(int k=0;k<FCU;k++) ix[k]=q[k]; }
  if(l<52){ c0=cst[g*53+l]; c1=cst[g*53+l+1]; }
  for(int jb=j0;jb<j1;jb++){ __global const int* e=tbl+(ls+jb)*E; __global const float* ro=scr+(e[2]*S+s)*NS;
    float4 fv[FCU]; float sm[NRU], fa=0;
    { float t[PCU]; UNROLL for(int k=0;k<PCU;k++){ int j=l*PCU+k; t[k]=j<nO?ro[j]:0.0f; } barrier(CLK_LOCAL_MEM_FENCE); UNROLL for(int k=0;k<PCU;k++) P[l*PCU+k]=t[k]; barrier(CLK_LOCAL_MEM_FENCE); }
    UNROLL for(int k=0;k<NRU;k++){ uint q=r[k]>>16; sm[k]=PICK(q); }
    UNROLL for(int k=0;k<FCU;k++) fv[k]=(float4)(PICK(ix[k].x),PICK(ix[k].y),PICK(ix[k].z),PICK(ix[k].w));
    UNROLL for(int k=0;k<FCU;k++) fa+=fv[k].x+fv[k].y+fv[k].z+fv[k].w;
    barrier(CLK_LOCAL_MEM_FENCE); L[l]=fa; SCAN2(L) fa=l?L[l-1]:0.0f; float tot=0.5f*L[WG-1], m=as_float(e[6]);
    UNROLL for(int k=0;k<FCU;k++){ int j=(l*FCU+k)*4; F[j]=fa; fa+=fv[k].x; F[j+1]=fa; fa+=fv[k].y; F[j+2]=fa; fa+=fv[k].z; F[j+3]=fa; fa+=fv[k].w; }
    if(l==WG-1) F[CLNU]=fa; barrier(CLK_LOCAL_MEM_FENCE);
    if(l<52) cs[l]=F[c1]-F[c0];
    barrier(CLK_LOCAL_MEM_FENCE);
    __global float* o=scr+(e[4]*S+s)*NS+l;
    UNROLL for(int k=0;k<NRU;k++) if(l+k*WG<nI){ uint ab=r[k]&0xFFFFu; o[k*WG]=ab!=0xFFFFu?m*(tot-cs[ab&255]-cs[ab>>8]+sm[k]):0.0f; } } }
)CLSRC";
