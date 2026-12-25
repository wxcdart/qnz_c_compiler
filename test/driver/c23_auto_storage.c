/* Sprint 1264: C23 `auto` with `static` and at file scope. Returns 0. */
static constexpr auto k = 7L;
int bounded[k];
auto u = 1u;
static auto d = 1.5;
static auto s = "abc";
struct pair { int a, b; };
static auto v = (struct pair){1, 2};
int g = 4;
static auto p = &g;
int arr[3] = {1, 2, 3};
static auto q = arr;
static int four(void) { return 4; }
static auto fp = four;
const int ci = 5;
static auto y = ci;
int main(void) {
    if (sizeof bounded != 7 * sizeof(int) || sizeof k != sizeof(long)) return 1;
    if (_Generic(u, unsigned: 1, default: 2) != 1 || sizeof d != sizeof(double) || d != 1.5) return 2;
    if (sizeof s != sizeof(char *) || s[2] != 'c' || v.b != 2) return 3;
    if (*p != 4 || q[2] != 3 || sizeof q != sizeof(int *) || fp() != 4) return 4;
    y++;
    if (y != 6 || _Generic(&y, int *: 1, default: 2) != 1) return 5;
    static auto n = 0LL;
    for (int i = 0; i < 3; i++) {
        static auto c = 10;
        n = ++c;
    }
    static constexpr auto j = k + 1;
    int vec[j];
    if (n != 13 || sizeof n != sizeof(long long) || sizeof vec != 8 * sizeof(int)) return 6;
    return 0;
}
