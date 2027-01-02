struct big { int v[5]; };
extern int gcc_global;
int zc_exported(const char *);

int gcc_six(int a, int b, int c, int d, int e, int f) { return a - b + 2 * c - 3 * d + 5 * e + 7 * f; }
long long gcc_wide(int a, long long b) { return b + a; }
int gcc_calls_back(int (*f)(int, int, int, int, int), int x) { return f(x, x + 1, x + 2, x + 3, x + 4); }
struct big gcc_big(int x) { struct big b = {{x, x + 1, x + 2, x + 3, x + 4}}; return b; }
int gcc_reads(void) { return gcc_global + 1; }
int gcc_string(void) { return zc_exported("abcdef"); }
