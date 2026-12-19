#include <stdio.h>
#include <string.h>

__attribute__((noinline))
static void trim_formatting(char *source) {
    char *target = source;
    char ch;
    while ((ch = *source++) != '\0') {
        if (ch == '\\' && *source == '\n')
            continue;
        if (ch == '\n' || ch == '\t')
            continue;
        *target++ = ch;
    }
    *target = '\0';
}

int main(void) {
    char buf[] = "/usr/share/terminfo";
    trim_formatting(buf);
    if (strcmp(buf, "/usr/share/terminfo") != 0) return 1;
    char buf2[] = "a\\\nb\tc\nd";
    trim_formatting(buf2);
    if (strcmp(buf2, "abcd") != 0) return 2;
    return 0;
}
