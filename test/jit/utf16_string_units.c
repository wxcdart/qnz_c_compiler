#include <stddef.h>
#include <uchar.h>

struct row { char16_t text[4]; int tail; };
static const struct row record = { .text = u"ab", .tail = 6 };
static const char16_t rows[][4] = {u"ab", u"cd"};
static const char16_t *global_pointer = u"A\x0000\u03a9\U0001f642";
static const char16_t *global_offset = &u"abc"[1];
static const char16_t *global_add = u"abc" + 2;
static const char16_t global_array[] = u"A\x0000\u03a9\U0001f642";
static const char16_t global_braced[] = {u"xy"};
static const char16_t global_exact[2] = u"xy";

static int check_units(const char16_t *p) {
    return p[0] == 'A' && p[1] == 0 && p[2] == 0x03a9 &&
           p[3] == 0xd83d && p[4] == 0xde42 && p[5] == 0;
}

#define TEN u"0123456789"
static const char16_t long_text[] = TEN TEN TEN TEN TEN TEN TEN;

int main(void) {
    const char16_t *local_pointer = u"A\x0000Ω🙂";
    char16_t local_array[] = u"A\x0000Ω🙂";
    char16_t local_braced[6] = {u"xy"};
    static const char16_t *static_offset = u"abc" + 1;
    char16_t concat[] = "a" u"\u03a9" u"\U0001f642" "b";
    _Static_assert(sizeof(u"") == 2, "empty literal includes one UTF-16 unit");
    _Static_assert(sizeof(u"\U0001f642") == 6, "supplementary code point occupies two units");
    _Static_assert(sizeof(u"xy"[0]) == 2, "UTF-16 element width");
    _Static_assert(_Generic(u"x" + 0, char16_t *: 1, default: 0), "UTF-16 element type");
    _Static_assert(sizeof(global_array) == 12 && sizeof(local_array) == 12, "array inference");
    _Static_assert(sizeof(global_braced) == 6 && sizeof(rows) == 16, "braced array inference");
    _Static_assert(sizeof(concat) == 12 && sizeof(long_text) == 142, "concatenated lengths");
    _Static_assert(sizeof(U"xy") == 12 && sizeof(L"xy") == 3 * sizeof(wchar_t), "controls");

    if (!check_units(global_pointer) || !check_units(global_array) ||
        !check_units(local_pointer) || !check_units(local_array)) return 1;
    if (global_braced[1] != 'y' || global_braced[2] || global_exact[1] != 'y' ||
        local_braced[0] != 'x' || local_braced[5]) return 2;
    if (concat[0] != 'a' || concat[1] != 0x03a9 || concat[2] != 0xd83d ||
        concat[3] != 0xde42 || concat[4] != 'b' || concat[5]) return 3;
    if (*global_offset != 'b' || *global_add != 'c' || *static_offset != 'b' ||
        record.text[1] != 'b' || record.text[3] || record.tail != 6 ||
        rows[1][1] != 'd' || rows[1][3]) return 4;
    if (long_text[69] != '9' || long_text[70]) return 5;
    if (u"xy"[1] != 'y' || u"\xd83d"[0] != 0xd83d || "xy"[1] != 'y' ||
        U"xy"[1] != 'y' || L"xy"[1] != 'y') return 6;
    return 0;
}
