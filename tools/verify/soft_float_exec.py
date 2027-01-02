#!/usr/bin/env python3
"""Joint 15 slices 15d-1 and 15d-2: RV32 soft-float programs run with F and D off.

ZeroCC compiles with -S and -c, GCC (ilp32) builds the helpers and the other
side of the floating calls and links, and QEMU runs the result on a core without F or D."""
import os, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ZEROCC = os.path.join(ROOT, "build/bin/zerocc")
GCC = os.environ.get("RV32_GCC", "riscv32-linux-gnu-gcc")
QEMU = os.environ.get("QEMU_RISCV32", "qemu-riscv32-static")
SOFT = ["--target=riscv32-unknown-elf", "-march=rv32imac"]
ILP32 = ["-march=rv32imac", "-mabi=ilp32", "-ffreestanding", "-fno-stack-protector"]

PROGRAM = r"""
volatile double cva=2.0, cvb=0.25, cvg=1.5; volatile float cvf=3.5f; volatile int cvi=-7;
static int chk(void){ int bad=0;
  double a=cva,b=cvb,g=cvg; double c=a*b+g; if(c!=2.0) bad|=1; double d=c-a/b; if(!(d<0)) bad|=2; if(d!=-6.0) bad|=4;
  float f=(float)c; if(f!=2.0f) bad|=8; double w=cvf; if(!(w>=3.5 && w<=3.5)) bad|=16; int r=(int)(w*4); if(r!=14) bad|=32;
  double n=cvi; if(-n!=7.0) bad|=64; float h=cvf*2; cvf=h; if(cvf!=7.0f) bad|=128; return bad; }

#include <stdarg.h>
int gcc_va(int n, ...); volatile double va=1.5; volatile float vf=2.5f; volatile unsigned vu=4000000000u;
static int mine(int n, ...){ va_list ap; va_start(ap,n); double a=va_arg(ap,double); double b=va_arg(ap,double); va_end(ap); return a==3.0 && b==2.5; }
struct fd { float f; double d; };
double gcc_mix(float a, double b, int c, double d, float e, double f);
struct fd gcc_pair(struct fd p, float k);
int gcc_calls_back(void);
double zc_mix(float a, double b, int c, double d, float e, double f){ return a+2*b+3*c+4*d+5*e+6*f; }
struct fd zc_pair(struct fd p, float k){ struct fd r = { p.f+k, p.d*k }; return r; }
static int calls(void){ int bad=0; double (*mp)(float,double,int,double,float,double)=zc_mix;
  if(gcc_mix(cvb,cva,3,cvg,2.0f,cva)!=0.25+4+9+6+10+12) bad|=1;
  if(mp(cvb,cva,3,cvg,2.0f,cva)!=0.25+4+9+6+10+12) bad|=2;
  struct fd p={1.5f,cva}, r=gcc_pair(p,2.0f), q=zc_pair(p,2.0f);
  if(r.f!=3.5f||r.d!=4.0) bad|=4; if(q.f!=3.5f||q.d!=4.0) bad|=8;
  if(!gcc_calls_back()) bad|=16; return bad; }
#define IS(z, x, y) (__real__ (z) == (x) && __imag__ (z) == (y))
typedef float _Complex cf; typedef double _Complex cd;
cf gcc_cf(float, cf); cd gcc_cd(int, cd, cf); int gcc_takes_complex(void);
cd zc_div(cd a, cd b){ return a / b; }
cd zc_div_assign(cd a, cd b){ a /= b; return a; }
cf zc_cf(float a, cf z){ return z * a; }
cd zc_cd(int n, cd z, cf w){ __real__ z += n; __imag__ z += __imag__ w; return z; }
cf zc_cf_real(float x){ return x; }
cd zc_cd_int(int x){ return x; }
cd zc_wide(cf z){ return z; }
cf zc_narrow(cd z){ return z; }
cf zc_cf_expr(cf a, cf b){ return a + b; }
cd zc_cd_mul(cd a, cd b){ return a * b; }
static volatile float xf=3.5f; static volatile int xi=-7;
static int cx(void){ int bad=0; cf f, w; cd d; __real__ f=xf; __imag__ f=cvg; __real__ d=cva; __imag__ d=cvb; w=f;
  cf (*pf)(float,cf)=gcc_cf; cd (*pd)(int,cd,cf)=zc_cd;
  if(!IS(gcc_cf(2.0f,f),7,3) || !IS(pf(2.0f,f),7,3) || !IS(zc_cf(2.0f,f),7,3)) bad|=1;
  if(!IS(gcc_cd(3,d,w),5,1.75) || !IS(pd(3,d,w),5,1.75)) bad|=2;
  if(!IS(zc_cf_real(xf),3.5f,0) || !IS(zc_cd_int(xi),-7,0)) bad|=4;
  if(!IS(zc_wide(f),3.5,1.5) || !IS(zc_narrow(d),2,0.25f)) bad|=8;
  if(!IS(zc_cf_expr(f,w),7,3) || !IS(zc_cd_mul(d,d),3.9375,1)) bad|=16;
  if(!gcc_takes_complex()) bad|=32;
  { cd n; __real__ n=cva*5; __imag__ n=cva*5; cd m; __real__ m=cva; __imag__ m=cva/2;   /* (10+10i)/(2+i) */
    if(!IS(zc_div(n,m),6,2) || !IS(zc_div_assign(n,m),6,2)) bad|=64; }
  return bad; }
int main(void){ int bad=chk(); if(calls()) bad|=1; if(cx()) bad|=32 + 64; if(!mine(2, va*2, vf)) bad|=1; if(!gcc_va(2, va*2, vf)) bad|=2;
  double u=vu; if(u!=4000000000.0) bad|=4; unsigned r=(unsigned)u; if(r!=4000000000u) bad|=8;
  long long q=(long long)va; if(q!=1) bad|=16; volatile long long w=-5; if((double)w!=-5.0) bad|=32;
  double arr[40]; for(int i=0;i<40;i++) arr[i]=i*va; double s=0; for(int i=0;i<40;i++) s+=arr[i]; if(s!=1170.0) bad|=64;
  float x=vf; x+=1; x*=x; if(x!=12.25f) bad|=128; return bad; }
"""

CALLEE = r"""
#include <stdarg.h>
int gcc_va(int n, ...){ va_list ap; va_start(ap,n); double a=va_arg(ap,double); double b=va_arg(ap,double); va_end(ap); return a==3.0 && b==2.5; }
struct fd { float f; double d; };
double gcc_mix(float a, double b, int c, double d, float e, double f){ return a+2*b+3*c+4*d+5*e+6*f; }
struct fd gcc_pair(struct fd p, float k){ struct fd r = { p.f+k, p.d*k }; return r; }
double zc_mix(float, double, int, double, float, double);
struct fd zc_pair(struct fd, float);
static volatile float one=1.0f;
typedef float _Complex cf; typedef double _Complex cd;
#define IS(z, x, y) (__real__ (z) == (x) && __imag__ (z) == (y))
cf zc_cf(float, cf); cd zc_cd(int, cd, cf); cd zc_wide(cf); cf zc_narrow(cd);
cf gcc_cf(float a, cf z){ return z * a; }
cd gcc_cd(int n, cd z, cf w){ __real__ z += n; __imag__ z += __imag__ w; return z; }
int gcc_takes_complex(void){ cf f; cd d; __real__ f=3.5f*one; __imag__ f=1.5f*one; __real__ d=2*one; __imag__ d=0.25f*one;
  return IS(zc_cf(2*one,f),7,3) && IS(zc_cd(3,d,f),5,1.75) && IS(zc_wide(f),3.5,1.5) && IS(zc_narrow(d),2,0.25f); }
int gcc_calls_back(void){ struct fd p={one,one+one}, r=zc_pair(p,3.0f);
  return zc_mix(one,2*one,3,4*one,5*one,6*one)==1+4+9+16+25+36 && r.f==4.0f && r.d==6.0; }
"""

START = r"""
.globl _start
_start:
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    call main
    li a7, 93
    ecall
"""

# RV32 without M: every multiply and divide must become a helper call.
NO_M = ["--target=riscv32-unknown-elf", "-march=rv32i"]
NO_M_GCC = ["-march=rv32i", "-mabi=ilp32", "-ffreestanding", "-fno-stack-protector"]

MULDIV = r"""
volatile int si=-123456, sj=789; volatile unsigned ui=4000000000u, uj=7u;
volatile long long la=-1234567890123LL, lb=98765LL; volatile double dv=2.5;
struct odd { char a[12]; int v; };
static int many(int a,int b,int c,int d,int e,int f,int g,int h){ return a*b+c*d-e*f+g*h+a/(h|1)+b%(g|1); }
int main(void){
  int bad=0, i=si, j=sj; unsigned u=ui, v=uj;
  if(i*j!=-97406784 || i/j!=-156 || i%j!=-372) bad|=1;
  if(u*v!=2230196224u || u/v!=571428571u || u%v!=3u) bad|=2;
  if(la*lb!=-121932097667998095LL) bad|=4;
  if(la/lb!=-12500054 || (unsigned long long)ui*ui!=16000000000000000000ULL) bad|=8;
  if((int)(((long long)si*si)>>32)!=3) bad|=16;
  struct odd o[9]; for(int k=0;k<9;k++){ o[k].v=k*j; } if(o[si&7].v!=0 || &o[j%9]-o!=6) bad|=32;
  if(many(i,j,3,4,5,6,7,8)!=-97420458) bad|=64;
  if(dv*dv!=6.25) bad|=128;
  return bad; }
"""

HELPERS = r"""
unsigned __mulsi3(unsigned a, unsigned b){ unsigned r=0; for(;b;b>>=1,a<<=1) if(b&1) r+=a; return r; }
unsigned long long __muldi3(unsigned long long a, unsigned long long b){ unsigned long long r=0; for(;b;b>>=1,a<<=1) if(b&1) r+=a; return r; }
static unsigned long long udm(unsigned long long n, unsigned long long d, unsigned long long *rem){
  unsigned long long q=0, r=0; for(int i=63;i>=0;i--){ r=(r<<1)|((n>>i)&1); if(r>=d){ r-=d; q|=1ULL<<i; } } if(rem) *rem=r; return q; }
unsigned __udivsi3(unsigned a, unsigned b){ return (unsigned)udm(a,b,0); }
unsigned __umodsi3(unsigned a, unsigned b){ unsigned long long r; udm(a,b,&r); return (unsigned)r; }
int __divsi3(int a, int b){ unsigned q=__udivsi3(a<0?0u-a:a, b<0?0u-b:b); return (a<0)^(b<0) ? 0u-q : q; }
int __modsi3(int a, int b){ unsigned r=__umodsi3(a<0?0u-a:a, b<0?0u-b:b); return a<0 ? 0u-r : r; }
unsigned long long __udivdi3(unsigned long long a, unsigned long long b){ return udm(a,b,0); }
unsigned long long __umoddi3(unsigned long long a, unsigned long long b){ unsigned long long r; udm(a,b,&r); return r; }
long long __divdi3(long long a, long long b){ unsigned long long q=udm(a<0?0ULL-a:a, b<0?0ULL-b:b, 0); return (a<0)^(b<0) ? 0ULL-q : q; }
long long __moddi3(long long a, long long b){ unsigned long long r; udm(a<0?0ULL-a:a, b<0?0ULL-b:b, &r); return a<0 ? 0ULL-r : r; }
"""


REFUSED = (
    ("void a(_Float16 *p, double d){ *p = (_Float16)d; }", b"floating-point helper"),
)


def run(args, **kw):
    return subprocess.run(args, capture_output=True, timeout=60, **kw)


def main():
    for tool in (GCC, QEMU):
        if not shutil.which(tool):
            print("soft_float_exec: SKIP (%s not found)" % tool)
            return 0
    failures, runs = [], 0
    with tempfile.TemporaryDirectory() as tmp:
        path = lambda n: os.path.join(tmp, n)
        for name, text in (("p.c", PROGRAM), ("callee.c", CALLEE), ("start.s", START)):
            with open(path(name), "w") as f:
                f.write(text)
        for src, obj in ((os.path.join(ROOT, "zero_rt/core/soft_float.c"), "rt.o"),
                         (path("callee.c"), "callee.o"),
                         (os.path.join(ROOT, "zero_rt/complex/complex.c"), "cx.o")):
            r = run([GCC, *ILP32, "-O2", "-c", src, "-o", path(obj)])
            if r.returncode:
                print(r.stderr.decode()[:2000])
                return 1
        # complex.c's long double helpers need quad support, which only
        # ZeroCC can build here.
        for src in ("soft_quad", "int128"):
            r = run([ZEROCC, "-c", "-O2", *SOFT, "-I" + os.path.join(ROOT, "zero_rt"),
                     os.path.join(ROOT, "zero_rt/core/%s.c" % src), "-o", path(src + ".o")])
            if r.returncode:
                print(r.stderr.decode()[:2000])
                return 1
        for opt in ("-O0", "-O1", "-O2", "-O3"):
            for mode in ("-S", "-c"):
                out = path("p" + opt + (".s" if mode == "-S" else ".o"))
                r = run([ZEROCC, mode, opt, *SOFT, path("p.c"), "-o", out])
                if r.returncode == 0:
                    r = run([GCC, *ILP32, "-static", "-nostdlib", "-Wl,--no-relax",
                             path("start.s"), out, path("cx.o"), path("soft_quad.o"), path("int128.o"),
                             path("rt.o"), path("callee.o"),
                             "-lgcc", "-o", path("p.elf")])
                if r.returncode == 0:
                    r = run([QEMU, "-cpu", "rv32,f=false,d=false,zfa=false", path("p.elf")])
                runs += 1
                if r.returncode:
                    failures.append("%s %s: exit %d %s" % (opt, mode, r.returncode,
                                                        r.stderr.decode()[:300]))
        for name, text in (("m.c", MULDIV), ("helpers.c", HELPERS)):
            with open(path(name), "w") as f:
                f.write(text)
        for src, obj in ((os.path.join(ROOT, "zero_rt/core/soft_float.c"), "rt_i.o"),
                         (path("helpers.c"), "helpers.o")):
            r = run([GCC, *NO_M_GCC, "-O2", "-c", src, "-o", path(obj)])
            if r.returncode:
                print(r.stderr.decode()[:2000])
                return 1
        for opt in ("-O0", "-O1", "-O2", "-O3"):
            for mode in ("-S", "-c"):
                out = path("m" + opt + (".s" if mode == "-S" else ".o"))
                r = run([ZEROCC, mode, opt, *NO_M, path("m.c"), "-o", out])
                if r.returncode == 0:
                    r = run([GCC, *NO_M_GCC, "-static", "-nostdlib", "-Wl,--no-relax",
                             path("start.s"), out, path("rt_i.o"), path("helpers.o"),
                             "-o", path("m.elf")])
                if r.returncode == 0:
                    r = run([QEMU, "-cpu", "rv32,m=false,f=false,d=false,zfa=false", path("m.elf")])
                runs += 1
                if r.returncode:
                    failures.append("rv32i %s %s: exit %d %s" % (opt, mode, r.returncode,
                                                              r.stderr.decode()[:300]))
        for n, (source, want) in enumerate(REFUSED):
            with open(path("r.c"), "w") as f:
                f.write(source)
            r = run([ZEROCC, "-c", *SOFT, path("r.c"), "-o", path("r.o")])
            runs += 1
            if not r.returncode or want not in r.stderr:
                failures.append("refusal %d: not refused as expected" % n)
        r = run([ZEROCC, *SOFT, path("p.c"), "-o", path("linked")])
        runs += 1
        if not r.returncode or b"rules out an FPU" not in r.stderr:
            failures.append("linking a soft-float program was not refused")
    for line in failures:
        print("FAIL " + line)
    print("soft_float_exec: %d/%d passed" % (runs - len(failures), runs))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
