#include <setjmp.h>
typedef int (*Callback)(void);
static jmp_buf jb;
int main(int argc, char **argv) {
    (void)argv;
    int captured = argc;
    int nested(void) { return captured; }
    Callback cb = nested;
    if (setjmp(jb) == 0) return cb();
    return 0;
}
