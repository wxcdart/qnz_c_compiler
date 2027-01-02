/* Sprint 1608: Darwin native smoke fixture (startup shapes).
 *
 * Constructor/destructor priority order through
 * __mod_init_func/__mod_term_func (Sprint 1596) and the dyld LC_MAIN
 * entry contract main(argc, argv, envp): run.py passes one argument
 * and ZC_DARWIN_SMOKE in the environment and compares stdout exactly,
 * so a missing ctor, a reordered dtor, or a garbage argc/envp fails.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int order[4];
static int order_n;

__attribute__((constructor(101))) static void ctor_first(void) {
    order[order_n++] = 1;
    puts("ctor1");
}

__attribute__((constructor(102))) static void ctor_second(void) {
    order[order_n++] = 2;
    puts("ctor2");
}

__attribute__((destructor(102))) static void dtor_second(void) {
    puts("dtor2");
}

__attribute__((destructor(101))) static void dtor_first(void) {
    puts("dtor1");
}

int main(int argc, char **argv, char **envp) {
    const char *env = getenv("ZC_DARWIN_SMOKE");
    int envp_seen = 0;
    if (envp) {
        for (int i = 0; envp[i]; i++)
            if (strncmp(envp[i], "ZC_DARWIN_SMOKE=", 16) == 0)
                envp_seen = 1;
    }
    printf("main argc=%d arg=%s env=%s envp=%d order=%d%d\n",
           argc, argc > 1 ? argv[1] : "(none)",
           env ? env : "(none)", envp_seen,
           order_n > 0 ? order[0] : 0, order_n > 1 ? order[1] : 0);
    if (argc != 2 || strcmp(argv[1], "hello") != 0) return 1;
    if (!env || strcmp(env, "native") != 0 || !envp_seen) return 2;
    if (order_n != 2 || order[0] != 1 || order[1] != 2) return 3;
    return 0;
}
