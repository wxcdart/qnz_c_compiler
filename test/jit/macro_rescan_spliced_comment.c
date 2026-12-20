#define CAT(a, b) a ## b
#define MAKE_U8(name, value) static int name = value;
#define DEFER() CAT(MAKE_, U8)
DEFER() // the apparent invocation remains in the comment \
(ignored, 1)
(actual, 7)
DEFER()( // the apparent closing delimiter remains in the comment \
)
second, 42)
int main(void) { return actual != 7 || second != 42; }
