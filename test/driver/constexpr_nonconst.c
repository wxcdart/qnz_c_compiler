static int f(void) { return 1; }

int main(void) {
    int n = 6;
    constexpr int a = n;
    constexpr int b = f();
    constexpr auto c = n + 1;
    return a + b + c;
}
