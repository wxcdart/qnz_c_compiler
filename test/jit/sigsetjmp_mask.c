/* Sprint 1542: the built-in <setjmp.h> had no sigsetjmp/siglongjmp. */
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>

static sigjmp_buf env;

__attribute__((noinline)) static int id(int v) { return v; }

__attribute__((noinline)) static void jump(int v) { siglongjmp(env, v); }

static int masked(void) {
    sigset_t now;
    sigprocmask(SIG_BLOCK, 0, &now);
    return sigismember(&now, SIGUSR1);
}

static int run(int save) {
    sigset_t block;
    sigemptyset(&block);
    sigaddset(&block, SIGUSR1);
    sigprocmask(SIG_UNBLOCK, &block, 0);
    int a = id(11), b = id(22), c = id(33), d = id(44), e = id(55), f = id(66);
    int got = sigsetjmp(env, save);
    if (got == 0) {
        sigprocmask(SIG_BLOCK, &block, 0);
        int x = id(a) + id(b), y = id(c) + id(d), z = id(e) + id(f);
        jump(x + y + z == 231 ? 7 : 8);
    }
    if (got != 7) return 1;
    if (a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 != 1001) return 2;
    return masked() == (save ? 0 : 1) ? 0 : 3;
}

int main(void) {
    int with = run(1), without = run(0);
    if (with || without) {
        printf("FAIL: %d %d\n", with, without);
        return 1;
    }
    printf("ok\n");
    return 0;
}
