/* Calls, loops, branches, globals, strings, narrow types, stack arguments. */
struct pair { int a; short b; char c; };
static struct pair table[4] = {{1, -2, 3}, {4, 5, -6}, {70000, 300, 7}, {-8, 9, 10}};
static const char *words[] = {"alpha", "beta", "gamma"};
unsigned char bytes[64];
int counter = 5;

static int six(int a, int b, int c, int d, int e, int f) {
    return a - b + 2 * c - 3 * d + 5 * e - 7 * f;
}
static unsigned fib(unsigned n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int length(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int pick(int k) {
    switch (k) {
    case 0: return 11;
    case 1: return 22;
    case 2: return 33;
    case 5: return 55;
    default: return -1;
    }
}
static int apply(int (*f)(int), int v) { return f(v); }

int main(void) {
    unsigned acc = 0;
    for (int i = 0; i < 64; i++) bytes[i] = (unsigned char)(i * 37 + 3);
    for (int i = 0; i < 64; i++) acc = acc * 31 + bytes[i];
    for (int i = 0; i < 4; i++) acc += (unsigned)(table[i].a + table[i].b * 3 + table[i].c);
    for (int i = 0; i < 3; i++) acc = (acc << 5 | acc >> 27) + (unsigned)length(words[i]);
    for (int i = -2; i < 7; i++) acc += (unsigned)apply(pick, i);
    acc += (unsigned)six((int)acc & 255, 2, 3, 4, 5, counter);
    acc += fib(15);
    unsigned long long wide = (unsigned long long)acc + 0xFFFFFFF0u;
    acc ^= (unsigned)wide + (wide > 0xFFFFFFFFull ? 7u : 3u); /* carry */
    signed char sc = (signed char)acc;
    unsigned short us = (unsigned short)(acc >> 3);
    acc += (unsigned)(sc + us);
    for (unsigned k = 1; k < 31; k += 3) acc += (acc >> k) + ((int)acc >> k) + (acc << k);
    return (int)((acc ^ (acc >> 8) ^ (acc >> 16) ^ (acc >> 24)) & 255);
}
