/* __float128 quad model (x86-64): a __float128 rvalue is a 16-byte
 * IEEE binary128 object in address form; every operation lowers to
 * the libgcc-convention helpers (__addtf3, __eqtf2, __extenddftf2,
 * ...) in zero_rt's soft_quad. This test prints the raw bit patterns
 * of results on values NOT representable in double, so a regression
 * to the old double model (value in the low 8 bytes, zero high half)
 * fails the comparison. Expected output was produced by gcc-15
 * -lquadmath; the test is self-checking (PASS/FAIL + exit code). */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>

static char out_buf[8192];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

typedef __float128 q_t;

static void show(const char *n, q_t v) {
    unsigned long long w[2];
    memcpy(w, &v, 16);
    printf("%s %016llx %016llx\n", n, w[1], w[0]);
}

static const q_t cg = 1.2345678901234567890123456789Q;
static q_t garr[3] = { 3.141592653589793238462643383279Q, -2.5Q, 7 };
struct QS { int tag; q_t v; double d; };
static struct QS gs = { 9, 2.718281828459045235360287471352662497757Q, 0.25 };

static q_t add3(q_t a, q_t b, q_t c) { return a + b + c; }
static q_t idq(q_t a) { return a; }

static q_t vsum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    q_t s = 0.0Q;
    for (int i = 0; i < n; i++) s += va_arg(ap, q_t);
    va_end(ap);
    return s;
}

static q_t sloc(void) {
    static q_t s = 6.02214085774747474747474747e23Q;
    return s;
}

static const char expected[] =
    "lit 3fff3c0ca428c59f b71a7be16b6b5451\n"
    "add 4002638e38ddb90e eba1c803c202a667\n"
    "sub c002148b0fd387a6 fddb379ea7cb6091\n"
    "mul 4002862f361f8955 2751abe093b7250b\n"
    "div 3ffbffffffb279d0 ab887d80cd6eb7bd\n"
    "neg bfff3c0ca428c59f b71a419468dd175b\n"
    "cmp 101100\n"
    "bool 0 1\n"
    "tern 40023c0ca458a05a f4be7fd134e7037c\n"
    "pluseq 4002638e38ddb90e eba1c803c202a667\n"
    "minuseq 3fff3c0ca428c59f b71a419468dd1758\n"
    "timeseq 4000da12f63d286f 92a7625e9d4ba304\n"
    "diveq 3fff3c0ca428c59f b71a419468dd1758\n"
    "preinc 4000400000000000 0000000000000000\n"
    "postinc 4000400000000000 0000000000000000\n"
    "afterinc 4000c00000000000 0000000000000000\n"
    "predec 4000400000000000 0000000000000000\n"
    "tod 1.2345678901234567\n"
    "tof 1.23456788\n"
    "tolong 123456789 -42\n"
    "fromll 402dc12218377de4 0000000000000000\n"
    "fromd 3ffb999999999999 a000000000000000\n"
    "fromf 3ffd000000000000 0000000000000000\n"
    "fromi c001c00000000000 0000000000000000\n"
    "garr0 4000921fb54442d1 8469898cc516fc9f\n"
    "garr1 c000400000000000 0000000000000000\n"
    "garr2 4001c00000000000 0000000000000000\n"
    "gs.v 40005bf0a8b14576 95355fb8ac404e7a\n"
    "gs.tag 9 gs.d 0.25\n"
    "sloc 404dfe185d3064a4 6f19814afced9168\n"
    "local.v 40003c0ca428c59f b71a7be16b6b5451\n"
    "arr1 3ffecccccccccccc cccccccccccccccd\n"
    "gs.v.w 3fff800000000000 0000000000000000\n"
    "add3 4001900000000000 0000000000000000\n"
    "idq 40023c0ca458a05a f4be7fd134e7037c\n"
    "vsum10 4004b80000000000 0000000000000000\n"
    "f128 3ffe800000000000 0000000000000000\n";

int main(void) {
    const q_t a = 1.234567890123456789Q;
    const q_t b = 9.876543210123456789Q;
    show("lit", cg);
    show("add", a + b);
    show("sub", a - b);
    show("mul", a * b);
    show("div", a / b);
    show("neg", -a);
    printf("cmp %d%d%d%d%d%d\n", (int)(a < b), (int)(a > b), (int)(a == a),
           (int)(a != b), (int)(a <= 1.0Q), (int)(b >= 10.0Q));
    printf("bool %d %d\n", (int)!a, (int)!(a - a));
    show("tern", (a > 1.0Q) ? b : a);
    q_t c = a;
    c += b; show("pluseq", c);
    c -= b; show("minuseq", c);
    c *= 3.0Q; show("timeseq", c);
    c /= 3.0Q; show("diveq", c);
    q_t p = 1.5Q;
    show("preinc", ++p);
    show("postinc", p++);
    show("afterinc", p);
    show("predec", --p);
    /* casts both directions */
    printf("tod %.17g\n", (double)a);
    printf("tof %.9g\n", (double)(float)a);
    q_t big = 123456789.987654321Q;
    printf("tolong %lld %d\n", (long long)big, (int)(-42.9Q));
    show("fromll", (q_t)123456789012345LL);
    show("fromd", (q_t)0.1);
    show("fromf", (q_t)0.25f);
    show("fromi", (q_t)-7);
    /* globals, arrays, struct members, statics */
    show("garr0", garr[0]);
    show("garr1", garr[1]);
    show("garr2", garr[2]);
    show("gs.v", gs.v);
    printf("gs.tag %d gs.d %.2f\n", gs.tag, gs.d);
    show("sloc", sloc());
    struct QS local;
    local.v = cg * 2.0Q;
    show("local.v", local.v);
    q_t arr[2];
    arr[0] = -0.1Q;
    arr[1] = arr[0] + 1.0Q;
    show("arr1", arr[1]);
    gs.v = 1.5Q;
    show("gs.v.w", gs.v);
    /* calls and varargs */
    show("add3", add3(1.0Q, 2.0Q, 3.25Q));
    show("idq", idq(b));
    show("vsum10", vsum(10, 1.0Q, 2.0Q, 3.0Q, 4.0Q, 5.0Q, 6.0Q, 7.0Q, 8.0Q,
                         9.0Q, 10.0Q));
    /* the other spellings ride the same model */
    _Float128 f128 = 0.5Q;
    _Float64x f64x = 0.25f64x;
    show("f128", f128 + f64x);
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
