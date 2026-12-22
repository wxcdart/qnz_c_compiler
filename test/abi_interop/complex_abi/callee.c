/* Sprint 974: _Complex ABI cluster shapes (see check.sh). */
#include "cases.h"
#include <stdarg.h>
static int chk_f(float _Complex v){ return (__real__ v==1.5f?0:1)|(__imag__ v==-2.25f?0:2); }
static int chk_d(double _Complex v){ return (__real__ v==3.25?0:1)|(__imag__ v==-7.5?0:2); }
static int chk_ld(long double _Complex v){ return (__real__ v==9.5L?0:1)|(__imag__ v==-4.25L?0:2); }
int sp_f(double a,double b,double c,double d,double e,double f,double g,float _Complex v,int tag,...){
  va_list ap; va_start(ap,tag); int t=va_arg(ap,int); double h=va_arg(ap,double); va_end(ap);
  return chk_f(v)|(tag==41?0:4)|(t==73?0:8)|(a+b+c+d+e+f+g==28.0?0:16)|(h==9.5?0:32); }
int sp_d(double a,double b,double c,double d,double e,double f,double g,double _Complex v,int tag,...){
  va_list ap; va_start(ap,tag); int t=va_arg(ap,int); double h=va_arg(ap,double); va_end(ap);
  return chk_d(v)|(tag==41?0:4)|(t==73?0:8)|(a+b+c+d+e+f+g==28.0?0:16)|(h==9.5?0:32); }
int sp_ld(double a,double b,double c,double d,double e,double f,double g,long double _Complex v,int tag,...){
  va_list ap; va_start(ap,tag); int t=va_arg(ap,int); va_end(ap);
  return chk_ld(v)|(tag==41?0:4)|(t==73?0:8)|(a+b+c+d+e+f+g==28.0?0:16); }
int sp_ld_gp(long a,long b,long c,long d,long e,long f,long g,long h,long double _Complex v,int tag,...){
  va_list ap; va_start(ap,tag); int t=va_arg(ap,int); va_end(ap);
  return chk_ld(v)|(tag==41?0:4)|(t==73?0:8)|(a+b+c+d+e+f+g+h==36?0:16); }
int asp_f(int tag,...){ va_list ap; va_start(ap,tag); long s=0;
  for(int i=0;i<10;i++) s+=va_arg(ap,long);
  float _Complex v=va_arg(ap,float _Complex); int t=va_arg(ap,int); va_end(ap);
  return chk_f(v)|(tag==41?0:4)|(t==99?0:8)|(s==55?0:16); }
int asp_d(int tag,...){ va_list ap; va_start(ap,tag); long s=0;
  for(int i=0;i<10;i++) s+=va_arg(ap,long);
  double _Complex v=va_arg(ap,double _Complex); int t=va_arg(ap,int); va_end(ap);
  return chk_d(v)|(tag==41?0:4)|(t==99?0:8)|(s==55?0:16); }
int asp_ld(int tag,...){ va_list ap; va_start(ap,tag); long s=0;
  for(int i=0;i<10;i++) s+=va_arg(ap,long);
  long double _Complex v=va_arg(ap,long double _Complex); int t=va_arg(ap,int); va_end(ap);
  return chk_ld(v)|(tag==41?0:4)|(t==99?0:8)|(s==55?0:16); }
float _Complex ret_f(float _Complex v){ return v; }
double _Complex ret_d(double _Complex v){ return v; }
long double _Complex ret_ld(long double _Complex v){ return v; }
float _Complex ret_f_scalar(float v){ return v; }
int mix_w(long double _Complex v,int tag){
  return ((__real__ v==3.25L?0:1)|(__imag__ v==-7.5L?0:2))|(tag==41?0:4); }
long double _Complex mix_ret(double _Complex v){ return v; }
int fn_target(float _Complex v,int tag){ return chk_f(v)|(tag==41?0:4); }
int call_fn(cx_fn fn,float _Complex v,int tag){ return fn(v,tag); }

static int chk_q(_Float128 _Complex v){ return (__real__ v==(_Float128)9.5?0:1)|(__imag__ v==-(_Float128)4.25?0:2); }
int f128_named(_Float128 _Complex v,int tag,...){ va_list ap; va_start(ap,tag); int t=va_arg(ap,int); va_end(ap);
  return chk_q(v)|(tag==41?0:4)|(t==73?0:8); }
int f128_anon(int tag,...){ va_list ap; va_start(ap,tag); _Float128 _Complex v=va_arg(ap,_Float128 _Complex); int t=va_arg(ap,int); va_end(ap);
  return chk_q(v)|(tag==41?0:4)|(t==73?0:8); }
_Float128 _Complex f128_ret(_Float128 _Complex v){ return v; }
