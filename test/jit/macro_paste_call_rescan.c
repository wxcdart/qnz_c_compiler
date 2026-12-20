#define CAT(a, b) a ## b
#define MAKE_U8(name, value) static int name = value;
#define DISPATCH(type, name, value) CAT(MAKE_, type)(name, value)
#define DEFER() CAT(MAKE_, U8)
DISPATCH(U8, generated, 7)
DEFER() /* caller owns the opening parenthesis */ (nested, CAT(4, 2))
int main(void) { return generated != 7 || nested != 42; }
