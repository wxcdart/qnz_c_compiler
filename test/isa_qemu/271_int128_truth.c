/* __int128 as a truth value: every form must test all 128 bits, on 64-bit
 * targets (two registers) and on ILP32 (address-form objects). Also ++/--,
 * ?: arms, and the long double addition that the ILP32 bug broke. */
#include <stdio.h>
typedef __int128 s; typedef unsigned __int128 u; struct S{u f; _Bool b;}; u G; s gs; volatile int k1 = 9;
__attribute__((noinline)) _Bool rb(u v){return v;}
__attribute__((noinline)) int tk(_Bool b){return b;}
__attribute__((noinline)) u id(u v){return v;}
__attribute__((noinline)) int f_if(u v,u w){ (void)w; if(v) return 1; return 0; }
__attribute__((noinline)) int f_not(u v,u w){ (void)w; return !v; }
__attribute__((noinline)) int f_notnot(u v,u w){ (void)w; return !!v; }
__attribute__((noinline)) int f_tern(u v,u w){ (void)w; return v?1:0; }
__attribute__((noinline)) int f_for(u v,u w){ (void)w; int n=0; for(u i=v;i&&n<3;){n++; i>>=64;} return n; }
__attribute__((noinline)) int f_for1(u v,u w){ (void)w; int n=0; for(u i=v;i;){n++; if(n>200)break; i>>=1;} return n; }
__attribute__((noinline)) int f_while(u v,u w){ (void)w; int m=0; u j=v; while(j&&m<200){m++; j>>=1;} return m; }
__attribute__((noinline)) int f_while1(u v,u w){ (void)w; int m=0; u j=v; while(j){m++; if(m>200)break; j>>=1;} return m; }
__attribute__((noinline)) int f_dow(u v,u w){ (void)w; int q=0; u j=v; if(v) do{q++; j>>=32;}while(j && q<9); return q; }
__attribute__((noinline)) int f_dow1(u v,u w){ (void)w; int q=0; u j=v; do{q++; j>>=32; if(q>9)break;}while(j); return q; }
__attribute__((noinline)) int f_and1(u v,u w){ (void)w; return v&&1; }
__attribute__((noinline)) int f_and2(u v,u w){ (void)w; return 1&&v; }
__attribute__((noinline)) int f_or1(u v,u w){ (void)w; return v||0; }
__attribute__((noinline)) int f_or2(u v,u w){ (void)w; return 0||v; }
__attribute__((noinline)) int f_andvv(u v,u w){ (void)w; return v&&w; }
__attribute__((noinline)) int f_orvv(u v,u w){ (void)w; return v||w; }
__attribute__((noinline)) int f_binit(u v,u w){ (void)w; _Bool b=v; return b; }
__attribute__((noinline)) int f_bassign(u v,u w){ (void)w; _Bool c; c=v; return c; }
__attribute__((noinline)) int f_bcast(u v,u w){ (void)w; return (_Bool)v; }
__attribute__((noinline)) int f_bcaste(u v,u w){ (void)w; _Bool e=(_Bool)(v+0); return e; }
__attribute__((noinline)) int f_bfield(u v,u w){ (void)w; struct S st={0,v}; return st.b; }
__attribute__((noinline)) int f_bfa(u v,u w){ (void)w; struct S st; st.b=v; return st.b; }
__attribute__((noinline)) int f_bret(u v,u w){ (void)w; return rb(v); }
__attribute__((noinline)) int f_bparam(u v,u w){ (void)w; return tk(v); }
__attribute__((noinline)) int f_andx(u v,u w){ (void)w; return (v&w)?1:0; }
__attribute__((noinline)) int f_subx(u v,u w){ (void)w; return (v-w)?1:0; }
__attribute__((noinline)) int f_deref(u v,u w){ (void)w; u*p=&v; return *p?1:0; }
__attribute__((noinline)) int f_memb(u v,u w){ (void)w; struct S st={v,0}; return st.f?1:0; }
__attribute__((noinline)) int f_arr(u v,u w){ (void)w; u a[1]={v}; return a[0]?1:0; }
__attribute__((noinline)) int f_asg(u v,u w){ (void)w; return (G=v)?1:0; }
__attribute__((noinline)) int f_scast(u v,u w){ (void)w; return (_Bool)(gs=(s)v); }
__attribute__((noinline)) int f_compnot(u v,u w){ (void)w; u x=v; return !(x+=0); }
__attribute__((noinline)) int f_bandeq(u v,u w){ (void)w; _Bool z=1; z&=(v!=0); return z; }
__attribute__((noinline)) int f_elvis(u v,u w){ (void)w; u t=v?:(u)7; return (int)t; }
__attribute__((noinline)) int f_sel(u v,u w){ (void)w; u t=v?v:w; return (int)(t>>64); }
__attribute__((noinline)) int f_expect(u v,u w){ (void)w; return __builtin_expect(!!v,1)?1:0; }
__attribute__((noinline)) int f_expect2(u v,u w){ (void)w; if(__builtin_expect(v!=0,1)) return 1; return 0; }
__attribute__((noinline)) int f_comma(u v,u w){ (void)w; return (0,v)?1:0; }
__attribute__((noinline)) int f_signedif(u v,u w){ (void)w; s x=(s)v; if(x) return 1; return 0; }
__attribute__((noinline)) int f_call(u v,u w){ (void)w; if(id(v)) return 1; return 0; }
__attribute__((noinline)) int f_stmtx(u v,u w){ (void)w; if(({v;})) return 1; return 0; }
__attribute__((noinline)) int f_assignif(u v,u w){ (void)w; u x; if((x=v)) return 1; return 0; }
__attribute__((noinline)) int f_compif(u v,u w){ (void)w; u x=v; if((x&=w)) return 1; return 0; }
__attribute__((noinline)) int f_inc(u v,u w){ (void)w; u x=v; return x++?1:0; }
__attribute__((noinline)) int f_predec(u v,u w){ (void)w; u x=v+1; return --x?1:0; }
__attribute__((noinline)) int f_postinc(u v,u w){ (void)w; u x=v; u y=x++; return (int)(x-y) + (y==v); }
__attribute__((noinline)) int f_preinc(u v,u w){ (void)w; u x=v-1; return ++x==v; }
__attribute__((noinline)) int f_dec(u v,u w){ (void)w; u x=v; u y=x--; return (y==v) + (x==v-1); }
__attribute__((noinline)) int f_armmix(u v,u w){ (void)w; u t=(w>>64)?v:(u)(int)k1; return (int)(t>>64)+(int)t; }
__attribute__((noinline)) int f_armneg(u v,u w){ (void)w; s t=v?(s)v:-1; return (int)(t>>96)+(int)t; }
volatile long double ld = 10.125L; volatile double minus = -2.25;
int main(void){
    struct {u v,w;} in[]={{0,0},{(u)1<<64,0},{(u)1<<100,(u)1<<100},{5,(u)1<<127},{0,3}};
    for(int k=0;k<5;k++){
        u v=in[k].v,w=in[k].w;
        printf("if=%d not=%d notnot=%d tern=%d for=%d for1=%d\n", f_if(v,w), f_not(v,w), f_notnot(v,w), f_tern(v,w), f_for(v,w), f_for1(v,w));
        printf("while=%d while1=%d dow=%d dow1=%d and1=%d and2=%d\n", f_while(v,w), f_while1(v,w), f_dow(v,w), f_dow1(v,w), f_and1(v,w), f_and2(v,w));
        printf("or1=%d or2=%d andvv=%d orvv=%d binit=%d bassign=%d\n", f_or1(v,w), f_or2(v,w), f_andvv(v,w), f_orvv(v,w), f_binit(v,w), f_bassign(v,w));
        printf("bcast=%d bcaste=%d bfield=%d bfa=%d bret=%d bparam=%d\n", f_bcast(v,w), f_bcaste(v,w), f_bfield(v,w), f_bfa(v,w), f_bret(v,w), f_bparam(v,w));
        printf("andx=%d subx=%d deref=%d memb=%d arr=%d asg=%d\n", f_andx(v,w), f_subx(v,w), f_deref(v,w), f_memb(v,w), f_arr(v,w), f_asg(v,w));
        printf("scast=%d compnot=%d bandeq=%d elvis=%d sel=%d expect=%d\n", f_scast(v,w), f_compnot(v,w), f_bandeq(v,w), f_elvis(v,w), f_sel(v,w), f_expect(v,w));
        printf("expect2=%d comma=%d signedif=%d call=%d stmtx=%d assignif=%d\n", f_expect2(v,w), f_comma(v,w), f_signedif(v,w), f_call(v,w), f_stmtx(v,w), f_assignif(v,w));
        printf("compif=%d inc=%d predec=%d inc=%d prepostinc=%d dec=%d\n", f_compif(v,w), f_inc(v,w), f_predec(v,w), f_postinc(v,w), f_preinc(v,w), f_dec(v,w));
        printf("armmix=%d armneg=%d\n", f_armmix(v,w), f_armneg(v,w));
    }
    long double sum = ld + (long double)minus;
    printf("ld %.17g %.17g\n", (double)sum, (double)(ld - (long double)minus));
    return 0;
}
