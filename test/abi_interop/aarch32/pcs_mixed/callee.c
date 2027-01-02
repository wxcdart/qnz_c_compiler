/* Sprint 1635: base AAPCS and AAPCS-VFP functions in one hard-float TU. */
__attribute__((pcs("aapcs-vfp"))) int fv(float a,double b,int c){ return (a!=1.5f)|((b!=2.5)<<1)|((c!=3)<<2);}
__attribute__((pcs("aapcs"))) int fb(float a,double b,int c){ return (a!=1.5f)|((b!=2.5)<<1)|((c!=3)<<2);}
__attribute__((pcs("aapcs-vfp"))) double rv(double a,float b){ return a+b;}
__attribute__((pcs("aapcs"))) double rb(double a,float b){ return a+b;}
__attribute__((pcs("aapcs"))) float fb2(float a){ return a+1.0f; }
struct D2 { double x,y; };
struct F2 { float x,y; };
__attribute__((pcs("aapcs"))) struct D2 sd_b(struct D2 s,double d){ s.x+=d; s.y+=d; return s; }
__attribute__((pcs("aapcs-vfp"))) struct D2 sd_v(struct D2 s,double d){ s.x+=d; s.y+=d; return s; }
__attribute__((pcs("aapcs"))) struct F2 sf_b(struct F2 s,float f){ s.x+=f; s.y+=f; return s; }
__attribute__((pcs("aapcs"))) _Complex double cx_b(_Complex double z,double d){ return z+d; }
__attribute__((pcs("aapcs"))) int many_b(double a,double b,double c,double d,double e,int i,float f){ return (a!=1)|(b!=2)<<1|(c!=3)<<2|(d!=4)<<3|(e!=5)<<4|(i!=6)<<5|(f!=7.0f)<<6; }
typedef float v4f __attribute__((vector_size(16)));
__attribute__((pcs("aapcs"))) _Float16 h_b(_Float16 a,double b){ return a+( _Float16)b; }
__attribute__((pcs("aapcs"))) _Complex float cf_b(_Complex float z,float f){ return z+f; }
__attribute__((pcs("aapcs"))) v4f vec_b(v4f v,float f){ v[0]+=f; return v; }
__attribute__((pcs("aapcs-vfp"))) v4f vec_v(v4f v,float f){ v[0]+=f; return v; }
struct S1{float x;}; struct S3{double x,y,z;};
__attribute__((pcs("aapcs"))) struct S1 s1_b(struct S1 s){ s.x+=1; return s; }
__attribute__((pcs("aapcs"))) struct S3 s3_b(struct S3 s){ s.x+=1; return s; }
__attribute__((pcs("aapcs-vfp"))) struct S3 s3_v(struct S3 s){ s.x+=1; return s; }
int apply_b(__attribute__((pcs("aapcs"))) int (*g)(float,double,int)){ return g(1.5f,2.5,3); }
int apply2(int ( __attribute__((pcs("aapcs"))) *g)(float,double,int)){ return g(1.5f,2.5,3); }
