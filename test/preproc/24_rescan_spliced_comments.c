#define F(x) int x = 7;
#define D() F
D() // genuine comment, including its next physical line \
(nested)

#define CAT(a, b) a ## b
#define MAKE_U8(name) int name = 7;
#define DEFER() CAT(MAKE_, U8)
DEFER() // first splice \
(ignored) // second splice \
(also_ignored)
(actual)
DEFER() // not spliced: the next source line is live
(ordinary)
CAT(MAKE_, U8) /* ordinary block comment */ (block)

#define ID(x) x
CAT(I, D)( // even a closing parenthesis here stays in the comment \
)
42)
CAT(I, D)( // commas, parentheses, quotes on the next line are ignored \
), " text (
(43))
ID( // direct invocation parser must skip the same spliced comment \
)
44)
int source_line = __LINE__;
