#define SPELL(x) #x
#define ASSERT_EXPR(x) use((x), #x)
#define RAW "raw"
const char *a = SPELL(!"reached");
const char *b = SPELL("a  b\\c\"d");
const char *c = SPELL('"');
const char *d = SPELL('\\');
const char *e = SPELL(L"wide\\value" u8"utf8");
const char *f = SPELL(RAW);
int verify(void) { return ASSERT_EXPR(!"reached"); }
