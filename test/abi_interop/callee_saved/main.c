int printf(const char*,...);
unsigned probe(void(*)(void));
#define X(n) void n(void);
X(w_i2d) X(w_u2d) X(w_d2i) X(w_d2u) X(w_i2f) X(w_f2i) X(w_ll) X(w_deep) X(w_fdeep) X(w_int)
int main(void){
#undef X
#define X(n) { unsigned m=probe(n); if(m) printf(" %s=%x",#n,m); }
X(w_i2d) X(w_u2d) X(w_d2i) X(w_d2u) X(w_i2f) X(w_f2i) X(w_ll) X(w_deep) X(w_fdeep) X(w_int)
printf(" done\n"); return 0; }
