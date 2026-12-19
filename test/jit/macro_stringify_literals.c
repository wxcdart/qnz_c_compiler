#include <string.h>

#define SPELL(x) #x
#define ASSERT_EXPR(x) use((x), #x)
#define RAW "raw"

static int use(int condition, const char *spelling) {
    return condition != 0 || strcmp(spelling, "!\"reached\"");
}

int main(void) {
    return ASSERT_EXPR(!"reached") ||
           strcmp(SPELL("a  b\\c\"d"), "\"a  b\\\\c\\\"d\"") ||
           strcmp(SPELL('"'), "'\"'") ||
           strcmp(SPELL('\\'), "'\\\\'") ||
           strcmp(SPELL("".), "\"\".") ||
           strcmp(SPELL(RAW), "RAW");
}
