/* Sprint 974: _Complex ABI cluster shapes (see check.sh). */
#ifndef EXT_CASES_H
#define EXT_CASES_H
/* named spill past FP window: 7 doubles then complex */
int sp_f(double a,double b,double c,double d,double e,double f,double g,float _Complex v,int tag,...);
int sp_d(double a,double b,double c,double d,double e,double f,double g,double _Complex v,int tag,...);
int sp_ld(double a,double b,double c,double d,double e,double f,double g,long double _Complex v,int tag,...);
/* named LD with GP window full */
int sp_ld_gp(long a,long b,long c,long d,long e,long f,long g,long h,long double _Complex v,int tag,...);
/* anon spill: many ints then complex */
int asp_f(int tag,...);
int asp_d(int tag,...);
int asp_ld(int tag,...);
/* returns */
float _Complex ret_f(float _Complex v);
double _Complex ret_d(double _Complex v);
long double _Complex ret_ld(long double _Complex v);
float _Complex ret_f_scalar(float v);
/* mixed width */
int mix_w(long double _Complex v,int tag);
long double _Complex mix_ret(double _Complex v);
/* fnptr */
typedef int (*cx_fn)(float _Complex,int);
int call_fn(cx_fn fn,float _Complex v,int tag);
int fn_target(float _Complex v,int tag);
int f128_named(_Float128 _Complex v,int tag,...);
int f128_anon(int tag,...);
_Float128 _Complex f128_ret(_Float128 _Complex v);
int exercise(void);
#endif
