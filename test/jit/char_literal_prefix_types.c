/* Sprint 1072: `u8'x'` is unsigned char, `u'x'` is char16_t and `U'x'` is
 * char32_t (C23 6.4.4.4).  Returns the number of the first failed check. */
#include <uchar.h>
/* The host compiler builds the native suite in C17 mode, which has no `u8'x'`
 * or `auto`; those checks run when zerocc compiles this file. */
#ifdef __ZEROCC__
#define FF8 u8'\xff'
#define Z8 u8'z'
#else
#define FF8 255
#define Z8 'z'
#endif
#define CHECK(n, e) do { if (!(e)) return (n); } while (0)

int ga = u'\xffff', gb = FF8;
long long gc = U'\xffffffff';
double gd = U'\xffffffff';
unsigned ge[] = {U'x', u'y', Z8};
enum { BIG = U'\xffffffff' > 0, SMALL = u'a' - 98 < 0 };
struct B { char32_t x; long long y; } gs = {U'\xfffffffe', U'\xffffffff'};

int main(void) {
    CHECK(1, sizeof('a') == 4 && sizeof(u'a') == 2 && sizeof(U'a') == 4);
    CHECK(2, _Generic(u'a', char16_t: 1, default: 0) && _Generic(U'a', char32_t: 1, default: 0));
    CHECK(3, _Generic('a', int: 1, default: 0));
#ifdef __ZEROCC__
    CHECK(3, sizeof(u8'a') == 1 && _Generic(u8'a', unsigned char: 1, default: 0));
#endif
    CHECK(4, _Generic(+u'a', int: 1, default: 0) && sizeof(u'a' + 0) == 4);
    CHECK(5, ga == 65535 && gb == 255 && gc == 4294967295LL && gd == 4294967295.0);
    CHECK(6, ge[0] == 'x' && ge[1] == 'y' && ge[2] == 'z' && BIG == 1 && SMALL == 1);
    CHECK(7, gs.x == 4294967294u && gs.y == 4294967295LL);
    long long loc = U'\xffffffff';
    CHECK(8, loc == 4294967295LL && !(-1 < U'a') && -1 < u'a' && u'a' - 98 == -1);
#ifdef __ZEROCC__
    auto h = u'q';
#else
    char16_t h = u'q';
#endif
    CHECK(9, sizeof h == 2);
    switch (h) {
    case u'q': return 0;
    }
    return 10;
}
