/* Sprint 1635: split-TU caller; see run.sh. */
#include <stdio.h>
__attribute__((pcs("aapcs-vfp"))) int fv(float,double,int);
__attribute__((pcs("aapcs"))) int fb(float,double,int);
__attribute__((pcs("aapcs-vfp"))) double rv(double,float);
__attribute__((pcs("aapcs"))) double rb(double,float);
__attribute__((pcs("aapcs"))) float fb2(float);
struct D2 { double x,y; }; struct F2 { float x,y; };
__attribute__((pcs("aapcs"))) struct D2 sd_b(struct D2,double);
__attribute__((pcs("aapcs-vfp"))) struct D2 sd_v(struct D2,double);
__attribute__((pcs("aapcs"))) struct F2 sf_b(struct F2,float);
__attribute__((pcs("aapcs"))) _Complex double cx_b(_Complex double,double);
__attribute__((pcs("aapcs"))) int many_b(double,double,double,double,double,int,float);
typedef float v4f __attribute__((vector_size(16)));
__attribute__((pcs("aapcs"))) _Float16 h_b(_Float16,double);
__attribute__((pcs("aapcs"))) _Complex float cf_b(_Complex float,float);
__attribute__((pcs("aapcs"))) v4f vec_b(v4f,float);
__attribute__((pcs("aapcs-vfp"))) v4f vec_v(v4f,float);
struct S1{float x;}; struct S3{double x,y,z;};
__attribute__((pcs("aapcs"))) struct S1 s1_b(struct S1);
__attribute__((pcs("aapcs"))) struct S3 s3_b(struct S3);
__attribute__((pcs("aapcs-vfp"))) struct S3 s3_v(struct S3);
int apply_b(__attribute__((pcs("aapcs"))) int (*)(float,double,int));
int apply2(int (__attribute__((pcs("aapcs"))) *)(float,double,int));
struct Ops{ __attribute__((pcs("aapcs"))) int (*g)(float,double,int); };
typedef __attribute__((pcs("aapcs"))) int (*fb_t)(float,double,int);
typedef int (*fv_t)(float,double,int) __attribute__((pcs("aapcs-vfp")));
int main(void){
 int bad=0;
 bad |= fv(1.5f,2.5,3)!=0; bad |= fb(1.5f,2.5,3)!=0;
 bad |= rv(2.5,1.5f)!=4.0; bad |= rb(2.5,1.5f)!=4.0;
 bad |= fb2(2.5f)!=3.5f;
 struct D2 d={1,2}; struct D2 r=sd_b(d,10); bad |= r.x!=11||r.y!=12;
 r=sd_v(d,10); bad |= r.x!=11||r.y!=12;
 struct F2 f={1,2}; struct F2 fr=sf_b(f,10.0f); bad |= fr.x!=11||fr.y!=12;
 _Complex double z=cx_b(1.0+2.0i,10.0); bad |= __real__ z!=11||__imag__ z!=2;
 bad |= many_b(1,2,3,4,5,6,7.0f)!=0;
 fb_t p=fb; fv_t q=fv; bad |= p(1.5f,2.5,3)!=0; bad |= q(1.5f,2.5,3)!=0;
 /* nested: base call inside vfp call args and vice versa */
 bad |= fv(fb2(0.5f), rb(1.0,1.5f), 3)!=0;
 bad |= fb(fb2(0.5f), rv(1.0,1.5f), 3)!=0;
 bad |= h_b((_Float16)1.5,2.5)!=(_Float16)4.0;
 _Complex float zf=cf_b(1.0f+2.0fi,10.0f); bad |= __real__ zf!=11||__imag__ zf!=2;
 v4f v={1,2,3,4}; v4f vr=vec_b(v,10); bad |= vr[0]!=11||vr[3]!=4;
 vr=vec_v(v,10); bad |= vr[0]!=11||vr[3]!=4;
 struct S1 s1={1}; bad |= s1_b(s1).x!=2;
 struct S3 s3={1,2,3}; struct S3 q3=s3_b(s3); bad |= q3.x!=2||q3.z!=3;
 q3=s3_v(s3); bad |= q3.x!=2||q3.z!=3;
 bad |= apply_b(fb)!=0; bad |= apply2(fb)!=0;
 struct Ops o={fb}; bad |= o.g(1.5f,2.5,3)!=0;
  printf("bad=%d\n",bad);
 return bad;
}
