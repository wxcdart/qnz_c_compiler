#include <stdio.h>
#include <stddef.h>

struct Inner {
    int arr[5];
};

struct S {
    int tag;
    unsigned char buf[17];
    struct Inner inner;
};

static char static_check_buf[sizeof ((struct S *)0)->buf == 17 ? 1 : -1];
static char static_check_inner[sizeof ((struct S *)0)->inner.arr == 20 ? 1 : -1];
static char static_check_clit[sizeof (struct S){0}.buf == 17 ? 1 : -1];

int main(void) {
    struct S s = {0};
    struct S *sp = &s;
    unsigned char *tagp = (unsigned char *)&s.tag;

    size_t a = sizeof ((struct S *)(void *)(tagp - __builtin_offsetof(struct S, tag)))->buf;
    size_t b = sizeof ((struct S *)(void *)sp)->inner.arr;
    size_t c = sizeof (sp)->buf;
    size_t d = sizeof (struct S){0}.buf;

    if (a != 17 || b != 20 || c != 17 || d != 17) {
        fprintf(stderr, "FAIL: a=%zu b=%zu c=%zu d=%zu\n", a, b, c, d);
        return 1;
    }
    if (sizeof static_check_buf != 1 || sizeof static_check_inner != 1 ||
        sizeof static_check_clit != 1) {
        return 1;
    }
    printf("PASS: sizeof_paren_postfix_member\n");
    return 0;
}
