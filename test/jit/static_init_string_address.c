/* Static string addresses share the symbolic atom but may end in a
 * relocation or a same-base integer difference. */
typedef __WCHAR_TYPE__ Wide;
typedef unsigned short Unit16;
struct Ref { const char *text; };

static const char *grouped = &("discard"[2]);
static const Wide *wide = &L"Digi"[1];
static const Unit16 *short_unit = &(u"byte"[2]);
static const char *embedded_nul = &"a\0z"[2];
static long distance = (&"differential-only"[5] - &"differential-only"[2]);
static struct Ref record = { &"record"[2] };

static char local(void) {
    static const char *s = "wider" + 2;
    return *s;
}

int main(void) {
    return *grouped != 's' || *wide != 'i' || *short_unit != 't' ||
           *embedded_nul != 'z' || distance != 3 || *record.text != 'c' ||
           local() != 'd';
}
