/* Sprint 1444: signal.h and poll.h names, musl signatures and layouts. */
#include <pthread.h>
#include <signal.h>
#include <poll.h>
#include <stdio.h>

#define SIG(name, ret, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name)

SIG(ppoll, int, (struct pollfd *, nfds_t, const struct timespec *, const sigset_t *));
SIG(kill, int, (pid_t, int));
SIG(killpg, int, (pid_t, int));
SIG(psiginfo, void, (const siginfo_t *, const char *));
SIG(psignal, void, (int, const char *));
SIG(pthread_kill, int, (pthread_t, int));
SIG(pthread_sigmask, int, (int, const sigset_t *, sigset_t *));
SIG(raise, int, (int));
SIG(sigaction, int, (int, const struct sigaction *, struct sigaction *));
SIG(sigaddset, int, (sigset_t *, int));
SIG(sigaltstack, int, (const stack_t *, stack_t *));
SIG(sigdelset, int, (sigset_t *, int));
SIG(sigemptyset, int, (sigset_t *));
SIG(sigfillset, int, (sigset_t *));
SIG(sighold, int, (int));
SIG(sigignore, int, (int));
SIG(siginterrupt, int, (int, int));
SIG(sigismember, int, (const sigset_t *, int));
SIG(sigpause, int, (int));
SIG(sigpending, int, (sigset_t *));
SIG(sigprocmask, int, (int, const sigset_t *, sigset_t *));
SIG(sigqueue, int, (pid_t, int, union sigval));
SIG(sigrelse, int, (int));
typedef void (*_zc_sig_fn_t)(int);
SIG(sigset, _zc_sig_fn_t, (int, _zc_sig_fn_t));
SIG(sigsuspend, int, (const sigset_t *));
SIG(sigtimedwait, int, (const sigset_t *, siginfo_t *, const struct timespec *));
SIG(sigwait, int, (const sigset_t *, int *));
SIG(sigwaitinfo, int, (const sigset_t *, siginfo_t *));

_Static_assert(sizeof(sigset_t) == 128, "sigset_t size");
_Static_assert(sizeof(siginfo_t) == 128, "siginfo_t size");

int main(void) {
#ifdef __x86_64__
    sigset_t set, old, pend;
    struct timespec ts = {0, 0};
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    int m1 = sigismember(&set, SIGUSR1);
    sigdelset(&set, SIGUSR1);
    int m2 = sigismember(&set, SIGUSR1);
    int r1 = sigprocmask(SIG_BLOCK, 0, &old);
    int r2 = sigpending(&pend);
    int r3 = ppoll(0, 0, &ts, 0);
    printf("%d %d %d %d %d\n", m1, m2, r1, r2, r3);
#endif
    return 0;
}
