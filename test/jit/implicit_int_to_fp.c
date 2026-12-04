/* Implicit integer -> floating conversions keep the source type: a u64 with
 * the high bit set converts as unsigned, and an int64/uint64 converted to
 * float rounds once (no double rounding).  Covers initializers, assignments
 * (local/global), mixed arithmetic, call arguments, returns and ?:.  Expected
 * output was produced by gcc -O0. */
#include <stdio.h>
#include <string.h>
typedef unsigned long u64; typedef long i64;
double gd; float gf;
double ret_d(u64 x){ return x; }
float ret_f(i64 x){ return x; }
double take(double d){ return d; }
float take_f(float f){ return f; }
float retf_f(long x){ return x; }

#define WANT \
    "18446744073709551616.0 1152921504606846976.0\n" \
    "9223372036854775808.0 9223372036854775808.0\n" \
    "27670116110564327424.0 36893488147419103232.0 9223372036854775808.0\n" \
    "18446744073709551616.0 9223372036854775808.0\n" \
    "18446744073709551616.0 9223372036854775808.0 1152921504606846976.0\n" \
    "9223372036854775808.0 9223372036854775808.0 9223372036854775808.0\n" \
    "0x1.000002p+62 0x1.000002p+63 -0x1.000002p+62 0x1.000002p+62 0x1.000002p+62 0x1.000002p+62 0x1.000002p+62\n"
static int part_a(char *out) {

  volatile u64 u = 0xFFFFFFFFFFFFFFF0UL; volatile i64 s = 0x20000000000001LL*128+1; volatile u64 u2=0x8000000000000001UL;
  double d = u; float f = s; double d2; float f2;
  d2 = u2; f2 = u2;
  double d3 = d2 + u; double d4 = u * 2.0; double d5 = 1.0 + u2;
  gd = u; gf = u2;
  double d6 = take(u);
  double d7 = ret_d(u2);
  float f3 = ret_f(s);
  double d8 = 0; d8 += u2; float f8 = 0; f8 += u2;
  double d9 = (u2 > 0) ? u2 : 0.0;
  sprintf(out + strlen(out), "%.1f %.1f\n%.1f %.1f\n%.1f %.1f %.1f\n%.1f %.1f\n%.1f %.1f %.1f\n%.1f %.1f %.1f\n", d, (double)f, d2, (double)f2, d3, d4, d5, gd, (double)gf, d6, d7, (double)f3, d8, (double)f8, d9);
    return 0;
}
static int part_b(char *out) {

  volatile long s = (1L<<62)+(1L<<38)+(1L<<9);
  volatile unsigned long u = (1UL<<63)+(1UL<<39)+(1UL<<10);
  volatile long n = -((1L<<62)+(1L<<38)+(1L<<9));
  float a = s, b; b = u; float c = n; float d = take_f(s); float e = retf_f(s);
  float g = 1.0f * s; float h = 0; h += s;
  sprintf(out + strlen(out), "%a %a %a %a %a %a %a\n", a, b, c, d, e, g, h);
    return 0;
}
int main(void) {
    char out[2048]; out[0] = 0;
    part_a(out); part_b(out);
    static const char want[] = WANT;
    if (strcmp(out, want)) { printf("FAIL\n got:\n%s want:\n%s", out, want); return 1; }
    printf("ok\n");
    return 0;
}
