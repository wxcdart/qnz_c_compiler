/* Wide string literal elements have wchar_t's (L) or char32_t's (U) sign. */
#include <stddef.h>
#include <stdio.h>

static int failures;
#define SAME(a, b) do { if ((a) != (b)) { printf("line %d failed\n", __LINE__); failures++; } } while (0)

int main(void) {
    volatile wchar_t w = (wchar_t)-1;
    int wide_signed = w < 0;
    const wchar_t *p = L"a";

    SAME(L"a"[0] - 98 < 0, wide_signed);
    SAME(*L"\xffffffff" < 0, wide_signed);
    SAME(p[0] - 98 < 0, wide_signed);
    SAME(U"a"[0] - 98 < 0, 0);
    SAME(*U"\xffffffff" < 0, 0);
    SAME(sizeof(L"ab"[0] + 0), sizeof(int));
    SAME(_Generic(L"a"[0] + 0, int: 1, unsigned: 0), wide_signed);
    SAME(_Generic(U"a"[0] + 0, int: 1, unsigned: 0), 0);
    SAME(_Generic(&*L"a", int *: 1, unsigned *: 0, default: 2), wide_signed);
    wchar_t copy[] = L"xy";
    SAME(copy[1], L'y');
    return failures != 0;
}
