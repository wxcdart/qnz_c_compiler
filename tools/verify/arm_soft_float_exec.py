#!/usr/bin/env python3
"""Joint 15 slice 15e-1: ARM and Thumb soft float within a function.

ZeroCC compiles each program with -S and -c for A32, Thumb-2 and Cortex-M3
flags. Every object is scanned for VFP and hard-float marks before it runs,
then linked against the same source built by GCC with hardware float and run
under qemu-arm. The core is A-profile: this is not Cortex-M execution, and the
scan is the only guard against a stray VFP instruction."""
import os, random, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ZEROCC = os.path.join(ROOT, "build/bin/zerocc")
SCAN = os.path.join(ROOT, "tools/check_thumb_softfp.sh")
GCC = os.environ.get("ARM_GCC", "arm-linux-gnueabihf-gcc")
QEMU = os.environ.get("QEMU_ARM", "qemu-arm-static")
TARGET = "--target=arm-linux-gnueabihf"
CONFIGS = (["-marm", "-march=armv7-a"], ["-mthumb", "-march=armv7-a"], ["-mcpu=cortex-m3"])

BASIC = r"""
/* values stay inside functions */
volatile int in1 = 7, in2 = 3; volatile unsigned u1 = 4000000000u;
volatile double vd = 2.5; volatile float vf = 1.5f;
volatile double zero = 0.0;
int run(void) {
  double a = in1, b = in2, c = a / b, d = a * b - c + vd;
  float f = vf * 2.0f + (float)in2;
  unsigned long r = 0; unsigned u = u1; double du = u;
  if (d > 20.0 && d < 22.0) r += 1;
  if (a >= b) r += 2;
  if (!(a <= b)) r += 4;
  if (a == 7.0) r += 8;
  if (a != b) r += 16;
  double n = zero / zero;
  if (!(n == n)) r += 32;
  if (!(n < 1.0) && !(n > 1.0) && !(n <= 1.0) && !(n >= 1.0)) r += 64;
  if (n) r += 128;
  if (!zero) r += 256;
  if ((int)(c * 3.0) == 7 || (int)(c * 3.0) == 6) r += 512;
  if (f == 6.0f) r += 1024;
  if (du > 3999999999.0) r += 2048;
  if ((unsigned)du == 4000000000u) r += 4096;
  if (-a < 0 && (a > b ? a : b) == 7.0) r += 8192;
  double acc = 0; for (int i = 0; i < 10; i++) acc += i * 0.5;
  if (acc == 22.5) r += 16384;
  return r;
}
"""

FRAMES = r"""
struct S { double d; float f[3]; char c; } g;
struct __attribute__((packed)) P { char c; double d; float f; } p;
volatile int vi = 5; volatile long long vl = 1234567890123LL; volatile float vf = 0.5f;
double arr[600];
int run(void) {
  int r = 32767;
  double big[700]; for (int i = 0; i < 700; i++) big[i] = i * vf;
  double s = 0; for (int i = 0; i < 700; i++) s += big[i];
  if (s != 122325.0) r &= ~1;
  p.d = vi; p.f = vi * vf; if (p.d != 5.0 || p.f != 2.5f) r &= ~2;
  g.d = p.d * p.f; g.f[1] = g.d; g.f[2] = g.f[1] / 4; if (g.d != 12.5 || g.f[2] != 3.125f) r &= ~4;
  double a = vi + 0, b = a + 1, c = b + 1, d = c + 1, e = d + 1, f = e + 1, h = f + 1, i = h + 1, j = i + 1, k = j + 1,
         l = k + 1, m = l + 1, n = m + 1, o = n + 1, q = o + 1, t = q + 1, u = t + 1, w = u + 1;
  double all = a*b + c*d - e*f + h*i - j*k + l*m - n*o + q*t - u*w + (a+b)*(c+d)*(e+f) + w;
  if (all != 30*0 + all || (int)all != (int)(5*6+7*8-9*10+11*12-13*14+15*16-17*18+19*20-21*22+11*15*19+22)) r &= ~8;
  double x = vi; x++; ++x; x--; x += 0.5; x *= 2; x -= 1; x /= 4; if (x != 3.0) r &= ~16;
  float y = vf; y++; y += y; if (y != 3.0f) r &= ~32;
  unsigned uu = 3000000000u; double du = uu; float fu = uu; if (du != 3000000000.0 || fu != 3000000000.0f) r &= ~64;
  if ((unsigned)fu != 3000000000u || (int)-du / 1000 != -2147483) { if ((unsigned)fu != 3000000000u) r &= ~128; }
  double *pd = arr + vi; *pd = -2.25; pd[3] = *pd * *pd; if (arr[8] != 5.0625) r &= ~256;
  short sh = (short)(x * 100); unsigned char uc = (unsigned char)(x * 80.0f); if (sh != 300 || uc != 240) r &= ~512;
  _Bool bb = vf; _Bool bz = vf - 0.5f; if (!bb || bz) r &= ~1024;
  double q1 = __builtin_fabs(-a); if (q1 != 5.0 || -q1 > 0) r &= ~2048;
  int cnt = 0; for (double z = 0; z < 2.0; z += 0.25) cnt++; if (cnt != 8) r &= ~4096;
  switch ((int)(b * 2)) { case 12: break; default: r &= ~8192; }
  long double ld = a; ld = ld / 2; if (ld != 2.5L) r &= ~16384;
  return r;
}
"""

WIDE = r"""
volatile long long vl = -1234567890123LL; volatile unsigned long long vu = 18000000000000000000ULL; volatile double vd = -3.5e12;
int run(void){ int r=32767; double a = vl; if (a != -1234567890123.0) r&=~1; double b=vu; if (b != 1.8e19) r&=~2;
 long long x = vd; if (x != -3500000000000LL) r&=~4; unsigned long long y = -vd; if (y != 3500000000000ULL) r&=~8;
 float f = vl; if (f != -1234567890123.0f) r&=~16; return r; }
"""



# Pointers and arrays of floating type cross calls; only values are refused.
POINTERS = r"""
struct B { double *p; int n; };
static double garr[4] = {1,2,3,4};
static void sq(const double *in, double *out, int n){ for(int i=0;i<n;i++) out[i]=in[i]*in[i]; }
static void fl(float *x){ *x += 1.5f; }
static double *pick(double *p){ return p+1; }
static int use(double a[4], struct B *b){ return a[0]+b->p[b->n-1]; }
int run(void){ int r=32767; double o[4]; float f=1; sq(garr,o,4); if(o[3]!=16) r&=~1; fl(&f); if(f!=2.5f) r&=~2;
 if(*pick(o)!=4) r&=~4; double loc[4]={5,6,7,8}; struct B b={loc,4}; if(use(loc,&b)!=13) r&=~8;
 void (*fp)(const double*,double*,int)=sq; fp(loc,o,4); if(o[0]!=25) r&=~16; return r; }
"""

def matrix(seed):
    """Compare, arithmetic and conversion matrix plus deep double expressions."""
    random.seed(seed)
    vals=["0.0","-0.0","1.0","-1.0","2.5","1e300","-1e300","(1.0/0.0)","(-1.0/0.0)","(0.0/0.0)","1e-310","4294967295.0","0.1","7.0"]
    out=["volatile double V[%d]={%s};"%(len(vals),",".join(vals)),
         "volatile int I[6]={0,1,-1,2147483647,-2147483647-1,12345};",
         "static unsigned h(unsigned r,unsigned v){return r*31u+v;}",
         "static int ident(int x){return x;}",
         "unsigned SOFT_NAME(void){ unsigned r=1; int i,j;"]
    n=len(vals)
    out.append(" for(i=0;i<%d;i++)for(j=0;j<%d;j++){ double a=V[i],b=V[j]; float fa=a,fb=b;"%(n,n))
    for t,x,y in (("d","a","b"),("f","fa","fb")):
        for op in ["==","!=","<","<=",">",">="]:
            out.append("  r=h(r,%s%s%s); if(%s%s%s) r=h(r,3); r=h(r,!(%s%s%s));"%(x,op,y,x,op,y,x,op,y))
        out.append("  r=h(r,!%s); r=h(r,%s?5:9); r=h(r,%s&&%s); r=h(r,%s||%s);"%(x,x,x,y,x,y))
        for op in "+-*/":
            out.append("  { %s q=%s%s%s; union{%s v; unsigned w[2];}u; u.w[1]=0; u.v=q; if(q==q){r=h(r,u.w[0]); r=h(r,u.w[1]);} else r=h(r,77); }"%("double" if t=="d" else "float",x,op,y,"double" if t=="d" else "float"))
        out.append("  { union{%s v; unsigned w[2];}u; u.w[1]=0; u.v=-%s; if(%s==%s){r=h(r,u.w[0]); r=h(r,u.w[1]);} }"%("double" if t=="d" else "float",x,x,x))
    out.append("  if(a>-1000000.0 && a<1000000.0){ r=h(r,(int)a); r=h(r,(int)fa); } if(a>=0 && a<4294967040.0) {r=h(r,(unsigned)a); r=h(r,(unsigned)fa);} }")
    # integer conversions
    out.append(" for(i=0;i<6;i++){ int k=I[i]; unsigned u=k; double d=k, du=u; float f=k, fu=u; r=h(r,d<du); r=h(r,(int)(d/1000)); r=h(r,(int)(du/1000)); r=h(r,(int)(f/1000)); r=h(r,(int)(fu/1000)); }")
    # deep expressions with many live doubles and int calls between them
    names=["x%d"%k for k in range(24)]
    out.append(" { "+" ".join("double %s=V[%d]==7.0?1:%d.25+ident(%d);"%(m,random.choice([13,2]),k,random.randrange(9)) for k,m in enumerate(names)))
    for _ in range(120):
        a,b,c=random.choice(names),random.choice(names),random.choice(names)
        out.append("  %s = (%s %s %s) %s %d.5; if(%s>1000||%s<-1000) %s/=%s>0?%s:-%s; r=h(r,ident((int)(%s*16)));"%(a,b,random.choice("+-*"),c,random.choice("+-"),random.randrange(5),a,a,a,a,a,a,a))
    out.append(" } return r; }")
    return "\n".join(out).replace("SOFT_NAME", "run") + "\n"


MAIN = r"""
#include <stdio.h>
unsigned run(void); unsigned ref_run(void);
int main(void){ unsigned a=run(), b=ref_run(); if(a!=b) printf("%08x != %08x\\n",a,b); return a!=b; }
"""

REFUSED = (
    "double g(void); int f(void){ return g() > 1; }",
    "float h(void); int f(void){ return (int)h(); }",
    "void k(double); int f(int x){ k(x); return 0; }",
    "struct S{float a;}; void m(struct S); struct S gs; int f(void){ m(gs); return 0; }",
    "int pf(const char*, ...); int f(int x){ return pf(\"%f\", x * 1.0); }",
    "typedef double (*FP)(void); int f(FP p){ return p() > 0; }",
    "double f(double x){ return x; }",
    "_Float16 g(void); volatile double v; int f(void){ double d = v; g(); return d > 0; }",
    "_Float16 f(_Float16 *p){ return *p; }",
)


def run(args, **kw):
    return subprocess.run(args, capture_output=True, timeout=120, **kw)


def main():
    for tool in (GCC, QEMU):
        if not shutil.which(tool):
            print("arm_soft_float_exec: SKIP (%s not found)" % tool)
            return 0
    binutil = lambda n: run([GCC, "-print-prog-name=" + n]).stdout.decode().strip()
    env = dict(os.environ, OBJDUMP=binutil("objdump"), READELF=binutil("readelf"))
    assembler = binutil("as")
    programs = {"basic": BASIC, "frames": FRAMES, "wide": WIDE,
                "pointers": POINTERS}
    programs.update({"matrix%d" % s: matrix(s) for s in (1, 2)})
    failures, runs = [], 0
    with tempfile.TemporaryDirectory() as tmp:
        path = lambda n: os.path.join(tmp, n)
        def write(name, text):
            with open(path(name), "w") as f:
                f.write(text)
        write("main.c", MAIN)
        for name, text in programs.items():
            write(name + ".c", text)
            r = run([GCC, "-march=armv7-a+fp", "-mfpu=vfpv3-d16", "-ffp-contract=off", "-O0",
                     "-Drun=ref_run", "-c", path(name + ".c"), "-o", path("ref.o")])
            if r.returncode:
                print(r.stderr.decode()[:2000])
                return 1
            # Both builds define the same globals: keep only ref_run from GCC's.
            r = run([binutil("objcopy"), "--keep-global-symbol=ref_run", path("ref.o")])
            if r.returncode:
                print(r.stderr.decode()[:2000])
                return 1
            for flags in CONFIGS:
                for mode in ("-c", "-S"):
                    for opt in ("-O0", "-O2"):
                        label = "%s %s %s %s" % (name, " ".join(flags), mode, opt)
                        out = path("s.o" if mode == "-c" else "s.s")
                        runs += 1
                        r = run([ZEROCC, TARGET, *flags, "-mfloat-abi=soft", mode, opt,
                                 path(name + ".c"), "-o", out])
                        if not r.returncode and mode == "-S":
                            r = run([assembler, "-march=armv7-a+idiv", out, "-o", path("s.o")])
                        if r.returncode:
                            failures.append("%s: compile %s" % (label, r.stderr.decode()[:300]))
                            continue
                        # ZeroCC marks its own objects; GNU as leaves .o flags unset.
                        env["REQUIRE_SOFT_EFLAG"] = "1" if mode == "-c" else "0"
                        r = run(["sh", SCAN, path("s.o")], env=env)
                        if r.returncode:
                            failures.append("%s: scan %s" % (label, r.stderr.decode()[:300]))
                            continue
                        r = run([GCC, "-marm" if "-marm" in flags else "-mthumb",
                                 "-march=armv7-a", "-static", "-Wl,--no-warn-mismatch",
                                 path("main.c"), path("s.o"), path("ref.o"), "-o", path("p")])
                        if not r.returncode:
                            r = run([QEMU, path("p")])
                        if r.returncode:
                            failures.append("%s: exit %d %s" % (label, r.returncode,
                                            (r.stdout + r.stderr).decode()[-300:]))
        for n, source in enumerate(REFUSED):
            write("r.c", source)
            runs += 1
            r = run([ZEROCC, TARGET, "-mcpu=cortex-m3", "-mfloat-abi=soft", "-c",
                     path("r.c"), "-o", path("r.o")])
            if not r.returncode or b"soft float cannot" not in r.stderr:
                failures.append("refusal %d: not refused as expected" % n)
        runs += 1
        write("p.c", "int f(int a){ volatile double d = a; return (int)d; }")
        r = run([ZEROCC, TARGET, "-mcpu=cortex-m3", "-mfloat-abi=soft", path("p.c"),
                 path("main.c"), "-o", path("linked")])
        if not r.returncode or b"rules out an FPU" not in r.stderr:
            failures.append("linking a soft-float program was not refused")
    for line in failures:
        print("FAIL " + line)
    print("arm_soft_float_exec: %d/%d passed" % (runs - len(failures), runs))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
