/* __bf16 scalar type: 2-byte bfloat16 object (TYPE_UINT16 storage,
 * FP-register ABI like _Float16 on all targets), double value model,
 * single-rounding double->bf16 conversion (__truncdfbf2), exact
 * bf16->double widening (bits << 16 through float). Covers storage,
 * casts, arithmetic, calls/returns (named, mixed-stream, variadic),
 * globals, struct members and arrays. Output compared against gcc. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>

static char out_buf[4096];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

static unsigned short bits(__bf16 v) { unsigned short b; memcpy(&b, &v, 2); return b; }

static __bf16 addbf(__bf16 a, __bf16 b) { return a + b; }
static __bf16 passthru(__bf16 x) { return x; }

/* 9 named bf16 params: 8 in xmm, 1 on the stack. */
static __bf16 add9(__bf16 a, __bf16 b, __bf16 c, __bf16 d, __bf16 e,
                   __bf16 f, __bf16 g, __bf16 h, __bf16 i) {
    return a + b + c + d + e + f + g + h + i;
}

/* float, bf16 and double share the xmm stream in argument order. */
static double mixf(float a, __bf16 b, double c, __bf16 d) {
    return (double)a + (double)b + c + (double)d;
}

/* unnamed bf16 args: register save area (n <= 8) and overflow (n > 8). */
static double vsum(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { __bf16 v = va_arg(ap, __bf16); s += (double)v; }
    va_end(ap);
    return s;
}

__bf16 g_bf = (__bf16)2.5f;
__bf16 g_bf_arr[3] = { (__bf16)1.0f, (__bf16)2.0f, (__bf16)3.0f };
struct SB { int tag; __bf16 v; double d; };
static struct SB sb = { 7, (__bf16)1.25f, 0.5 };

int main(void) {
    /* Constant conversion bit patterns (double->bf16, RNE). */
    printf("c1=%04x c2=%04x c3=%04x c4=%04x\n",
           bits((__bf16)1.5f), bits((__bf16)2.25f), bits((__bf16)0.1),
           bits((__bf16)-3.75f));
    /* Rounding: 0x3f81 is 1+2^-7 (odd mantissa); the midpoint to the
     * next bf16 is 1+2^-7+2^-8. A double just below the midpoint must
     * round DOWN to 0x3f81 - rounding through float first lands exactly
     * on the midpoint and ties-to-even would give 0x3f82. */
    printf("sr1=%04x sr2=%04x\n",
           bits((__bf16)(1.0 + 0x1p-7 + 0x1p-8 - 0x1p-40)),
           bits((__bf16)(1.0 + 0x1p-7 + 0x1p-8 + 0x1p-40)));
    /* Overflow to Inf, tiny to subnormal/zero. */
    printf("ovf=%04x tiny=%04x neg=%04x\n",
           bits((__bf16)1e300), bits((__bf16)1e-300), bits((__bf16)-0.0f));

    __bf16 x = (__bf16)1.5f;
    __bf16 y = (__bf16)2.25f;
    printf("arith=%04x %04x %04x %04x\n",
           bits(x + y), bits(x - y), bits(x * y), bits(y / x));
    x += y;  printf("compound=%04x ", bits(x));
    x++;     printf("inc=%04x ", bits(x));
    x--;     printf("dec=%04x\n", bits(x));
    printf("cmp=%d%d%d cast=%d f=%.2f\n",
           (int)(x > y), (int)(x == y), (int)(x < (__bf16)10.0f),
           (int)x, (float)y);

    printf("call=%04x pass=%04x add9=%04x mix=%.2f\n",
           bits(addbf(x, y)), bits(passthru(y)), bits(add9(
               (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f,
               (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f)),
           mixf(1.0f, (__bf16)2.0f, 4.0, (__bf16)8.0f));
    printf("va=%.2f %.2f\n",
           vsum(3, (__bf16)1.0f, (__bf16)2.0f, (__bf16)3.0f),
           vsum(10, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f,
                (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f));

    printf("g_bf=%04x arr=%04x struct=%04x tag=%d\n",
           bits(g_bf), bits(g_bf_arr[2]), bits(sb.v), sb.tag);
    __bf16 loc_arr[2];
    loc_arr[0] = (__bf16)5.5f; loc_arr[1] = loc_arr[0] + (__bf16)0.5f;
    printf("locarr=%04x %04x\n", bits(loc_arr[0]), bits(loc_arr[1]));

    printf("done\n");
    write(1, out_buf, (size_t)out_len);
    return 0;
}
