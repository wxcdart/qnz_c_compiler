/* Built-in signal.h and pthread.h next to system headers that are not
 * built in (Sprint 1448): on a glibc host these pull glibc's own types. */
#define _GNU_SOURCE 1
#include <signal.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <sys/epoll.h>
#include <spawn.h>
#include <pthread.h>
#include <sched.h>
#include <ucontext.h>
#include <unistd.h>
#include <stdio.h>

int main(void) {
    sigset_t set;
    fd_set fds;
    struct timespec now = { 0, 0 };
    siginfo_t info;
    struct sigaction old;
    pid_t pid;
    int status = 0;

    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    if (sigismember(&set, SIGUSR1) != 1 || sigismember(&set, SIGUSR2) != 0)
        return 1;
    if (sigaction(SIGINT, 0, &old) != 0)
        return 2;
    FD_ZERO(&fds);
    if (pselect(0, &fds, 0, 0, &now, &set) != 0)
        return 3;
    pid = fork();
    if (pid == 0)
        _exit(7);
    if (pid < 0 || waitid(P_PID, (id_t)pid, &info, WEXITED | WNOWAIT) != 0)
        return 4;
    if (info.si_pid != pid || info.si_status != 7)
        return 5;
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 7)
        return 6;
    printf("host_header_signal_mix: ok\n");
    return 0;
}
