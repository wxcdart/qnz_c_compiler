#define CAT(a, b) a ## b
#define MAKE_U8(x) int x = 7;
#define DISPATCH(type, name) CAT(MAKE_, type)(name)
#define DEFER() CAT(MAKE_, U8)
DISPATCH(U8, generated)
CAT(MAKE_, U8)(direct)
DEFER() /* caller comment */ (nested)
#define ID(x) x
CAT(I, D)(CAT(4, 2))
CAT(I, D)(ID(5))
CAT(I, D)(")")
CAT(I, D)((')'))
#define A() B
#define B() A()
A()()
#define STOP(x) STOP(x)
CAT(ST, OP)(7)
CAT(MAKE_, U8)
