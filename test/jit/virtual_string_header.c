#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Sprint 1175: the 17 formerly unresolved virtual <string.h> names
 * (ISO strcoll/strxfrm, the POSIX group, memccpy, and the GNU/BSD
 * group) are declared with musl signatures and feature visibility.
 * The default GNU dialect exposes all of them; the header-coverage
 * gate checks the strict/POSIX/XOPEN profiles and exact types. */
int main(void) {
    char buf[64];
    char small[8];
    char *end;
    char *dup;
    char *cursor;
    char tokens[] = "a,b,c";
    const char *found;
    int ok = 1;

    ok = ok && strcoll("a", "b") < 0 && strcoll("b", "a") > 0;
    ok = ok && strxfrm(buf, "abc", sizeof buf) == 3 && strcmp(buf, "abc") == 0;
    /* The _l names need a real locale object (no virtual locale.h
     * yet); their exact types are gated in header_coverage.py. */
    ok = ok && &strcoll_l != 0 && &strxfrm_l != 0 && &strerror_l != 0;

    end = stpcpy(buf, "ab");
    ok = ok && end == buf + 2 && strcmp(buf, "ab") == 0;
    end = stpncpy(buf, "cdef", 3);
    ok = ok && end == buf + 3 && strncmp(buf, "cde", 3) == 0;
    ok = ok && strnlen("abcd", 3) == 3 && strnlen("ab", 9) == 2;
    dup = strndup("hello", 3);
    ok = ok && dup != 0 && strcmp(dup, "hel") == 0;
    free(dup);

    found = memmem("a needle here", 13, "needle", 6);
    ok = ok && found != 0 && found[0] == 'n';
    ok = ok && memmem("abc", 3, "z", 1) == 0;
    end = memccpy(buf, "abxcd", 'x', 5);
    ok = ok && end == buf + 3 && strncmp(buf, "abx", 3) == 0;
    ok = ok && memccpy(buf, "abc", 'z', 3) == 0;

    ok = ok && strlcpy(small, "abcdefgh", sizeof small) == 8 &&
         strcmp(small, "abcdefg") == 0;
    ok = ok && strlcpy(small, "ab", sizeof small) == 2;
    ok = ok && strlcat(small, "cdefgh", sizeof small) == 8 &&
         strcmp(small, "abcdefg") == 0;

    cursor = tokens;
    ok = ok && strcmp(strsep(&cursor, ","), "a") == 0;
    ok = ok && strcmp(strsep(&cursor, ","), "b") == 0;
    ok = ok && strcmp(strsep(&cursor, ","), "c") == 0 && cursor == 0;

    strcpy(buf, "secret");
    explicit_bzero(buf, 7);
    ok = ok && buf[0] == 0 && buf[5] == 0 && buf[6] == 0;

    /* musl strerror_r is the XSI int form; the glibc-linked default
     * AOT route binds the GNU char* form, so only its address is
     * taken here. Exact type is gated on virtual+bundled routes. */
    ok = ok && &strerror_r != 0;
    ok = ok && strsignal(2) != 0 && strsignal(2)[0] != 0;

    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
