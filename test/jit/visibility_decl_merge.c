/*
 * visibility_decl_merge.c - Sprint 1526 regression (Joint 6.1 remainder).
 *
 * Sprint 1505 landed the visibility attribute, ZIR qualifiers, ELF
 * st_other, and text directives, but declaration merging was silent-wrong
 * vs GCC: an extern variable's visibility was not inherited by its
 * definition, a visibility declaration after the definition was ignored,
 * conflicting explicit values silently took the new one, and both
 * #pragma GCC visibility push/pop and [[gnu::visibility(...)]] were
 * ignored. Symbol-level checks live in the driver gates; this test pins
 * that every shape compiles and runs in JIT and AOT.
 */
#include <stdio.h>

extern __attribute__((visibility("protected"))) int vis_var;
int vis_var = 10;

int vis_fn(void) { return 10; }
__attribute__((visibility("hidden"))) int vis_fn(void);

#pragma GCC visibility push(hidden)
int pragma_fn(void) { return 10; }
#pragma GCC visibility pop

[[gnu::visibility("hidden")]] int gnu_fn(void) { return 10; }

int main(void) {
    int got = vis_var + vis_fn() + pragma_fn() + gnu_fn();
    if (got != 40) {
        printf("FAIL visibility_decl_merge got %d want 40\n", got);
        return 1;
    }
    printf("PASS visibility_decl_merge\n");
    return 0;
}
