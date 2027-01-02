/* ZeroCC side of the mixed link with mixed_gcc.c. */
struct big { int v[5]; };
int gcc_six(int, int, int, int, int, int);
long long gcc_wide(int, long long);
int gcc_calls_back(int (*)(int, int, int, int, int), int);
struct big gcc_big(int);
int gcc_global = 0, gcc_reads(void);
static const char text[] = "cortex";

static int five(int a, int b, int c, int d, int e) { return a + 2 * b + 3 * c + 4 * d + 5 * e; }
int zc_exported(const char *s) { return s[0] + s[5]; }
int gcc_string(void);

int main(void) {
    int r = gcc_six(1, 2, 3, 4, 5, 6);
    long long w = gcc_wide(r, 0x100000000LL);
    r += w > 0xFFFFFFFFLL ? 9 : 1;
    r += gcc_calls_back(five, 7);
    struct big b = gcc_big(r);
    for (int i = 0; i < 5; i++) r += b.v[i];
    gcc_global = 41;
    r += gcc_reads() + gcc_string() + zc_exported(text);
    return r & 255;
}
