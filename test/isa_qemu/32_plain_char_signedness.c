/* Sprint 452: plain char signedness is per-ABI. x86-64 SysV plain char
 * is signed; AAPCS64/AAPCS32 and the RISC-V psABIs make it unsigned.
 * zerocc treated plain char as signed on every target, so on
 * aarch64/aarch32/riscv64/riscv32 `char c = (char)200; c > 0` gave 0
 * where the musl-gcc reference gives 1, and CHAR_MIN/CHAR_MAX /
 * __CHAR_UNSIGNED__ described the wrong type. wchar_t is the sibling:
 * unsigned int on the ARM ABIs, int on x86-64/RISC-V. Output differs
 * per target by design; the harness diffs zerocc against the
 * per-ISA reference, so each target's own ABI values are expected. */
#include <stdio.h>
#include <limits.h>
#include <stddef.h>

struct S { char c; signed char sc; unsigned char uc; };
struct B { char c:8; signed char sc:8; unsigned char uc:8; };

__attribute__((noinline)) static int take(char c) { return c; }
__attribute__((noinline)) static char give(int v) { return (char)v; }
__attribute__((noinline)) static int takew(wchar_t w) { return w < 0; }

int main(void) {
    volatile int v = 200;
    char c = (char)v;
    signed char sc = (signed char)v;
    unsigned char uc = (unsigned char)v;
    char arr[2];
    arr[0] = (char)v;
    arr[1] = 65;
    struct S s;
    s.c = (char)v;
    s.sc = (signed char)v;
    s.uc = (unsigned char)v;
    struct B b;
    b.c = (char)v;
    b.sc = (signed char)v;
    b.uc = (unsigned char)v;
    const char *str = "\xc8";
    wchar_t w = (wchar_t)-1;

    printf("c=%d gt=%d arith=%d sc=%d uc=%d\n", c, c > 0, c + 1, sc, uc);
    printf("arr=%d %d s=%d %d %d b=%d %d %d\n",
           arr[0], arr[1], s.c, s.sc, s.uc, b.c, b.sc, b.uc);
    printf("take=%d give=%d str=%d\n", take((char)v), give(v), str[0]);
    printf("CHAR_MIN=%d CHAR_MAX=%d UCHAR_MAX=%d SCHAR_MIN=%d\n",
           CHAR_MIN, CHAR_MAX, UCHAR_MAX, SCHAR_MIN);
#ifdef __CHAR_UNSIGNED__
    printf("__CHAR_UNSIGNED__=%d\n", __CHAR_UNSIGNED__);
#else
    printf("__CHAR_UNSIGNED__=undef\n");
#endif
    printf("wchar size=%zu neg=%d takew=%d\n", sizeof(wchar_t), w < 0, takew(w));
    printf("generic=%d %d %d\n",
           _Generic((char)0, char: 1, signed char: 2, unsigned char: 3, default: 0),
           _Generic((signed char)0, char: 1, signed char: 2, unsigned char: 3, default: 0),
           _Generic((unsigned char)0, char: 1, signed char: 2, unsigned char: 3, default: 0));
    printf("done\n");
    return 0;
}
