/* Sprint 1266: constant static initializers that must keep compiling and
 * running. Returns 0. */
int g; int arr[4]; struct s { int a, m[2]; struct s *n; } sv; struct s *gp;
enum { K = 3 };
static int *a = &g; int *b = &arr[1]; int *c = &sv.m[1]; long e = (long)&g; int *f = &(g);
int *h[] = {&g, arr, arr + 2}; struct s i = { .a = K, .n = &sv }; int sz = sizeof g + sizeof(arr[0]); int (*fp)(void);
int f1(void){ return 1; } int (*f2)(void) = f1; const char *str = "x";
int *cl = &(int){ 4 }; struct s *cl2 = &(struct s){ 1 }; __typeof__(g) t1 = 4;
static const int ci = 2; int t2 = ci + 1;
int main(int argc, char **argv){
  int local = 0;
  extern int g;
  static int x1 = sizeof local; static int *x2 = &g; static int x3; static int *x4 = &x3; static int *x5 = arr + 1;
  static int (*x6)(void) = f1; static int *x7 = &sv.a; static struct s x8 = { .a = K, .m = {1, 2} };
  static void *tbl[] = { &&L1, &&L2 };
  int g2 = argc; static int x10 = __builtin_constant_p(argc); static __typeof__(local) x11 = 5;
  static int x12 = 5;
  static int x13 = _Generic(local, int: 7, default: 8);
  L1: L2:
  return !(x1 == 4 && x2 == &g && x4 == &x3 && x5 == arr + 1 && x6() == 1 && x12 == 5 && x13 == 7 && *cl == 4 && t2 == 3);
}
