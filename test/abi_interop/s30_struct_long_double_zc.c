/* ABI interop s30: struct long-double provider compiled by ZeroCC. */
/* flags: none */
struct SLD  { long double x; int n; };
struct SLD2 { int n; long double x; };
struct SCD  { _Complex long double z; int n; };
struct SARR { long double a[2]; };
struct SNEST { struct SLD inner; double d; };
struct SONE { long double x; };
struct SLD gc_mk_sld(long double, int);
struct SLD zc_mk_sld(long double, int);
struct SLD2 gc_mk_sld2(int, long double);
struct SLD2 zc_mk_sld2(int, long double);

long double zc_sum_sld(struct SLD s) { return s.x + s.n; }
long double zc_sum_sld2(struct SLD2 s) { return s.n + s.x; }
long double zc_sum_scd(struct SCD s) { return __real__ s.z + __imag__ s.z + s.n; }
long double zc_sum_sarr(struct SARR s) { return s.a[0] + s.a[1]; }
long double zc_sum_snest(struct SNEST s) { return s.inner.x + s.inner.n + s.d; }
struct SLD zc_mk_sld(long double x, int n) { struct SLD s; s.x = x; s.n = n; return s; }
struct SLD2 zc_mk_sld2(int n, long double x) { struct SLD2 s; s.n = n; s.x = x; return s; }
long double zc_sum_sone(struct SONE s) { return s.x; }
struct SONE zc_mk_sone(long double x) { struct SONE s; s.x = x; return s; }
long double zc_sum7_sld(int a,int b,int c,int d,int e,int f,int g,struct SLD s) { return a+b+c+d+e+f+g+s.x+s.n; }
