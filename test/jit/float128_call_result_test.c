/* __float128 call results consumed as rvalues: a call returning
 * __float128 / _Float128 / _Float64x yields the 16-byte object in
 * address form (the quad model: the value arrives in one XMM register
 * and is stored to a stack object whose address consumers use).
 * Every consumer below (assignment, declaration initializer, cast,
 * argument, return, binop, ternary) must take the address form -
 * reading the result as an FP temp or a plain integer miscompiles.
 * Output is compared against gcc -lquadmath. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static char out_buf[4096];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

static __float128 getq(void) { return 3.5Q; }
static __float128 passthrough(__float128 q) { return q; }
static double use_arg(__float128 q) { return (double)q; }
static __float128 ret_call(void) { return getq(); }

static const char expected[] =
    "assign 3.50\n"
    "init 3.50\n"
    "cast 3.50\n"
    "retcall 3.50\n"
    "passthru 1.25\n"
    "arg 3.50\n"
    "binop 4.00\n"
    "ternary 3.50\n"
    "compound 7.00\n";

int main(void) {
    __float128 a;
    a = getq();
    printf("assign %.2f\n", (double)a);
    __float128 b = getq();
    printf("init %.2f\n", (double)b);
    printf("cast %.2f\n", (double)getq());
    printf("retcall %.2f\n", (double)ret_call());
    printf("passthru %.2f\n", (double)passthrough(1.25Q));
    printf("arg %.2f\n", use_arg(getq()));
    printf("binop %.2f\n", (double)(getq() + 0.5Q));
    printf("ternary %.2f\n", (double)(1 ? getq() : 0.0Q));
    __float128 d = getq();
    d += getq();
    printf("compound %.2f\n", (double)d);
    int ok = (out_len == (int)strlen(expected)) && memcmp(out_buf, expected, out_len) == 0;
    if (!ok) {
        (void)!write(1, "MISMATCH\nexpected:\n", 19);
        (void)!write(1, expected, strlen(expected));
        (void)!write(1, "got:\n", 5);
        (void)!write(1, out_buf, (size_t)out_len);
    }
    printf(ok ? "PASS\n" : "FAIL\n");
    (void)!write(1, out_buf + strlen(expected), (size_t)(out_len - (int)strlen(expected)));
    return ok ? 0 : 1;
}
