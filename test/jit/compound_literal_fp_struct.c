#include <stdio.h>

/* Sprint 706: a 9-16B compound literal with an FP/SSE eightbyte is
 * address-form (like the Sprint 158 call result).  The value+VREG_2
 * GPR pair dropped the SSE unit: by-value arguments read 0.0 for the
 * FP member, a pointer in the second unit read the FP bits and
 * crashed, and a returned literal duplicated the first unit. */

struct DI { double x; long n; };
struct ID { long n; double x; };
struct DD { double x; double y; };
struct DP { double x; long *p; };
struct DF { double x; float y; };

static double f_di(struct DI s) { return s.x * (double)s.n; }
static double f_id(struct ID s) { return s.x * (double)s.n; }
static double f_dd(struct DD s) { return s.x + s.y; }
static double f_df(struct DF s) { return s.x + (double)s.y; }
static long f_dp(struct DP s) { return *s.p + (long)s.x; }
static struct DI g_di(void) { return (struct DI){2.5, 4}; }
static inline double h_di(struct DI s) { return s.x * (double)s.n; }

int main(void) {
    long v = 40;
    if (f_di((struct DI){2.5, 4}) != 10.0) return 1;
    if (f_id((struct ID){4, 2.5}) != 10.0) return 2;
    if (f_dd((struct DD){2.5, 1.5}) != 4.0) return 3;
    if (f_df((struct DF){2.5, 1.5f}) != 4.0) return 4;
    if (f_dp((struct DP){2.0, &v}) != 42) return 5;
    if (h_di((struct DI){2.5, 4}) != 10.0) return 6;
    struct DI s = g_di();
    if (s.x != 2.5 || s.n != 4) return 7;
    struct DI t = (struct DI){3.5, 2};
    if (f_di(t) != 7.0) return 8;
    printf("compound literal FP struct ok\n");
    return 0;
}
