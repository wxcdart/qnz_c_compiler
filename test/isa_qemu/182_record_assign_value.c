/* The value of a record assignment, for each kind of destination and source,
 * used by an initializer, a chained assignment, a call and a member access. */
#include <stdio.h>
typedef struct { int m[2]; } A;
static int sumA(A s){int r=0;for(int i=0;i<2;i++)r=r*31+s.m[i];return r;}
static A mkA(int b){A s;for(int i=0;i<2;i++)s.m[i]=b+i;return s;}
A gA, grA;
typedef struct { int m[3]; } B;
static int sumB(B s){int r=0;for(int i=0;i<3;i++)r=r*31+s.m[i];return r;}
static B mkB(int b){B s;for(int i=0;i<3;i++)s.m[i]=b+i;return s;}
B gB, grB;
typedef struct { int m[6]; } C;
static int sumC(C s){int r=0;for(int i=0;i<6;i++)r=r*31+s.m[i];return r;}
static C mkC(int b){C s;for(int i=0;i<6;i++)s.m[i]=b+i;return s;}
C gC, grC;
A gaA[3];
B gaB[3];
C gaC[3];
static void t_A_local_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (v = w); printf("t_A_local_local init %d %d\n", sumA(y), sumA(v));
  A z; z = (v = w); printf("t_A_local_local chain %d\n", sumA(z));
  printf("t_A_local_local arg %d\n", sumA(v = w));
  printf("t_A_local_local member %d\n", (v = w).m[1]); }
static void t_A_local_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (v = mkA(20)); printf("t_A_local_call init %d %d\n", sumA(y), sumA(v));
  A z; z = (v = mkA(20)); printf("t_A_local_call chain %d\n", sumA(z));
  printf("t_A_local_call arg %d\n", sumA(v = mkA(20)));
  printf("t_A_local_call member %d\n", (v = mkA(20)).m[1]); }
static void t_A_local_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (v = (A){ {7,8} }); printf("t_A_local_lit init %d %d\n", sumA(y), sumA(v));
  A z; z = (v = (A){ {7,8} }); printf("t_A_local_lit chain %d\n", sumA(z));
  printf("t_A_local_lit arg %d\n", sumA(v = (A){ {7,8} }));
  printf("t_A_local_lit member %d\n", (v = (A){ {7,8} }).m[1]); }
static void t_A_local_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (v = grA); printf("t_A_local_glob init %d %d\n", sumA(y), sumA(v));
  A z; z = (v = grA); printf("t_A_local_glob chain %d\n", sumA(z));
  printf("t_A_local_glob arg %d\n", sumA(v = grA));
  printf("t_A_local_glob member %d\n", (v = grA).m[1]); }
static void t_A_local_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (v = *pw); printf("t_A_local_deref init %d %d\n", sumA(y), sumA(v));
  A z; z = (v = *pw); printf("t_A_local_deref chain %d\n", sumA(z));
  printf("t_A_local_deref arg %d\n", sumA(v = *pw));
  printf("t_A_local_deref member %d\n", (v = *pw).m[1]); }
static void t_A_global_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gA = w); printf("t_A_global_local init %d %d\n", sumA(y), sumA(gA));
  A z; z = (gA = w); printf("t_A_global_local chain %d\n", sumA(z));
  printf("t_A_global_local arg %d\n", sumA(gA = w));
  printf("t_A_global_local member %d\n", (gA = w).m[1]); }
static void t_A_global_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gA = mkA(20)); printf("t_A_global_call init %d %d\n", sumA(y), sumA(gA));
  A z; z = (gA = mkA(20)); printf("t_A_global_call chain %d\n", sumA(z));
  printf("t_A_global_call arg %d\n", sumA(gA = mkA(20)));
  printf("t_A_global_call member %d\n", (gA = mkA(20)).m[1]); }
static void t_A_global_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gA = (A){ {7,8} }); printf("t_A_global_lit init %d %d\n", sumA(y), sumA(gA));
  A z; z = (gA = (A){ {7,8} }); printf("t_A_global_lit chain %d\n", sumA(z));
  printf("t_A_global_lit arg %d\n", sumA(gA = (A){ {7,8} }));
  printf("t_A_global_lit member %d\n", (gA = (A){ {7,8} }).m[1]); }
static void t_A_global_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gA = grA); printf("t_A_global_glob init %d %d\n", sumA(y), sumA(gA));
  A z; z = (gA = grA); printf("t_A_global_glob chain %d\n", sumA(z));
  printf("t_A_global_glob arg %d\n", sumA(gA = grA));
  printf("t_A_global_glob member %d\n", (gA = grA).m[1]); }
static void t_A_global_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gA = *pw); printf("t_A_global_deref init %d %d\n", sumA(y), sumA(gA));
  A z; z = (gA = *pw); printf("t_A_global_deref chain %d\n", sumA(z));
  printf("t_A_global_deref arg %d\n", sumA(gA = *pw));
  printf("t_A_global_deref member %d\n", (gA = *pw).m[1]); }
static void t_A_member_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (box.s = w); printf("t_A_member_local init %d %d\n", sumA(y), sumA(box.s));
  A z; z = (box.s = w); printf("t_A_member_local chain %d\n", sumA(z));
  printf("t_A_member_local arg %d\n", sumA(box.s = w));
  printf("t_A_member_local member %d\n", (box.s = w).m[1]); }
static void t_A_member_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (box.s = mkA(20)); printf("t_A_member_call init %d %d\n", sumA(y), sumA(box.s));
  A z; z = (box.s = mkA(20)); printf("t_A_member_call chain %d\n", sumA(z));
  printf("t_A_member_call arg %d\n", sumA(box.s = mkA(20)));
  printf("t_A_member_call member %d\n", (box.s = mkA(20)).m[1]); }
static void t_A_member_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (box.s = (A){ {7,8} }); printf("t_A_member_lit init %d %d\n", sumA(y), sumA(box.s));
  A z; z = (box.s = (A){ {7,8} }); printf("t_A_member_lit chain %d\n", sumA(z));
  printf("t_A_member_lit arg %d\n", sumA(box.s = (A){ {7,8} }));
  printf("t_A_member_lit member %d\n", (box.s = (A){ {7,8} }).m[1]); }
static void t_A_member_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (box.s = grA); printf("t_A_member_glob init %d %d\n", sumA(y), sumA(box.s));
  A z; z = (box.s = grA); printf("t_A_member_glob chain %d\n", sumA(z));
  printf("t_A_member_glob arg %d\n", sumA(box.s = grA));
  printf("t_A_member_glob member %d\n", (box.s = grA).m[1]); }
static void t_A_member_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (box.s = *pw); printf("t_A_member_deref init %d %d\n", sumA(y), sumA(box.s));
  A z; z = (box.s = *pw); printf("t_A_member_deref chain %d\n", sumA(z));
  printf("t_A_member_deref arg %d\n", sumA(box.s = *pw));
  printf("t_A_member_deref member %d\n", (box.s = *pw).m[1]); }
static void t_A_ptr_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = ((*p) = w); printf("t_A_ptr_local init %d %d\n", sumA(y), sumA((*p)));
  A z; z = ((*p) = w); printf("t_A_ptr_local chain %d\n", sumA(z));
  printf("t_A_ptr_local arg %d\n", sumA((*p) = w));
  printf("t_A_ptr_local member %d\n", ((*p) = w).m[1]); }
static void t_A_ptr_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = ((*p) = mkA(20)); printf("t_A_ptr_call init %d %d\n", sumA(y), sumA((*p)));
  A z; z = ((*p) = mkA(20)); printf("t_A_ptr_call chain %d\n", sumA(z));
  printf("t_A_ptr_call arg %d\n", sumA((*p) = mkA(20)));
  printf("t_A_ptr_call member %d\n", ((*p) = mkA(20)).m[1]); }
static void t_A_ptr_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = ((*p) = (A){ {7,8} }); printf("t_A_ptr_lit init %d %d\n", sumA(y), sumA((*p)));
  A z; z = ((*p) = (A){ {7,8} }); printf("t_A_ptr_lit chain %d\n", sumA(z));
  printf("t_A_ptr_lit arg %d\n", sumA((*p) = (A){ {7,8} }));
  printf("t_A_ptr_lit member %d\n", ((*p) = (A){ {7,8} }).m[1]); }
static void t_A_ptr_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = ((*p) = grA); printf("t_A_ptr_glob init %d %d\n", sumA(y), sumA((*p)));
  A z; z = ((*p) = grA); printf("t_A_ptr_glob chain %d\n", sumA(z));
  printf("t_A_ptr_glob arg %d\n", sumA((*p) = grA));
  printf("t_A_ptr_glob member %d\n", ((*p) = grA).m[1]); }
static void t_A_ptr_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = ((*p) = *pw); printf("t_A_ptr_deref init %d %d\n", sumA(y), sumA((*p)));
  A z; z = ((*p) = *pw); printf("t_A_ptr_deref chain %d\n", sumA(z));
  printf("t_A_ptr_deref arg %d\n", sumA((*p) = *pw));
  printf("t_A_ptr_deref member %d\n", ((*p) = *pw).m[1]); }
static void t_A_arrow_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (bp->s = w); printf("t_A_arrow_local init %d %d\n", sumA(y), sumA(bp->s));
  A z; z = (bp->s = w); printf("t_A_arrow_local chain %d\n", sumA(z));
  printf("t_A_arrow_local arg %d\n", sumA(bp->s = w));
  printf("t_A_arrow_local member %d\n", (bp->s = w).m[1]); }
static void t_A_arrow_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (bp->s = mkA(20)); printf("t_A_arrow_call init %d %d\n", sumA(y), sumA(bp->s));
  A z; z = (bp->s = mkA(20)); printf("t_A_arrow_call chain %d\n", sumA(z));
  printf("t_A_arrow_call arg %d\n", sumA(bp->s = mkA(20)));
  printf("t_A_arrow_call member %d\n", (bp->s = mkA(20)).m[1]); }
static void t_A_arrow_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (bp->s = (A){ {7,8} }); printf("t_A_arrow_lit init %d %d\n", sumA(y), sumA(bp->s));
  A z; z = (bp->s = (A){ {7,8} }); printf("t_A_arrow_lit chain %d\n", sumA(z));
  printf("t_A_arrow_lit arg %d\n", sumA(bp->s = (A){ {7,8} }));
  printf("t_A_arrow_lit member %d\n", (bp->s = (A){ {7,8} }).m[1]); }
static void t_A_arrow_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (bp->s = grA); printf("t_A_arrow_glob init %d %d\n", sumA(y), sumA(bp->s));
  A z; z = (bp->s = grA); printf("t_A_arrow_glob chain %d\n", sumA(z));
  printf("t_A_arrow_glob arg %d\n", sumA(bp->s = grA));
  printf("t_A_arrow_glob member %d\n", (bp->s = grA).m[1]); }
static void t_A_arrow_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (bp->s = *pw); printf("t_A_arrow_deref init %d %d\n", sumA(y), sumA(bp->s));
  A z; z = (bp->s = *pw); printf("t_A_arrow_deref chain %d\n", sumA(z));
  printf("t_A_arrow_deref arg %d\n", sumA(bp->s = *pw));
  printf("t_A_arrow_deref member %d\n", (bp->s = *pw).m[1]); }
static void t_A_index_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (arr[k] = w); printf("t_A_index_local init %d %d\n", sumA(y), sumA(arr[k]));
  A z; z = (arr[k] = w); printf("t_A_index_local chain %d\n", sumA(z));
  printf("t_A_index_local arg %d\n", sumA(arr[k] = w));
  printf("t_A_index_local member %d\n", (arr[k] = w).m[1]); }
static void t_A_index_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (arr[k] = mkA(20)); printf("t_A_index_call init %d %d\n", sumA(y), sumA(arr[k]));
  A z; z = (arr[k] = mkA(20)); printf("t_A_index_call chain %d\n", sumA(z));
  printf("t_A_index_call arg %d\n", sumA(arr[k] = mkA(20)));
  printf("t_A_index_call member %d\n", (arr[k] = mkA(20)).m[1]); }
static void t_A_index_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (arr[k] = (A){ {7,8} }); printf("t_A_index_lit init %d %d\n", sumA(y), sumA(arr[k]));
  A z; z = (arr[k] = (A){ {7,8} }); printf("t_A_index_lit chain %d\n", sumA(z));
  printf("t_A_index_lit arg %d\n", sumA(arr[k] = (A){ {7,8} }));
  printf("t_A_index_lit member %d\n", (arr[k] = (A){ {7,8} }).m[1]); }
static void t_A_index_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (arr[k] = grA); printf("t_A_index_glob init %d %d\n", sumA(y), sumA(arr[k]));
  A z; z = (arr[k] = grA); printf("t_A_index_glob chain %d\n", sumA(z));
  printf("t_A_index_glob arg %d\n", sumA(arr[k] = grA));
  printf("t_A_index_glob member %d\n", (arr[k] = grA).m[1]); }
static void t_A_index_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (arr[k] = *pw); printf("t_A_index_deref init %d %d\n", sumA(y), sumA(arr[k]));
  A z; z = (arr[k] = *pw); printf("t_A_index_deref chain %d\n", sumA(z));
  printf("t_A_index_deref arg %d\n", sumA(arr[k] = *pw));
  printf("t_A_index_deref member %d\n", (arr[k] = *pw).m[1]); }
static void t_A_garr_local(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gaA[k] = w); printf("t_A_garr_local init %d %d\n", sumA(y), sumA(gaA[k]));
  A z; z = (gaA[k] = w); printf("t_A_garr_local chain %d\n", sumA(z));
  printf("t_A_garr_local arg %d\n", sumA(gaA[k] = w));
  printf("t_A_garr_local member %d\n", (gaA[k] = w).m[1]); }
static void t_A_garr_call(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gaA[k] = mkA(20)); printf("t_A_garr_call init %d %d\n", sumA(y), sumA(gaA[k]));
  A z; z = (gaA[k] = mkA(20)); printf("t_A_garr_call chain %d\n", sumA(z));
  printf("t_A_garr_call arg %d\n", sumA(gaA[k] = mkA(20)));
  printf("t_A_garr_call member %d\n", (gaA[k] = mkA(20)).m[1]); }
static void t_A_garr_lit(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gaA[k] = (A){ {7,8} }); printf("t_A_garr_lit init %d %d\n", sumA(y), sumA(gaA[k]));
  A z; z = (gaA[k] = (A){ {7,8} }); printf("t_A_garr_lit chain %d\n", sumA(z));
  printf("t_A_garr_lit arg %d\n", sumA(gaA[k] = (A){ {7,8} }));
  printf("t_A_garr_lit member %d\n", (gaA[k] = (A){ {7,8} }).m[1]); }
static void t_A_garr_glob(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gaA[k] = grA); printf("t_A_garr_glob init %d %d\n", sumA(y), sumA(gaA[k]));
  A z; z = (gaA[k] = grA); printf("t_A_garr_glob chain %d\n", sumA(z));
  printf("t_A_garr_glob arg %d\n", sumA(gaA[k] = grA));
  printf("t_A_garr_glob member %d\n", (gaA[k] = grA).m[1]); }
static void t_A_garr_deref(void){ A w=mkA(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; A s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grA=mkA(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  A y = (gaA[k] = *pw); printf("t_A_garr_deref init %d %d\n", sumA(y), sumA(gaA[k]));
  A z; z = (gaA[k] = *pw); printf("t_A_garr_deref chain %d\n", sumA(z));
  printf("t_A_garr_deref arg %d\n", sumA(gaA[k] = *pw));
  printf("t_A_garr_deref member %d\n", (gaA[k] = *pw).m[1]); }
static void t_B_local_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (v = w); printf("t_B_local_local init %d %d\n", sumB(y), sumB(v));
  B z; z = (v = w); printf("t_B_local_local chain %d\n", sumB(z));
  printf("t_B_local_local arg %d\n", sumB(v = w));
  printf("t_B_local_local member %d\n", (v = w).m[1]); }
static void t_B_local_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (v = mkB(20)); printf("t_B_local_call init %d %d\n", sumB(y), sumB(v));
  B z; z = (v = mkB(20)); printf("t_B_local_call chain %d\n", sumB(z));
  printf("t_B_local_call arg %d\n", sumB(v = mkB(20)));
  printf("t_B_local_call member %d\n", (v = mkB(20)).m[1]); }
static void t_B_local_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (v = (B){ {7,8} }); printf("t_B_local_lit init %d %d\n", sumB(y), sumB(v));
  B z; z = (v = (B){ {7,8} }); printf("t_B_local_lit chain %d\n", sumB(z));
  printf("t_B_local_lit arg %d\n", sumB(v = (B){ {7,8} }));
  printf("t_B_local_lit member %d\n", (v = (B){ {7,8} }).m[1]); }
static void t_B_local_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (v = grB); printf("t_B_local_glob init %d %d\n", sumB(y), sumB(v));
  B z; z = (v = grB); printf("t_B_local_glob chain %d\n", sumB(z));
  printf("t_B_local_glob arg %d\n", sumB(v = grB));
  printf("t_B_local_glob member %d\n", (v = grB).m[1]); }
static void t_B_local_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (v = *pw); printf("t_B_local_deref init %d %d\n", sumB(y), sumB(v));
  B z; z = (v = *pw); printf("t_B_local_deref chain %d\n", sumB(z));
  printf("t_B_local_deref arg %d\n", sumB(v = *pw));
  printf("t_B_local_deref member %d\n", (v = *pw).m[1]); }
static void t_B_global_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gB = w); printf("t_B_global_local init %d %d\n", sumB(y), sumB(gB));
  B z; z = (gB = w); printf("t_B_global_local chain %d\n", sumB(z));
  printf("t_B_global_local arg %d\n", sumB(gB = w));
  printf("t_B_global_local member %d\n", (gB = w).m[1]); }
static void t_B_global_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gB = mkB(20)); printf("t_B_global_call init %d %d\n", sumB(y), sumB(gB));
  B z; z = (gB = mkB(20)); printf("t_B_global_call chain %d\n", sumB(z));
  printf("t_B_global_call arg %d\n", sumB(gB = mkB(20)));
  printf("t_B_global_call member %d\n", (gB = mkB(20)).m[1]); }
static void t_B_global_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gB = (B){ {7,8} }); printf("t_B_global_lit init %d %d\n", sumB(y), sumB(gB));
  B z; z = (gB = (B){ {7,8} }); printf("t_B_global_lit chain %d\n", sumB(z));
  printf("t_B_global_lit arg %d\n", sumB(gB = (B){ {7,8} }));
  printf("t_B_global_lit member %d\n", (gB = (B){ {7,8} }).m[1]); }
static void t_B_global_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gB = grB); printf("t_B_global_glob init %d %d\n", sumB(y), sumB(gB));
  B z; z = (gB = grB); printf("t_B_global_glob chain %d\n", sumB(z));
  printf("t_B_global_glob arg %d\n", sumB(gB = grB));
  printf("t_B_global_glob member %d\n", (gB = grB).m[1]); }
static void t_B_global_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gB = *pw); printf("t_B_global_deref init %d %d\n", sumB(y), sumB(gB));
  B z; z = (gB = *pw); printf("t_B_global_deref chain %d\n", sumB(z));
  printf("t_B_global_deref arg %d\n", sumB(gB = *pw));
  printf("t_B_global_deref member %d\n", (gB = *pw).m[1]); }
static void t_B_member_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (box.s = w); printf("t_B_member_local init %d %d\n", sumB(y), sumB(box.s));
  B z; z = (box.s = w); printf("t_B_member_local chain %d\n", sumB(z));
  printf("t_B_member_local arg %d\n", sumB(box.s = w));
  printf("t_B_member_local member %d\n", (box.s = w).m[1]); }
static void t_B_member_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (box.s = mkB(20)); printf("t_B_member_call init %d %d\n", sumB(y), sumB(box.s));
  B z; z = (box.s = mkB(20)); printf("t_B_member_call chain %d\n", sumB(z));
  printf("t_B_member_call arg %d\n", sumB(box.s = mkB(20)));
  printf("t_B_member_call member %d\n", (box.s = mkB(20)).m[1]); }
static void t_B_member_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (box.s = (B){ {7,8} }); printf("t_B_member_lit init %d %d\n", sumB(y), sumB(box.s));
  B z; z = (box.s = (B){ {7,8} }); printf("t_B_member_lit chain %d\n", sumB(z));
  printf("t_B_member_lit arg %d\n", sumB(box.s = (B){ {7,8} }));
  printf("t_B_member_lit member %d\n", (box.s = (B){ {7,8} }).m[1]); }
static void t_B_member_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (box.s = grB); printf("t_B_member_glob init %d %d\n", sumB(y), sumB(box.s));
  B z; z = (box.s = grB); printf("t_B_member_glob chain %d\n", sumB(z));
  printf("t_B_member_glob arg %d\n", sumB(box.s = grB));
  printf("t_B_member_glob member %d\n", (box.s = grB).m[1]); }
static void t_B_member_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (box.s = *pw); printf("t_B_member_deref init %d %d\n", sumB(y), sumB(box.s));
  B z; z = (box.s = *pw); printf("t_B_member_deref chain %d\n", sumB(z));
  printf("t_B_member_deref arg %d\n", sumB(box.s = *pw));
  printf("t_B_member_deref member %d\n", (box.s = *pw).m[1]); }
static void t_B_ptr_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = ((*p) = w); printf("t_B_ptr_local init %d %d\n", sumB(y), sumB((*p)));
  B z; z = ((*p) = w); printf("t_B_ptr_local chain %d\n", sumB(z));
  printf("t_B_ptr_local arg %d\n", sumB((*p) = w));
  printf("t_B_ptr_local member %d\n", ((*p) = w).m[1]); }
static void t_B_ptr_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = ((*p) = mkB(20)); printf("t_B_ptr_call init %d %d\n", sumB(y), sumB((*p)));
  B z; z = ((*p) = mkB(20)); printf("t_B_ptr_call chain %d\n", sumB(z));
  printf("t_B_ptr_call arg %d\n", sumB((*p) = mkB(20)));
  printf("t_B_ptr_call member %d\n", ((*p) = mkB(20)).m[1]); }
static void t_B_ptr_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = ((*p) = (B){ {7,8} }); printf("t_B_ptr_lit init %d %d\n", sumB(y), sumB((*p)));
  B z; z = ((*p) = (B){ {7,8} }); printf("t_B_ptr_lit chain %d\n", sumB(z));
  printf("t_B_ptr_lit arg %d\n", sumB((*p) = (B){ {7,8} }));
  printf("t_B_ptr_lit member %d\n", ((*p) = (B){ {7,8} }).m[1]); }
static void t_B_ptr_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = ((*p) = grB); printf("t_B_ptr_glob init %d %d\n", sumB(y), sumB((*p)));
  B z; z = ((*p) = grB); printf("t_B_ptr_glob chain %d\n", sumB(z));
  printf("t_B_ptr_glob arg %d\n", sumB((*p) = grB));
  printf("t_B_ptr_glob member %d\n", ((*p) = grB).m[1]); }
static void t_B_ptr_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = ((*p) = *pw); printf("t_B_ptr_deref init %d %d\n", sumB(y), sumB((*p)));
  B z; z = ((*p) = *pw); printf("t_B_ptr_deref chain %d\n", sumB(z));
  printf("t_B_ptr_deref arg %d\n", sumB((*p) = *pw));
  printf("t_B_ptr_deref member %d\n", ((*p) = *pw).m[1]); }
static void t_B_arrow_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (bp->s = w); printf("t_B_arrow_local init %d %d\n", sumB(y), sumB(bp->s));
  B z; z = (bp->s = w); printf("t_B_arrow_local chain %d\n", sumB(z));
  printf("t_B_arrow_local arg %d\n", sumB(bp->s = w));
  printf("t_B_arrow_local member %d\n", (bp->s = w).m[1]); }
static void t_B_arrow_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (bp->s = mkB(20)); printf("t_B_arrow_call init %d %d\n", sumB(y), sumB(bp->s));
  B z; z = (bp->s = mkB(20)); printf("t_B_arrow_call chain %d\n", sumB(z));
  printf("t_B_arrow_call arg %d\n", sumB(bp->s = mkB(20)));
  printf("t_B_arrow_call member %d\n", (bp->s = mkB(20)).m[1]); }
static void t_B_arrow_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (bp->s = (B){ {7,8} }); printf("t_B_arrow_lit init %d %d\n", sumB(y), sumB(bp->s));
  B z; z = (bp->s = (B){ {7,8} }); printf("t_B_arrow_lit chain %d\n", sumB(z));
  printf("t_B_arrow_lit arg %d\n", sumB(bp->s = (B){ {7,8} }));
  printf("t_B_arrow_lit member %d\n", (bp->s = (B){ {7,8} }).m[1]); }
static void t_B_arrow_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (bp->s = grB); printf("t_B_arrow_glob init %d %d\n", sumB(y), sumB(bp->s));
  B z; z = (bp->s = grB); printf("t_B_arrow_glob chain %d\n", sumB(z));
  printf("t_B_arrow_glob arg %d\n", sumB(bp->s = grB));
  printf("t_B_arrow_glob member %d\n", (bp->s = grB).m[1]); }
static void t_B_arrow_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (bp->s = *pw); printf("t_B_arrow_deref init %d %d\n", sumB(y), sumB(bp->s));
  B z; z = (bp->s = *pw); printf("t_B_arrow_deref chain %d\n", sumB(z));
  printf("t_B_arrow_deref arg %d\n", sumB(bp->s = *pw));
  printf("t_B_arrow_deref member %d\n", (bp->s = *pw).m[1]); }
static void t_B_index_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (arr[k] = w); printf("t_B_index_local init %d %d\n", sumB(y), sumB(arr[k]));
  B z; z = (arr[k] = w); printf("t_B_index_local chain %d\n", sumB(z));
  printf("t_B_index_local arg %d\n", sumB(arr[k] = w));
  printf("t_B_index_local member %d\n", (arr[k] = w).m[1]); }
static void t_B_index_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (arr[k] = mkB(20)); printf("t_B_index_call init %d %d\n", sumB(y), sumB(arr[k]));
  B z; z = (arr[k] = mkB(20)); printf("t_B_index_call chain %d\n", sumB(z));
  printf("t_B_index_call arg %d\n", sumB(arr[k] = mkB(20)));
  printf("t_B_index_call member %d\n", (arr[k] = mkB(20)).m[1]); }
static void t_B_index_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (arr[k] = (B){ {7,8} }); printf("t_B_index_lit init %d %d\n", sumB(y), sumB(arr[k]));
  B z; z = (arr[k] = (B){ {7,8} }); printf("t_B_index_lit chain %d\n", sumB(z));
  printf("t_B_index_lit arg %d\n", sumB(arr[k] = (B){ {7,8} }));
  printf("t_B_index_lit member %d\n", (arr[k] = (B){ {7,8} }).m[1]); }
static void t_B_index_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (arr[k] = grB); printf("t_B_index_glob init %d %d\n", sumB(y), sumB(arr[k]));
  B z; z = (arr[k] = grB); printf("t_B_index_glob chain %d\n", sumB(z));
  printf("t_B_index_glob arg %d\n", sumB(arr[k] = grB));
  printf("t_B_index_glob member %d\n", (arr[k] = grB).m[1]); }
static void t_B_index_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (arr[k] = *pw); printf("t_B_index_deref init %d %d\n", sumB(y), sumB(arr[k]));
  B z; z = (arr[k] = *pw); printf("t_B_index_deref chain %d\n", sumB(z));
  printf("t_B_index_deref arg %d\n", sumB(arr[k] = *pw));
  printf("t_B_index_deref member %d\n", (arr[k] = *pw).m[1]); }
static void t_B_garr_local(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gaB[k] = w); printf("t_B_garr_local init %d %d\n", sumB(y), sumB(gaB[k]));
  B z; z = (gaB[k] = w); printf("t_B_garr_local chain %d\n", sumB(z));
  printf("t_B_garr_local arg %d\n", sumB(gaB[k] = w));
  printf("t_B_garr_local member %d\n", (gaB[k] = w).m[1]); }
static void t_B_garr_call(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gaB[k] = mkB(20)); printf("t_B_garr_call init %d %d\n", sumB(y), sumB(gaB[k]));
  B z; z = (gaB[k] = mkB(20)); printf("t_B_garr_call chain %d\n", sumB(z));
  printf("t_B_garr_call arg %d\n", sumB(gaB[k] = mkB(20)));
  printf("t_B_garr_call member %d\n", (gaB[k] = mkB(20)).m[1]); }
static void t_B_garr_lit(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gaB[k] = (B){ {7,8} }); printf("t_B_garr_lit init %d %d\n", sumB(y), sumB(gaB[k]));
  B z; z = (gaB[k] = (B){ {7,8} }); printf("t_B_garr_lit chain %d\n", sumB(z));
  printf("t_B_garr_lit arg %d\n", sumB(gaB[k] = (B){ {7,8} }));
  printf("t_B_garr_lit member %d\n", (gaB[k] = (B){ {7,8} }).m[1]); }
static void t_B_garr_glob(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gaB[k] = grB); printf("t_B_garr_glob init %d %d\n", sumB(y), sumB(gaB[k]));
  B z; z = (gaB[k] = grB); printf("t_B_garr_glob chain %d\n", sumB(z));
  printf("t_B_garr_glob arg %d\n", sumB(gaB[k] = grB));
  printf("t_B_garr_glob member %d\n", (gaB[k] = grB).m[1]); }
static void t_B_garr_deref(void){ B w=mkB(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; B s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grB=mkB(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  B y = (gaB[k] = *pw); printf("t_B_garr_deref init %d %d\n", sumB(y), sumB(gaB[k]));
  B z; z = (gaB[k] = *pw); printf("t_B_garr_deref chain %d\n", sumB(z));
  printf("t_B_garr_deref arg %d\n", sumB(gaB[k] = *pw));
  printf("t_B_garr_deref member %d\n", (gaB[k] = *pw).m[1]); }
static void t_C_local_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (v = w); printf("t_C_local_local init %d %d\n", sumC(y), sumC(v));
  C z; z = (v = w); printf("t_C_local_local chain %d\n", sumC(z));
  printf("t_C_local_local arg %d\n", sumC(v = w));
  printf("t_C_local_local member %d\n", (v = w).m[1]); }
static void t_C_local_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (v = mkC(20)); printf("t_C_local_call init %d %d\n", sumC(y), sumC(v));
  C z; z = (v = mkC(20)); printf("t_C_local_call chain %d\n", sumC(z));
  printf("t_C_local_call arg %d\n", sumC(v = mkC(20)));
  printf("t_C_local_call member %d\n", (v = mkC(20)).m[1]); }
static void t_C_local_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (v = (C){ {7,8} }); printf("t_C_local_lit init %d %d\n", sumC(y), sumC(v));
  C z; z = (v = (C){ {7,8} }); printf("t_C_local_lit chain %d\n", sumC(z));
  printf("t_C_local_lit arg %d\n", sumC(v = (C){ {7,8} }));
  printf("t_C_local_lit member %d\n", (v = (C){ {7,8} }).m[1]); }
static void t_C_local_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (v = grC); printf("t_C_local_glob init %d %d\n", sumC(y), sumC(v));
  C z; z = (v = grC); printf("t_C_local_glob chain %d\n", sumC(z));
  printf("t_C_local_glob arg %d\n", sumC(v = grC));
  printf("t_C_local_glob member %d\n", (v = grC).m[1]); }
static void t_C_local_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (v = *pw); printf("t_C_local_deref init %d %d\n", sumC(y), sumC(v));
  C z; z = (v = *pw); printf("t_C_local_deref chain %d\n", sumC(z));
  printf("t_C_local_deref arg %d\n", sumC(v = *pw));
  printf("t_C_local_deref member %d\n", (v = *pw).m[1]); }
static void t_C_global_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gC = w); printf("t_C_global_local init %d %d\n", sumC(y), sumC(gC));
  C z; z = (gC = w); printf("t_C_global_local chain %d\n", sumC(z));
  printf("t_C_global_local arg %d\n", sumC(gC = w));
  printf("t_C_global_local member %d\n", (gC = w).m[1]); }
static void t_C_global_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gC = mkC(20)); printf("t_C_global_call init %d %d\n", sumC(y), sumC(gC));
  C z; z = (gC = mkC(20)); printf("t_C_global_call chain %d\n", sumC(z));
  printf("t_C_global_call arg %d\n", sumC(gC = mkC(20)));
  printf("t_C_global_call member %d\n", (gC = mkC(20)).m[1]); }
static void t_C_global_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gC = (C){ {7,8} }); printf("t_C_global_lit init %d %d\n", sumC(y), sumC(gC));
  C z; z = (gC = (C){ {7,8} }); printf("t_C_global_lit chain %d\n", sumC(z));
  printf("t_C_global_lit arg %d\n", sumC(gC = (C){ {7,8} }));
  printf("t_C_global_lit member %d\n", (gC = (C){ {7,8} }).m[1]); }
static void t_C_global_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gC = grC); printf("t_C_global_glob init %d %d\n", sumC(y), sumC(gC));
  C z; z = (gC = grC); printf("t_C_global_glob chain %d\n", sumC(z));
  printf("t_C_global_glob arg %d\n", sumC(gC = grC));
  printf("t_C_global_glob member %d\n", (gC = grC).m[1]); }
static void t_C_global_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gC = *pw); printf("t_C_global_deref init %d %d\n", sumC(y), sumC(gC));
  C z; z = (gC = *pw); printf("t_C_global_deref chain %d\n", sumC(z));
  printf("t_C_global_deref arg %d\n", sumC(gC = *pw));
  printf("t_C_global_deref member %d\n", (gC = *pw).m[1]); }
static void t_C_member_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (box.s = w); printf("t_C_member_local init %d %d\n", sumC(y), sumC(box.s));
  C z; z = (box.s = w); printf("t_C_member_local chain %d\n", sumC(z));
  printf("t_C_member_local arg %d\n", sumC(box.s = w));
  printf("t_C_member_local member %d\n", (box.s = w).m[1]); }
static void t_C_member_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (box.s = mkC(20)); printf("t_C_member_call init %d %d\n", sumC(y), sumC(box.s));
  C z; z = (box.s = mkC(20)); printf("t_C_member_call chain %d\n", sumC(z));
  printf("t_C_member_call arg %d\n", sumC(box.s = mkC(20)));
  printf("t_C_member_call member %d\n", (box.s = mkC(20)).m[1]); }
static void t_C_member_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (box.s = (C){ {7,8} }); printf("t_C_member_lit init %d %d\n", sumC(y), sumC(box.s));
  C z; z = (box.s = (C){ {7,8} }); printf("t_C_member_lit chain %d\n", sumC(z));
  printf("t_C_member_lit arg %d\n", sumC(box.s = (C){ {7,8} }));
  printf("t_C_member_lit member %d\n", (box.s = (C){ {7,8} }).m[1]); }
static void t_C_member_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (box.s = grC); printf("t_C_member_glob init %d %d\n", sumC(y), sumC(box.s));
  C z; z = (box.s = grC); printf("t_C_member_glob chain %d\n", sumC(z));
  printf("t_C_member_glob arg %d\n", sumC(box.s = grC));
  printf("t_C_member_glob member %d\n", (box.s = grC).m[1]); }
static void t_C_member_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (box.s = *pw); printf("t_C_member_deref init %d %d\n", sumC(y), sumC(box.s));
  C z; z = (box.s = *pw); printf("t_C_member_deref chain %d\n", sumC(z));
  printf("t_C_member_deref arg %d\n", sumC(box.s = *pw));
  printf("t_C_member_deref member %d\n", (box.s = *pw).m[1]); }
static void t_C_ptr_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = ((*p) = w); printf("t_C_ptr_local init %d %d\n", sumC(y), sumC((*p)));
  C z; z = ((*p) = w); printf("t_C_ptr_local chain %d\n", sumC(z));
  printf("t_C_ptr_local arg %d\n", sumC((*p) = w));
  printf("t_C_ptr_local member %d\n", ((*p) = w).m[1]); }
static void t_C_ptr_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = ((*p) = mkC(20)); printf("t_C_ptr_call init %d %d\n", sumC(y), sumC((*p)));
  C z; z = ((*p) = mkC(20)); printf("t_C_ptr_call chain %d\n", sumC(z));
  printf("t_C_ptr_call arg %d\n", sumC((*p) = mkC(20)));
  printf("t_C_ptr_call member %d\n", ((*p) = mkC(20)).m[1]); }
static void t_C_ptr_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = ((*p) = (C){ {7,8} }); printf("t_C_ptr_lit init %d %d\n", sumC(y), sumC((*p)));
  C z; z = ((*p) = (C){ {7,8} }); printf("t_C_ptr_lit chain %d\n", sumC(z));
  printf("t_C_ptr_lit arg %d\n", sumC((*p) = (C){ {7,8} }));
  printf("t_C_ptr_lit member %d\n", ((*p) = (C){ {7,8} }).m[1]); }
static void t_C_ptr_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = ((*p) = grC); printf("t_C_ptr_glob init %d %d\n", sumC(y), sumC((*p)));
  C z; z = ((*p) = grC); printf("t_C_ptr_glob chain %d\n", sumC(z));
  printf("t_C_ptr_glob arg %d\n", sumC((*p) = grC));
  printf("t_C_ptr_glob member %d\n", ((*p) = grC).m[1]); }
static void t_C_ptr_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = ((*p) = *pw); printf("t_C_ptr_deref init %d %d\n", sumC(y), sumC((*p)));
  C z; z = ((*p) = *pw); printf("t_C_ptr_deref chain %d\n", sumC(z));
  printf("t_C_ptr_deref arg %d\n", sumC((*p) = *pw));
  printf("t_C_ptr_deref member %d\n", ((*p) = *pw).m[1]); }
static void t_C_arrow_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (bp->s = w); printf("t_C_arrow_local init %d %d\n", sumC(y), sumC(bp->s));
  C z; z = (bp->s = w); printf("t_C_arrow_local chain %d\n", sumC(z));
  printf("t_C_arrow_local arg %d\n", sumC(bp->s = w));
  printf("t_C_arrow_local member %d\n", (bp->s = w).m[1]); }
static void t_C_arrow_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (bp->s = mkC(20)); printf("t_C_arrow_call init %d %d\n", sumC(y), sumC(bp->s));
  C z; z = (bp->s = mkC(20)); printf("t_C_arrow_call chain %d\n", sumC(z));
  printf("t_C_arrow_call arg %d\n", sumC(bp->s = mkC(20)));
  printf("t_C_arrow_call member %d\n", (bp->s = mkC(20)).m[1]); }
static void t_C_arrow_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (bp->s = (C){ {7,8} }); printf("t_C_arrow_lit init %d %d\n", sumC(y), sumC(bp->s));
  C z; z = (bp->s = (C){ {7,8} }); printf("t_C_arrow_lit chain %d\n", sumC(z));
  printf("t_C_arrow_lit arg %d\n", sumC(bp->s = (C){ {7,8} }));
  printf("t_C_arrow_lit member %d\n", (bp->s = (C){ {7,8} }).m[1]); }
static void t_C_arrow_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (bp->s = grC); printf("t_C_arrow_glob init %d %d\n", sumC(y), sumC(bp->s));
  C z; z = (bp->s = grC); printf("t_C_arrow_glob chain %d\n", sumC(z));
  printf("t_C_arrow_glob arg %d\n", sumC(bp->s = grC));
  printf("t_C_arrow_glob member %d\n", (bp->s = grC).m[1]); }
static void t_C_arrow_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (bp->s = *pw); printf("t_C_arrow_deref init %d %d\n", sumC(y), sumC(bp->s));
  C z; z = (bp->s = *pw); printf("t_C_arrow_deref chain %d\n", sumC(z));
  printf("t_C_arrow_deref arg %d\n", sumC(bp->s = *pw));
  printf("t_C_arrow_deref member %d\n", (bp->s = *pw).m[1]); }
static void t_C_index_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (arr[k] = w); printf("t_C_index_local init %d %d\n", sumC(y), sumC(arr[k]));
  C z; z = (arr[k] = w); printf("t_C_index_local chain %d\n", sumC(z));
  printf("t_C_index_local arg %d\n", sumC(arr[k] = w));
  printf("t_C_index_local member %d\n", (arr[k] = w).m[1]); }
static void t_C_index_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (arr[k] = mkC(20)); printf("t_C_index_call init %d %d\n", sumC(y), sumC(arr[k]));
  C z; z = (arr[k] = mkC(20)); printf("t_C_index_call chain %d\n", sumC(z));
  printf("t_C_index_call arg %d\n", sumC(arr[k] = mkC(20)));
  printf("t_C_index_call member %d\n", (arr[k] = mkC(20)).m[1]); }
static void t_C_index_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (arr[k] = (C){ {7,8} }); printf("t_C_index_lit init %d %d\n", sumC(y), sumC(arr[k]));
  C z; z = (arr[k] = (C){ {7,8} }); printf("t_C_index_lit chain %d\n", sumC(z));
  printf("t_C_index_lit arg %d\n", sumC(arr[k] = (C){ {7,8} }));
  printf("t_C_index_lit member %d\n", (arr[k] = (C){ {7,8} }).m[1]); }
static void t_C_index_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (arr[k] = grC); printf("t_C_index_glob init %d %d\n", sumC(y), sumC(arr[k]));
  C z; z = (arr[k] = grC); printf("t_C_index_glob chain %d\n", sumC(z));
  printf("t_C_index_glob arg %d\n", sumC(arr[k] = grC));
  printf("t_C_index_glob member %d\n", (arr[k] = grC).m[1]); }
static void t_C_index_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (arr[k] = *pw); printf("t_C_index_deref init %d %d\n", sumC(y), sumC(arr[k]));
  C z; z = (arr[k] = *pw); printf("t_C_index_deref chain %d\n", sumC(z));
  printf("t_C_index_deref arg %d\n", sumC(arr[k] = *pw));
  printf("t_C_index_deref member %d\n", (arr[k] = *pw).m[1]); }
static void t_C_garr_local(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gaC[k] = w); printf("t_C_garr_local init %d %d\n", sumC(y), sumC(gaC[k]));
  C z; z = (gaC[k] = w); printf("t_C_garr_local chain %d\n", sumC(z));
  printf("t_C_garr_local arg %d\n", sumC(gaC[k] = w));
  printf("t_C_garr_local member %d\n", (gaC[k] = w).m[1]); }
static void t_C_garr_call(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gaC[k] = mkC(20)); printf("t_C_garr_call init %d %d\n", sumC(y), sumC(gaC[k]));
  C z; z = (gaC[k] = mkC(20)); printf("t_C_garr_call chain %d\n", sumC(z));
  printf("t_C_garr_call arg %d\n", sumC(gaC[k] = mkC(20)));
  printf("t_C_garr_call member %d\n", (gaC[k] = mkC(20)).m[1]); }
static void t_C_garr_lit(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gaC[k] = (C){ {7,8} }); printf("t_C_garr_lit init %d %d\n", sumC(y), sumC(gaC[k]));
  C z; z = (gaC[k] = (C){ {7,8} }); printf("t_C_garr_lit chain %d\n", sumC(z));
  printf("t_C_garr_lit arg %d\n", sumC(gaC[k] = (C){ {7,8} }));
  printf("t_C_garr_lit member %d\n", (gaC[k] = (C){ {7,8} }).m[1]); }
static void t_C_garr_glob(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gaC[k] = grC); printf("t_C_garr_glob init %d %d\n", sumC(y), sumC(gaC[k]));
  C z; z = (gaC[k] = grC); printf("t_C_garr_glob chain %d\n", sumC(z));
  printf("t_C_garr_glob arg %d\n", sumC(gaC[k] = grC));
  printf("t_C_garr_glob member %d\n", (gaC[k] = grC).m[1]); }
static void t_C_garr_deref(void){ C w=mkC(10), v={{0}}, x={{0}}, *p=&x, *pw=&w, arr[3]={{{0}}}; struct { int pad; C s; } box={0,{{0}}}, *bp=&box; volatile int k=1; grC=mkC(30);
  (void)p;(void)pw;(void)arr;(void)bp;(void)v;
  C y = (gaC[k] = *pw); printf("t_C_garr_deref init %d %d\n", sumC(y), sumC(gaC[k]));
  C z; z = (gaC[k] = *pw); printf("t_C_garr_deref chain %d\n", sumC(z));
  printf("t_C_garr_deref arg %d\n", sumC(gaC[k] = *pw));
  printf("t_C_garr_deref member %d\n", (gaC[k] = *pw).m[1]); }
int main(void){t_A_local_local();t_A_local_call();t_A_local_lit();t_A_local_glob();t_A_local_deref();t_A_global_local();t_A_global_call();t_A_global_lit();t_A_global_glob();t_A_global_deref();t_A_member_local();t_A_member_call();t_A_member_lit();t_A_member_glob();t_A_member_deref();t_A_ptr_local();t_A_ptr_call();t_A_ptr_lit();t_A_ptr_glob();t_A_ptr_deref();t_A_arrow_local();t_A_arrow_call();t_A_arrow_lit();t_A_arrow_glob();t_A_arrow_deref();t_A_index_local();t_A_index_call();t_A_index_lit();t_A_index_glob();t_A_index_deref();t_A_garr_local();t_A_garr_call();t_A_garr_lit();t_A_garr_glob();t_A_garr_deref();t_B_local_local();t_B_local_call();t_B_local_lit();t_B_local_glob();t_B_local_deref();t_B_global_local();t_B_global_call();t_B_global_lit();t_B_global_glob();t_B_global_deref();t_B_member_local();t_B_member_call();t_B_member_lit();t_B_member_glob();t_B_member_deref();t_B_ptr_local();t_B_ptr_call();t_B_ptr_lit();t_B_ptr_glob();t_B_ptr_deref();t_B_arrow_local();t_B_arrow_call();t_B_arrow_lit();t_B_arrow_glob();t_B_arrow_deref();t_B_index_local();t_B_index_call();t_B_index_lit();t_B_index_glob();t_B_index_deref();t_B_garr_local();t_B_garr_call();t_B_garr_lit();t_B_garr_glob();t_B_garr_deref();t_C_local_local();t_C_local_call();t_C_local_lit();t_C_local_glob();t_C_local_deref();t_C_global_local();t_C_global_call();t_C_global_lit();t_C_global_glob();t_C_global_deref();t_C_member_local();t_C_member_call();t_C_member_lit();t_C_member_glob();t_C_member_deref();t_C_ptr_local();t_C_ptr_call();t_C_ptr_lit();t_C_ptr_glob();t_C_ptr_deref();t_C_arrow_local();t_C_arrow_call();t_C_arrow_lit();t_C_arrow_glob();t_C_arrow_deref();t_C_index_local();t_C_index_call();t_C_index_lit();t_C_index_glob();t_C_index_deref();t_C_garr_local();t_C_garr_call();t_C_garr_lit();t_C_garr_glob();t_C_garr_deref();return 0;}