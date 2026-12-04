/* __float128 static initializers with arithmetic (P3 host constant
 * folder): file-scope globals, array elements, struct members and
 * static locals whose initializers are constant EXPRESSIONS fold at
 * compile time with C typing semantics - quad operands fold in
 * binary128 (quad_fold.h, bit-exact vs the runtime __*tf3 helpers),
 * double/float/int subexpressions fold in their own type and extend
 * exactly. Expected output was produced by gcc-15 -lquadmath; the
 * test is self-checking (PASS/FAIL + exit code). */
#include <stdio.h>
#include <string.h>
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

static q_t g_add = 1.5Q + 2.25Q;
static q_t g_div = 1.0Q / 3.0Q;
static q_t g_mix = -2.0Q * 3.0Q - 1.0Q;
static q_t g_int = 2 + 3 * 4;
static q_t g_dbl = 0.1 + 0.2;
static q_t g_cast = (__float128)3 / 2;
static q_t g_paren = (1.5Q + 2.5Q) * (3.0Q - 1.0Q);
static q_t g_big = 9007199254740993LL + 1;
static q_t g_idiv = 1 / 2;
static q_t g_cint = (__float128)(7 / 2) + 0.25Q;
static q_t g_ull = 18446744073709551615ULL;
static q_t g_hex = 0xFFFFFFFFFFFFFFFF;
static q_t g_tie = 1.0Q + 0x1p-113Q;
static q_t g_sub = 0x1p-16494Q * 0.5Q;
static q_t g_ovf = 1e4932Q * 10.0Q;
static q_t g_nan = __builtin_inff128() - __builtin_inff128();
static q_t g_dc = (double)(0.1Q + 0.2Q);
static q_t g_fc = (float)(1.0Q / 3.0Q) + 1.0Q;
static q_t g_flt = 0.1f + 0.2f;
static q_t g_mod = 17 % 5 + 1.0Q;
static q_t g_brace = { 5.0Q / 2.0Q };
static q_t g_negz = -0.0Q;
static q_t g_arr[3] = { 1.0Q + 1.0Q, 2.0Q * 2.0Q, 10.0Q / 4.0Q };
struct QS { q_t m; double d; };
static struct QS g_st = { 7.0Q / 2.0Q, 1.5 };
static q_t g_sl = -1.0Q + 2.0Q;

static q_t get_static(void) { static q_t s = (1.0Q + 2.0Q) * 3.0Q; return s; }

static const char expected[] =
"g_add 4000e00000000000 0000000000000000\n"
"g_div 3ffd555555555555 5555555555555555\n"
"g_mix c001c00000000000 0000000000000000\n"
"g_int 4002c00000000000 0000000000000000\n"
"g_dbl 3ffd333333333333 4000000000000000\n"
"g_cast 3fff800000000000 0000000000000000\n"
"g_paren 4002000000000000 0000000000000000\n"
"g_big 4034000000000000 1000000000000000\n"
"g_idiv 0000000000000000 0000000000000000\n"
"g_cint 4000a00000000000 0000000000000000\n"
"g_ull 403effffffffffff fffe000000000000\n"
"g_hex 403effffffffffff fffe000000000000\n"
"g_tie 3fff000000000000 0000000000000000\n"
"g_sub 0000000000000000 0000000000000000\n"
"g_ovf 7fff000000000000 0000000000000000\n"
"g_nan 7fff800000000000 0000000000000000\n"
"g_dc 3ffd333333333333 3000000000000000\n"
"g_fc 3fff555555800000 0000000000000000\n"
"g_flt 3ffd333334000000 0000000000000000\n"
"g_mod 4000800000000000 0000000000000000\n"
"g_brace 4000400000000000 0000000000000000\n"
"g_negz 8000000000000000 0000000000000000\n"
"a0 4000000000000000 0000000000000000\n"
"a1 4001000000000000 0000000000000000\n"
"a2 4000400000000000 0000000000000000\n"
"g_stm 4000c00000000000 0000000000000000\n"
"g_std 1.50\n"
"g_sl 3fff000000000000 0000000000000000\n"
"g_loc 4002200000000000 0000000000000000\n"
"";

int main(void) {
    show("g_add", g_add); show("g_div", g_div); show("g_mix", g_mix);
    show("g_int", g_int); show("g_dbl", g_dbl); show("g_cast", g_cast);
    show("g_paren", g_paren); show("g_big", g_big); show("g_idiv", g_idiv);
    show("g_cint", g_cint); show("g_ull", g_ull); show("g_hex", g_hex);
    show("g_tie", g_tie); show("g_sub", g_sub); show("g_ovf", g_ovf);
    show("g_nan", g_nan); show("g_dc", g_dc); show("g_fc", g_fc);
    show("g_flt", g_flt); show("g_mod", g_mod); show("g_brace", g_brace);
    show("g_negz", g_negz);
    show("a0", g_arr[0]); show("a1", g_arr[1]); show("a2", g_arr[2]);
    show("g_stm", g_st.m);
    printf("g_std %.2f\n", g_st.d);
    show("g_sl", g_sl); show("g_loc", get_static());
    int ok = (out_len == (int)strlen(expected)) && memcmp(out_buf, expected, out_len) == 0;
    if (!ok) {
        (void)!write(1, "MISMATCH\nexpected:\n", 19);
        (void)!write(1, expected, strlen(expected));
        (void)!write(1, "actual:\n", 8);
    }
    (void)!write(1, out_buf, (size_t)out_len);
    printf(ok ? "PASS\n" : "FAIL\n");
    (void)!write(1, out_buf + strlen(expected), (size_t)(out_len - (int)strlen(expected)));
    return ok ? 0 : 1;
}
