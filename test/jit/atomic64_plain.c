/* Plain reads and assignments of 64-bit _Atomic objects (Sprint 1406). */
#include <stdio.h>
#include <pthread.h>
typedef long long ll;
_Atomic ll g = 5; _Atomic double gd = 1.5; _Atomic unsigned long long gu;
struct S { int p; _Atomic ll m; } s; _Atomic ll arr[3];
static ll id(ll v){ return v; }
static ll ret(void){ return g; }
static _Atomic ll flip; static volatile int stop; static int torn;
static void *wr(void *p){ for(int i=0;i<200000;i++){ flip = 0; flip = -1; } stop=1; return p; }
static void *rd(void *p){ while(!stop){ ll v = flip; if(v != 0 && v != -1) torn++; } return p; }
int main(void){
  _Atomic ll loc = 7; _Atomic ll *p = &loc; struct S *sp = &s; int i = 1;
  ll x = g; printf("%lld %lld %lld\n", x, id(g), ret());
  g = 0x123456789LL; printf("%llx\n", (ll)g); printf("%llx\n", (ll)(g = -3)); 
  loc = 9; *p = *p + 1; printf("%lld %lld %lld\n", (ll)loc, (ll)*p, (ll)p[0]);
  s.m = 1LL<<40; sp->m = sp->m + 2; arr[i] = 1LL<<50; arr[2] = arr[1]; printf("%lld %lld %lld %lld\n", (ll)s.m, (ll)sp->m, (ll)arr[i], (ll)*(arr+2));
  if (g) printf("t\n"); if (!g) printf("no\n"); printf("%d %d %d\n", g < 0, g && 1, g == -3);
  g = i; gu = 3u; gd = 2; printf("%lld %llu %.2f\n", (ll)g, (unsigned long long)gu, (double)gd);
  g = 2.9; gd = g; double d = gd; printf("%lld %.2f\n", (ll)g, d);
  ll y = (g = arr[1]); y += g ? g : 0; printf("%lld\n", y);
  switch (g) { default: printf("sw\n"); }
#ifdef __zerocc__
  /* gcc under qemu-user tears its own ldrd/strd, so only zerocc is checked. */
  pthread_t a,b; pthread_create(&a,0,rd,0); pthread_create(&b,0,wr,0); pthread_join(b,0); pthread_join(a,0);
  if (torn) printf("torn %d\n", torn);
#endif
  return 0;
}
