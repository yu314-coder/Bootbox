/* run-time part of pre-translated guest code: matches tcg/wasm32.h (wasmContext), tcg/aot.c (units) */
typedef unsigned char u8;typedef unsigned short u16;typedef unsigned u32;typedef unsigned long long u64;
typedef signed char i8;typedef short i16;typedef int i32;typedef long long i64;typedef unsigned __int128 u128;typedef __int128 i128;
#include <wasm_simd128.h>
typedef v128_t v4;
#define MA __attribute__((aligned(1),may_alias))
typedef u8 __attribute__((may_alias)) m8;typedef u16 MA m16;typedef u32 MA m32;typedef u64 MA m64;typedef v4 MA m128;
struct ctx{u8*env;u64*stack;u32 tb_ptr;u32 tci;u32 do_init;u32 done;u64*s128;u32 unw;u32 xvec;i32 budget;u64*regs;u32 deopt;};
struct mem{u32 tc,tb;};                                  /* one member block of a unit as it is in this run */
struct unit{u32 broken,lookup,jmpoff,jcarr,fpr,fpz,fpd,fn;struct mem m[];};
struct inst{u32 tb,fidx,used,disp;u16 samples,tries;u32 aot;};
extern struct unit*const* const UT;                      /* table of units, filled in by the engine */
typedef u32 (*blk)(struct ctx*);
#define LIKELY(x) __builtin_expect(!!(x),1)
#define UNL(x) __builtin_expect(!!(x),0)
#define COLD __attribute__((cold))
struct tlbe{u64 r,w,x;u32 add,pad;};
#define TLB(a) ((struct tlbe*)(tab##0+0))
#define FENCE __asm__ volatile("":::"memory");__atomic_thread_fence(5)
static inline __attribute__((always_inline)) u32 ent(u32 mask,u32 table,u64 a){return table+(((u32)(a>>7))&mask);}
/* leave for block t (a TB code address): straight into its compiled code when it has some */
#define LEAVE(t) do{u32 _lt=(t);C->tb_ptr=_lt;C->do_init=1;if(LIKELY(_lt)){i32 _b=C->budget-1;C->budget=_b;if(LIKELY(_b>0)){struct inst*_s=*(struct inst**)(_lt+C->xvec);if(LIKELY(_s!=0)&&LIKELY(_s->tb==_lt)){_s->used=1;__attribute__((musttail)) return ((blk)_s->fidx)(C);}}}return 0;}while(0)
#define HF(i) (((u32*)R->fn)[i])
#define EXIT(v) do{C->tb_ptr=0;return (v);}while(0)
#define GTB(i,n) do{u32 _t=*(volatile u32*)(R->m[i].tb+R->jmpoff+4*(n));if(LIKELY(_t))LEAVE(_t);EXIT(R->m[i].tb|(n));}while(0)
#define GPTR() do{u32 _t=((u32(*)(u8*))R->lookup)(E);LEAVE(_t);}while(0)
/* the state is that of a block boundary or in the middle of one: the engine goes on from there */
#define BAIL() do{C->tb_ptr=0;C->do_init=1;return 0;}while(0)
#define BAIL0(i) do{C->tb_ptr=R->m[i].tc;C->do_init=1;C->deopt=1;return 0;}while(0)
static inline float U2F(u32 u){union{u32 u;float f;}z={u};return z.f;} static inline u32 F2U(float f){union{float f;u32 u;}z={f};return z.u;}
static inline double U2D(u64 u){union{u64 u;double f;}z={u};return z.f;} static inline u64 D2U(double f){union{double f;u64 u;}z={f};return z.u;}
/* flags, as target/i386/tcg/cc_helper.c computes them */
static inline u32 par(u64 d){return (~(u32)__builtin_popcount((u8)d)&1)<<2;}
#define CCT(S,T,ST,B) \
static inline u32 szp##S(T d){return par(d)|(d==0?0x40:0)|((u32)(d>>(B-1))<<7);}\
static inline u32 ovf##S(T x){return (u32)(x>>(B-1))<<11;}
CCT(0,u8,i8,8) CCT(1,u16,i16,16) CCT(2,u32,i32,32) CCT(3,u64,i64,64)
#define ALLC(S,T,B) \
 case 6+S:{T d=dst,a=s1,b=d-a;return (d<a)|((d^a^b)&16)|szp##S(d)|ovf##S((T)(~(a^b)&(a^d)));}\
 case 10+S:{T d=dst,a=s1,c=s2,b=d-a-c;return (c?d<=a:d<a)|((d^a^b)&16)|szp##S(d)|ovf##S((T)(~(a^b)&(a^d)));}\
 case 14+S:{T d=dst,b=s1,a=d+b;return (a<b)|((d^a^b)&16)|szp##S(d)|ovf##S((T)((a^b)&(a^d)));}\
 case 18+S:{T d=dst,b=s1,c=s2,a=d+b+c;return (c?a<=b:a<b)|((d^a^b)&16)|szp##S(d)|ovf##S((T)((a^b)&(a^d)));}\
 case 22+S:return szp##S((T)dst);\
 case 26+S:{T d=dst,a=d-1;return (u32)(T)s1|((d^a^1)&16)|szp##S(d)|(d==(T)1<<(B-1)?0x800:0);}\
 case 30+S:{T d=dst,a=d+1;return (u32)(T)s1|((d^a^1)&16)|szp##S(d)|(d==(T)(((T)1<<(B-1))-1)?0x800:0);}\
 case 34+S:{T d=dst,a=s1;return ((a>>(B-1))&1)|szp##S(d)|ovf##S((T)(a^d));}\
 case 38+S:{T d=dst,a=s1;return (a&1)|szp##S(d)|ovf##S((T)(a^d));}\
 case 2+S:return (s1!=0?0x801:0)|szp##S((T)dst);\
 case 42+S:return ((T)s1==0)|(szp##S((T)dst)&~4u);
static u64 cc_all(u64 dst,u64 s1,u64 s2,u32 op){switch(op){case 1:return s1;case 49:return 0x44;case 50:return s1?0:0x40;
 case 46:return (s1&~1ull)|dst;case 47:return (s1&~0x800ull)|(s2<<11);case 48:return (s1&~0x801ull)|dst|(s2<<11);
 ALLC(0,u8,8) ALLC(1,u16,16) ALLC(2,u32,32) ALLC(3,u64,64) default:return 0;}}
#define CC(S,T,B) case 6+S:return (T)dst<(T)s1;case 10+S:return (T)s2?(T)dst<=(T)s1:(T)dst<(T)s1;case 14+S:return (T)(dst+s1)<(T)s1;\
 case 18+S:{T a=(T)(dst+s1+s2);return (T)s2?a<=(T)s1:a<(T)s1;} case 34+S:return ((T)s1>>(B-1))&1;case 42+S:return (T)s1==0;\
 case 2+S:return s1!=0;case 26+S:case 30+S:return s1;case 38+S:return s1&1;
static u64 cc_c(u64 dst,u64 s1,u64 s2,u32 op){switch(op){case 1:case 47:return s1&1;case 46:case 48:return dst;
 CC(0,u8,8) CC(1,u16,16) CC(2,u32,32) CC(3,u64,64) default:return 0;}}
/* packed conversions */
static inline v4 cvttps(v4 a){v4 t=wasm_i32x4_trunc_sat_f32x4(a),ok=wasm_f32x4_lt(wasm_f32x4_abs(a),wasm_f32x4_splat(2147483648.0f));return wasm_v128_bitselect(t,wasm_i32x4_splat(0x80000000),ok);}
static inline u32 tf32(double f){return f>-2147483649.0&&f<2147483648.0?(u32)(i32)f:0x80000000u;}
static inline u64 td64(double f){return f>=-9223372036854775808.0&&f<9223372036854775808.0?(u64)(i64)f:0x8000000000000000ull;}
/* high half of a 64x64-bit product, without the compiler's 128-bit library routine */
static inline u64 mulhu(u64 a,u64 b){u64 al=(u32)a,ah=a>>32,bl=(u32)b,bh=b>>32,ll=al*bl,lh=al*bh,hl=ah*bl,m=(ll>>32)+(u32)lh+(u32)hl;return ah*bh+(lh>>32)+(hl>>32)+(m>>32);}
static inline u64 mulhs(u64 a,u64 b){return mulhu(a,b)-((i64)a<0?b:0)-((i64)b<0?a:0);}
