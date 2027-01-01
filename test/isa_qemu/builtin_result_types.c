/* Sprint 1545: sizeof, typeof and _Generic on a __builtin_ call with no
 * declaration saw `int`, and on 32-bit targets __builtin_strlen was typed
 * 64-bit and returned a garbage high word. */
int printf(const char *, ...);

#define KIND(e) _Generic((e), int : 1, float : 2, double : 3, long : 4, \
                         unsigned long : 5, unsigned int : 6, char * : 7, \
                         void * : 8, default : 9)

_Static_assert(sizeof(__builtin_acos(1.0)) == sizeof(double), "file scope");
_Static_assert(sizeof(__builtin_sqrtf(1.0f)) == sizeof(float), "float");
_Static_assert(KIND(__builtin_strlen("a")) == KIND(sizeof 0), "size_t");
_Static_assert(KIND(__builtin_lround(1.0)) == 4, "long");

__attribute__((noinline)) static unsigned long long len(const char *s) {
    return __builtin_strlen(s);
}

int main(void) {
    volatile double v = 2;
    volatile float f = 2;
    __typeof__(__builtin_sqrt(v)) root = __builtin_sqrt(v);
    __typeof__(__builtin_cbrtf(f)) cube = __builtin_cbrtf(f);
    if (sizeof root != sizeof(double) || root < 1.4142 || root > 1.4143) return 1;
    if (sizeof cube != sizeof(float) || cube < 1.259f || cube > 1.261f) return 2;
    if (KIND(__builtin_sqrt(v)) != 3 || KIND(__builtin_cbrtf(f)) != 2) return 3;
    if (KIND(__builtin_strchr("a", 'a')) != 7 || KIND(__builtin_malloc(1)) != 8) return 4;
    if (sizeof(__builtin_llround(v)) != 8) return 5;
    if (len("abc") != 3 || len("hello world") != 11) return 6;
    if (__builtin_lround(-v) != -2) return 7;
    printf("ok\n");
    return 0;
}
