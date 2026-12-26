/* Conversion and FP-pressure bodies; a probe checks every callee-saved register after each. */
double D=1.5; float F=2.5f; int I=7; unsigned U=9; long long L=11; volatile double sinkd;
static double h(double a,double b){return a+b;}
void w_i2d(void){ sinkd=I; }
void w_u2d(void){ sinkd=U; }
void w_d2i(void){ I=(int)D; }
void w_d2u(void){ U=(unsigned)D; }
void w_i2f(void){ F=I; }
void w_f2i(void){ I=(int)F; }
void w_ll(void){ sinkd=L; L=(long long)D; }
void w_deep(void){ double a=D,b=a+1,c=a+2,d=a+3,e=a+4,f=a+5,g=a+6,i=a+7,j=a+8,k=a+9,l=a+10,m=a+11,n=a+12,o=a+13,p=a+14,q=a+15;
 sinkd=(a*b+(c*d+(e*f+(g*i+(j*k+(l*m+(n*o+(p*q+(a*c+(b*d+(e*g+(f*i+(j*l+(k*m+(n*p+(o*q+h(a,b)*h(c,d))))))))))))))))+a+b+c+d+e+f+g+i+j+k+l+m+n+o+p+q; }
void w_fdeep(void){ float a=F,b=a+1,c=a+2,d=a+3,e=a+4,f=a+5,g=a+6,i=a+7,j=a+8,k=a+9;
 sinkd=(a*b+(c*d+(e*f+(g*i+(j*k+(a*c+(b*d+(e*g+(f*i+j*a)))))))))+a+b+c+d+e+f+g+i+j+k; }
void w_int(void){ int a=I,b=a+1,c=a+2,d=a+3,e=a+4,f=a+5,g=a+6,i=a+7,j=a+8,k=a+9,l=a+10,m=a+11; I=(a*b+(c*d+(e*f+(g*i+(j*k+(l*m+(a*c+(b*d+(e*g+(f*i+(j*l+k*m)))))))))))+a+b+c+d+e+f+g+i+j+k+l+m; }
