/* Sprint 1343: RISC-V nested functions lost long double arguments and crashed
 * returning one. */
int printf(const char*,...);
int a(void){ int g(long double a){ return a==3; } return g(3); }
int b(void){ int g(int k, long double a){ return (a==3)+k*10; } return g(2,3); }
int c(void){ int g(long double a, int k){ return (a==3)+k*10; } return g(3,2); }
int d(void){ int cap=40; int g(long double a){ return cap+(a==3); } return g(3); }
int e(void){ long double g(int k){ return k; } return g(5)==5; }
int f(void){ int g(long double a, long double b){ return (a==3)+10*(b==4); } return g(3,4); }
int h(void){ int g(long double a){ return a==3; } int (*p)(long double)=g; return p(3); }
static int s(long double a){ return a==3; }
int i(void){ return s(3); }
int main(){ printf("%d %d %d %d %d %d %d %d\n",a(),b(),c(),d(),e(),f(),h(),i()); }
