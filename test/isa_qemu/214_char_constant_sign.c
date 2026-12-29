/* Character constants take their signedness from the target, in #if and out. */
#include <stddef.h>
#include <stdio.h>

static int failures;
#define SAME(a, b) do { if ((a) != (b)) { printf("line %d failed\n", __LINE__); failures++; } } while (0)

int main(void) {
    volatile wchar_t w = (wchar_t)-1;
    volatile char c = (char)-1;
    int wide_signed = w < 0, char_signed = c < 0;

#if L'a' - 98 < 0
    SAME(wide_signed, 1);
#else
    SAME(wide_signed, 0);
#endif
#if -1 < L'a'
    SAME(wide_signed, 1);
#else
    SAME(wide_signed, 0);
#endif
#if 'a' - 98 < 0
    SAME(char_signed, 1);
#else
    SAME(char_signed, 0);
#endif
#if u'a' - 98 < 0 || !(U'a' - 98 > 0)
    failures++;
#endif

    SAME(L'\xffffffff' < 0, wide_signed);
    SAME(L'a' - 98 < 0, wide_signed);
    static int folded = L'\xffffffff' < 0;
    SAME(folded, wide_signed);
    _Static_assert((L'a' - 98 < 0) == ((wchar_t)-1 < 0), "constant");
    SAME('a' - 98 < 0, 1);
    return failures != 0;
}
