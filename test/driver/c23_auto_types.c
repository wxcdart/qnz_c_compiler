/* Driver test (built by zerocc): C23 `auto x = expr;` has its type as soon as it is declared, so sizeof,
 * typeof, _Generic and the stack slot all see the initializer's type. */
#define K(x) _Generic(&(x), int *: 1, const int *: 2, double *: 3, \
                      long long *: 4, char **: 5, default: 9)

struct S { int a[9]; };
static double half(int x) { return x / 2.0; }

int main(void) {
    struct S v = {{1, 2, 3, 4, 5, 6, 7, 8, 9}};
    auto w = v;
    int guard = 77;
    auto d = 2.5;
    auto q = 10000000000LL;
    auto s = "hi";
    auto i = 1;
    const auto k = 3;
    auto dec = v.a;
    auto h = half(3);

    int sum = 0;
    for (auto n = 0; n < 9; n++) sum += w.a[n];
    if (sum != 45 || guard != 77) return 1;
    if (sizeof w != sizeof v || sizeof d != sizeof(double) || sizeof q != 8) return 2;
    if (K(i) != 1 || K(k) != 2 || K(d) != 3 || K(q) != 4 || K(s) != 5) return 3;
    if (q != 10000000000LL || d != 2.5 || s[1] != 'i' || h != 1.5) return 4;
    if (sizeof dec != sizeof(int *) || dec[8] != 9) return 5;
    __typeof__(d) t = 1.25;
    if (t != 1.25) return 6;
    return 0;
}
