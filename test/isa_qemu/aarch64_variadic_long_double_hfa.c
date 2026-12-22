/* AArch64 variadic long-double records keep their binary128 object bytes
 * in both the register-save and overflow paths.
 * isa-skip: x86_64 aarch32 riscv32 riscv64
 */
#include <stdarg.h>
#include <stdint.h>
#include <string.h>

typedef struct { long double x, y; } Q2;

static const uint64_t words[4] = {
    UINT64_C(0x123456789abcdef0), UINT64_C(0x3fff000000000000),
    UINT64_C(0x0000000000000001), UINT64_C(0xbffe000000000000),
};

__attribute__((noinline)) static int fits(int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    Q2 record = va_arg(ap, Q2);
    int n = va_arg(ap, int);
    double d = va_arg(ap, double);
    va_end(ap);
    return tag == 1 && memcmp(&record, words, sizeof record) == 0 && n == 9 && d == 7.5;
}

__attribute__((noinline)) static int spills(int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int ok = tag == 2;
    for (int k = 1; k <= 7; ++k) {
        double d = va_arg(ap, double);
        ok &= d == k;
    }
    /* Consume all seven GP slots and one stack slot before the Q2,
     * so the overflow record has to skip an alignment gap. */
    for (int k = 1; k <= 8; ++k) {
        int n = va_arg(ap, int);
        ok &= n == k;
    }
    Q2 record = va_arg(ap, Q2);
    int n = va_arg(ap, int);
    double d = va_arg(ap, double);
    va_end(ap);
    return ok && memcmp(&record, words, sizeof record) == 0 && n == 19 && d == 8.5;
}

int main(void) {
    Q2 record;
    memcpy(&record, words, sizeof record);
    int reg_ok = fits(1, record, 9, 7.5);
    int (*volatile call)(int, ...) = spills;
    int stack_ok = call(2, 1., 2., 3., 4., 5., 6., 7., 1, 2, 3, 4, 5, 6, 7, 8, record, 19, 8.5);
    return !reg_ok + 2 * !stack_ok;
}
