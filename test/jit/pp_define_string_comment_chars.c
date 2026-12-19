#include <string.h>

#define URL_STR "http://example.com//a/*b*/"
#define CHAR_SLASH '/'

int main(void) {
    if (strcmp(URL_STR, "http://example.com//a/*b*/") != 0) return 1;
    if (CHAR_SLASH != '/') return 2;
    return 0;
}
