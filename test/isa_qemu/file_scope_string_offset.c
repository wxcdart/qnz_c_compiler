typedef __WCHAR_TYPE__ TestWide;
typedef unsigned short TestUtf16;

static const char *plain = "keep", *narrow = "abcd" + 2;
static const char *chained = (("abcdef" + 4) - 2);
static const char *closed = ("wxyz") + 1;
static const TestWide *wide = L"abcd" + 2;
static const TestUtf16 *utf16 = u"abcd" + 2;
static const unsigned char *byte = ((const unsigned char *)u"ab") + 2;
static const unsigned char *element = (const unsigned char *)(u"ab" + 1);

int main(void) {
    return *plain != 'k' || *narrow != 'c' || *chained != 'c' || *closed != 'x' ||
           *wide != L'c' || *utf16 != u'c' || *byte != 'b' || *element != 'b';
}
