enum E { E_ZERO = 0, E_OK = 42 };
typedef enum E Fn(int);

static Fn foo;
static Fn bar;
static enum E foo(int x) {
    return (enum E)(x + 1);
}
static enum E bar(int x) {
    return (enum E)(x + 2);
}

int main(void) {
    Fn *p = foo;
    Fn *q = bar;
    return (p(41) == E_OK && q(40) == E_OK && p != q) ? 0 : 1;
}
