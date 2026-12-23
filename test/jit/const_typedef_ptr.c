#include <stdio.h>

/* Sprint 1043 (OpenSSL apps/ca.c): a leading qualifier binds to a
 * pointer typedef as a whole (`const S *` is pointer to const char*,
 * not pointer to const char), and must not mutate the shared typedef
 * chain: later plain S elements stay assignable through. */
typedef char *S;

static const S *check(const S *ptr) { return ptr; }
const S *global_ptr;
static const char *const_char_ptr;

int main(void) {
    S row[6];
    char buf[8] = "abc";
    row[1] = buf;
    row[1][3] = 'd';
    row[1][4] = '\0';
    global_ptr = row;
    const_char_ptr = buf;
    int ok = row[1][3] == 'd' && check(row) == row &&
             global_ptr[1][0] == 'a' && const_char_ptr[1] == 'b';
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
