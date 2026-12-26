/* Sprint 1312: a record wrapping a 16-byte vector is passed and returned in
 * one XMM register by gcc; both directions must agree.
 * expect: 4515.0
 * expect: 3059.0
 * expect: 5063.0
 * expect: 245572.0
 * expect: 77.0
 * expect: 650.0
 * expect: 10.0 11.0 12.0 13.0
 * expect: 9.0 8.0 7.0 6.0
 * expect: 40.0 41.0 42.0 43.0
 * expect: 4.0 3.0 2.0 1.0
 * expect: 20.0 21.0 22.0 23.0
 * expect: 9.0 8.0 7.0 6.0
 * expect: 10.0 11.0 12.0 13.0
 * expect: 420.0
 * expect: 4515.0
 * expect: 3059.0
 * expect: 5063.0
 * expect: 245572.0
 * expect: 77.0
 * expect: 650.0
 * expect: 10.0 11.0 12.0 13.0
 * expect: 9.0 8.0 7.0 6.0
 * expect: 40.0 41.0 42.0 43.0
 * expect: 4.0 3.0 2.0 1.0
 * expect: 20.0 21.0 22.0 23.0
 * expect: 9.0 8.0 7.0 6.0
 * expect: 10.0 11.0 12.0 13.0
 * expect: 420.0
 */
#include "s43_vector_record.h"
int printf(const char *, ...);

static float see(Vr s, int k) { return s.v[0] * k + s.v[3]; }
static Vr build(float a) { Vr s = { { a, a * 2, a * 3, a * 4 } }; return s; }

#define RUN(P) do {                                                          \
    Vr a = P##_make(1), b[2];                                                \
    struct Nest n = { { { 2, 4, 6, 8 } } };                                  \
    Un u = { { 3, 0, 0, 5 } };                                               \
    b[0] = P##_make(10); b[1] = P##_make(20);                                \
    printf("%.1f\n", P##_sum(a, 2.5, n, u));                                 \
    printf("%.1f\n", P##_sum(P##_make(3), 1, n, u));                         \
    printf("%.1f\n", P##_late(1, 2, 3, 4, 5, 6, a, 7));                      \
    printf("%.1f\n", P##_full(1, 2, 3, 4, 5, 6, 7, 8, 2, a, 3));             \
    printf("%.1f\n", P##_var(1, a, 5L));                                     \
    printf("%.1f\n", P##_var(2, a, 5L, b[1], 6L));                           \
    for (int how = 0; how < 7; how++) {                                      \
        Vr r = P##_forward(b, how);                                          \
        printf("%.1f %.1f %.1f %.1f\n", r.v[0], r.v[1], r.v[2], r.v[3]);     \
    }                                                                        \
    printf("%.1f\n", P##_callback(see, build));                              \
} while (0)

int main(void) {
    RUN(zc);
    RUN(gc);
    return 0;
}
