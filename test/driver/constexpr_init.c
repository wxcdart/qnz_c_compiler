/* Constant forms a block-scope constexpr initializer may use. */
struct s { int a, b; };
enum { E = 5 };
static const int cg = 3;
constexpr int kg = 4;

int main(void) {
    int n = 6;
    constexpr int k = 8;
    constexpr struct s ks = {1, 2};
    constexpr int a = 1 + 2 * 3, b = a + k;
    constexpr int c = k + E + kg + cg + ks.b;
    constexpr int d = sizeof n + _Generic(n, int: 1, default: 2);
    constexpr struct s q = {.a = 1, .b = k};
    constexpr int arr[2] = {k, E};
    constexpr auto e = k + 1;
    constexpr int *p = 0;
    constexpr char str[] = "hi";
    if (a != 7 || b != 15 || c != 22 || d != 5 || q.b != 8) return 1;
    if (arr[0] != 8 || arr[1] != 5 || e != 9 || p != 0 || str[1] != 'i') return 2;
    return 0;
}
