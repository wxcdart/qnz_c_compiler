/* Sprint 974: _Complex ABI cluster shapes (see check.sh). */
#include "cases.h"
static int chk_f(float _Complex v){ return (__real__ v==1.5f?0:1)|(__imag__ v==-2.25f?0:2); }
static int chk_d(double _Complex v){ return (__real__ v==3.25?0:1)|(__imag__ v==-7.5?0:2); }
static int chk_ld(long double _Complex v){ return (__real__ v==9.5L?0:1)|(__imag__ v==-4.25L?0:2); }
int exercise(void){
  float _Complex vf; __real__ vf=1.5f; __imag__ vf=-2.25f;
  double _Complex vd; __real__ vd=3.25; __imag__ vd=-7.5;
  long double _Complex vld; __real__ vld=9.5L; __imag__ vld=-4.25L;
  unsigned r=0; int i=0;
  r |= (unsigned)sp_f(1,2,3,4,5,6,7,vf,41,73,9.5) << (6*i++);
  r |= (unsigned)sp_d(1,2,3,4,5,6,7,vd,41,73,9.5) << (6*i++);
  r |= (unsigned)sp_ld(1,2,3,4,5,6,7,vld,41,73) << (6*i++);
  r |= (unsigned)sp_ld_gp(1,2,3,4,5,6,7,8,vld,41,73) << (6*i++);
  r |= (unsigned)asp_f(41,1L,2L,3L,4L,5L,6L,7L,8L,9L,10L,vf,99) << (6*i++);
  return (int)r;
}
int exercise2(void){
  float _Complex vf; __real__ vf=1.5f; __imag__ vf=-2.25f;
  double _Complex vd; __real__ vd=3.25; __imag__ vd=-7.5;
  long double _Complex vld; __real__ vld=9.5L; __imag__ vld=-4.25L;
  unsigned r=0; int i=0;
  r |= (unsigned)asp_d(41,1L,2L,3L,4L,5L,6L,7L,8L,9L,10L,vd,99) << (6*i++);
  r |= (unsigned)asp_ld(41,1L,2L,3L,4L,5L,6L,7L,8L,9L,10L,vld,99) << (6*i++);
  r |= (unsigned)chk_f(ret_f(vf)) << (6*i++);
  r |= (unsigned)chk_d(ret_d(vd)) << (6*i++);
  r |= (unsigned)chk_ld(ret_ld(vld)) << (6*i++);
  return (int)r;
}
int exercise3(void){
  float _Complex vf; __real__ vf=1.5f; __imag__ vf=-2.25f;
  double _Complex vd; __real__ vd=3.25; __imag__ vd=-7.5;
  unsigned r=0; int i=0;
  long double _Complex s = ret_ld((long double _Complex)9.5L);
  r |= (unsigned)((__real__ s==9.5L?0:1)|(__imag__ s==0.0L?0:2)) << (6*i++);
  float _Complex sf = ret_f_scalar(1.5f);
  r |= (unsigned)((__real__ sf==1.5f?0:1)|(__imag__ sf==0.0f?0:2)) << (6*i++);
  r |= (unsigned)mix_w(vd,41) << (6*i++);
  long double _Complex m = mix_ret(vd);
  r |= (unsigned)((__real__ m==3.25L?0:1)|(__imag__ m==-7.5L?0:2)) << (6*i++);
  r |= (unsigned)call_fn(fn_target,vf,41) << (6*i++);
  _Float128 _Complex q; __real__ q=(_Float128)9.5; __imag__ q=-(_Float128)4.25;
  r |= (unsigned)f128_named(q,41,73) << (6*i++);
  return (int)r;
}

int exercise4(void){
  _Float128 _Complex q; __real__ q=(_Float128)9.5; __imag__ q=-(_Float128)4.25;
  unsigned r=0;
  r |= (unsigned)f128_anon(41,q,73);
  _Float128 _Complex w=f128_ret(q);
  r |= (unsigned)((__real__ w==(_Float128)9.5?0:1)|(__imag__ w==-(_Float128)4.25?0:2)) << 6;
  return (int)r;
}
