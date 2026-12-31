#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_SIGNAL_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_SIGNAL_H

#include "zero_cc/core/virtual_headers_posix_types.h"
#include "zero_cc/core/virtual_headers_time.h"

/* Owns the virtual signal.h and poll.h payloads (Sprint 1444). Feature
 * guards follow musl features.h; ARM time64 symbol names follow its __REDIR.
 * On a glibc host, headers that are not virtual (sys/wait.h, sys/select.h,
 * ucontext.h) pull glibc's bits/types after these, so the shared types use
 * glibc's include guards, in both orders (Sprint 1448). */
#define ZC_SIGNAL_SIGSET_T \
    "#ifndef __DEFINED_sigset_t\n" \
    "#ifndef ____sigset_t_defined\n#define ____sigset_t_defined\n" \
    "typedef struct { unsigned long __val[128/sizeof(long)]; } __sigset_t;\n" \
    "#endif\n" \
    "#ifndef __sigset_t_defined\n#define __sigset_t_defined 1\n" \
    "typedef __sigset_t sigset_t;\n" \
    "#endif\n" \
    "#define __DEFINED_sigset_t\n" \
    "#endif\n"

#define ZC_SIGNAL_PTHREAD_ATTR_T \
    "#ifndef __DEFINED_pthread_attr_t\n" \
    "typedef union { char __size[sizeof(long) == 8 ? 56 : 36]; long __align; } pthread_attr_t;\n" \
    "#define __DEFINED_pthread_attr_t\n" \
    "#endif\n"

#define ZC_SIGNAL_PTHREAD_T \
    "#ifndef __DEFINED_pthread_t\n" \
    "typedef unsigned long pthread_t;\n" \
    "#define __DEFINED_pthread_t\n" \
    "#endif\n"

static inline const char *zc_builtin_poll_h(void) {
    return
        "#ifndef _POLL_H\n#define _POLL_H 1\n"
        "struct pollfd { int fd; short events; short revents; };\n"
        "typedef unsigned long nfds_t;\n"
        "#define POLLIN     0x001\n#define POLLPRI    0x002\n"
        "#define POLLOUT    0x004\n#define POLLERR    0x008\n"
        "#define POLLHUP    0x010\n#define POLLNVAL   0x020\n"
        "#define POLLRDNORM 0x040\n#define POLLRDBAND 0x080\n"
        "#define POLLWRNORM 0x100\n#define POLLWRBAND 0x200\n"
        "#define POLLMSG    0x400\n#define POLLRDHUP  0x2000\n"
        "int poll(struct pollfd *fds, nfds_t nfds, int timeout);\n"
        "#ifdef __linux__\n"
        "#if " ZC_TIME_BSD "\n"
        ZC_TIME_TIMESPEC
        ZC_TIME_T64_MACRO
        ZC_SIGNAL_SIGSET_T
        "int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *tmo_p, const sigset_t *sigmask) __ZC_T64(\"__ppoll_time64\");\n"
        "#endif\n"
        "#endif\n"
        "#endif\n";
}

static inline const char *zc_builtin_signal_h(void) {
    return
        "#ifndef _SIGNAL_H\n#define _SIGNAL_H 1\n"
        "#define SIG_ERR  ((void (*)(int))-1)\n"
        "#define SIG_DFL  ((void (*)(int)) 0)\n"
        "#define SIG_IGN  ((void (*)(int)) 1)\n"
        "#define SIGINT 2\n#define SIGILL 4\n#define SIGABRT 6\n#define SIGBUS 7\n"
        "#define SIGFPE 8\n#define SIGSEGV 11\n#define SIGTERM 15\n"
        "typedef int sig_atomic_t;\n"
        "void (*signal(int signum, void (*handler)(int)))(int);\n"
        "int raise(int sig);\n"
        "#ifdef __linux__\n"
        ZC_TIME_T64_MACRO
        "#if " ZC_TIME_POSIX "\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        ZC_VIRTUAL_LINUX_PID_T
        ZC_VIRTUAL_LINUX_UID_T
        ZC_TIME_TIMESPEC
        ZC_SIGNAL_SIGSET_T
        ZC_SIGNAL_PTHREAD_T
        ZC_SIGNAL_PTHREAD_ATTR_T
        "#ifndef __DEFINED_clock_t\ntypedef long clock_t;\n#define __DEFINED_clock_t\n#endif\n"
        "#define SIGHUP 1\n#define SIGQUIT 3\n#define SIGTRAP 5\n#define SIGIOT SIGABRT\n"
        "#define SIGKILL 9\n#define SIGUSR1 10\n#define SIGUSR2 12\n#define SIGPIPE 13\n"
        "#define SIGALRM 14\n#define SIGSTKFLT 16\n#define SIGCHLD 17\n#define SIGCONT 18\n"
        "#define SIGSTOP 19\n#define SIGTSTP 20\n#define SIGTTIN 21\n#define SIGTTOU 22\n"
        "#define SIGURG 23\n#define SIGXCPU 24\n#define SIGXFSZ 25\n#define SIGVTALRM 26\n"
        "#define SIGPROF 27\n#define SIGWINCH 28\n#define SIGIO 29\n#define SIGPOLL 29\n"
        "#define SIGPWR 30\n#define SIGSYS 31\n#define SIGUNUSED SIGSYS\n#define _NSIG 65\n"
        "#define SIG_BLOCK 0\n#define SIG_UNBLOCK 1\n#define SIG_SETMASK 2\n"
        "#define SIG_HOLD ((void (*)(int)) 2)\n"
        "#define SA_NOCLDSTOP 1\n#define SA_NOCLDWAIT 2\n#define SA_SIGINFO 4\n"
        "#define SA_RESTORER 0x04000000\n#define SA_ONSTACK 0x08000000\n"
        "#define SA_RESTART 0x10000000\n#define SA_NODEFER 0x40000000\n"
        "#define SA_RESETHAND 0x80000000\n"
        "#define SI_ASYNCNL (-60)\n#define SI_TKILL (-6)\n#define SI_SIGIO (-5)\n"
        "#define SI_ASYNCIO (-4)\n#define SI_MESGQ (-3)\n#define SI_TIMER (-2)\n"
        "#define SI_QUEUE (-1)\n#define SI_USER 0\n#define SI_KERNEL 128\n"
        "#ifndef __stack_t_defined\n#define __stack_t_defined 1\n"
        "struct sigaltstack { void *ss_sp; int ss_flags; size_t ss_size; };\n"
        "typedef struct sigaltstack stack_t;\n"
        "#endif\n"
        "#ifndef ____sigval_t_defined\n#define ____sigval_t_defined\n"
        "union sigval { int sival_int; void *sival_ptr; };\n"
        "typedef union sigval __sigval_t;\n"
        "#endif\n"
        "#ifndef __siginfo_t_defined\n#define __siginfo_t_defined 1\n"
        "typedef struct {\n"
        "  int si_signo, si_errno, si_code;\n"
        "  union {\n"
        "    char __pad[128 - 2*sizeof(int) - sizeof(long)];\n"
        "    struct {\n"
        "      union {\n"
        "        struct { pid_t si_pid; uid_t si_uid; } __piduid;\n"
        "        struct { int si_timerid; int si_overrun; } __timer;\n"
        "      } __first;\n"
        "      union {\n"
        "        union sigval si_value;\n"
        "        struct { int si_status; clock_t si_utime, si_stime; } __sigchld;\n"
        "      } __second;\n"
        "    } __si_common;\n"
        "    struct {\n"
        "      void *si_addr; short si_addr_lsb;\n"
        "      union {\n"
        "        struct { void *si_lower; void *si_upper; } __addr_bnd;\n"
        "        unsigned si_pkey;\n"
        "      } __first;\n"
        "    } __sigfault;\n"
        "    struct { long si_band; int si_fd; } __sigpoll;\n"
        "    struct { void *si_call_addr; int si_syscall; unsigned si_arch; } __sigsys;\n"
        "  } __si_fields;\n"
        "} siginfo_t;\n"
        "#ifndef __sigevent_t_defined\n#define __sigevent_t_defined 1\n"
        "struct sigevent {\n"
        "  union sigval sigev_value;\n"
        "  int sigev_signo;\n"
        "  int sigev_notify;\n"
        "  union {\n"
        "    char __pad[64 - 2 * sizeof(int) - sizeof(union sigval)];\n"
        "    int sigev_notify_thread_id;\n"
        "    struct { void (*sigev_notify_function)(union sigval); pthread_attr_t *sigev_notify_attributes; } __sev_thread;\n"
        "  } __sev_fields;\n"
        "};\n"
        "typedef struct sigevent sigevent_t;\n"
        "#define sigev_notify_thread_id __sev_fields.sigev_notify_thread_id\n"
        "#define sigev_notify_function __sev_fields.__sev_thread.sigev_notify_function\n"
        "#define sigev_notify_attributes __sev_fields.__sev_thread.sigev_notify_attributes\n"
        "#endif\n"
        "#define si_pid     __si_fields.__si_common.__first.__piduid.si_pid\n"
        "#define si_uid     __si_fields.__si_common.__first.__piduid.si_uid\n"
        "#define si_status  __si_fields.__si_common.__second.__sigchld.si_status\n"
        "#define si_utime   __si_fields.__si_common.__second.__sigchld.si_utime\n"
        "#define si_stime   __si_fields.__si_common.__second.__sigchld.si_stime\n"
        "#define si_value   __si_fields.__si_common.__second.si_value\n"
        "#define si_addr    __si_fields.__sigfault.si_addr\n"
        "#define si_addr_lsb __si_fields.__sigfault.si_addr_lsb\n"
        "#define si_lower   __si_fields.__sigfault.__first.__addr_bnd.si_lower\n"
        "#define si_upper   __si_fields.__sigfault.__first.__addr_bnd.si_upper\n"
        "#define si_pkey    __si_fields.__sigfault.__first.si_pkey\n"
        "#define si_band    __si_fields.__sigpoll.si_band\n"
        "#define si_fd      __si_fields.__sigpoll.si_fd\n"
        "#define si_timerid __si_fields.__si_common.__first.__timer.si_timerid\n"
        "#define si_overrun __si_fields.__si_common.__first.__timer.si_overrun\n"
        "#define si_ptr     si_value.sival_ptr\n"
        "#define si_int     si_value.sival_int\n"
        "#define si_call_addr __si_fields.__sigsys.si_call_addr\n"
        "#define si_syscall __si_fields.__sigsys.si_syscall\n"
        "#define si_arch    __si_fields.__sigsys.si_arch\n"
        "#endif\n"
        "struct sigaction {\n"
        "  union { void (*sa_handler)(int); void (*sa_sigaction)(int, siginfo_t *, void *); } __sa_handler;\n"
        "  sigset_t sa_mask;\n"
        "  int sa_flags;\n"
        "  void (*sa_restorer)(void);\n"
        "};\n"
        "#define sa_handler   __sa_handler.sa_handler\n"
        "#define sa_sigaction __sa_handler.sa_sigaction\n"
        "int kill(pid_t pid, int sig);\n"
        "int sigemptyset(sigset_t *set);\n"
        "int sigfillset(sigset_t *set);\n"
        "int sigaddset(sigset_t *set, int signum);\n"
        "int sigdelset(sigset_t *set, int signum);\n"
        "int sigismember(const sigset_t *set, int signum);\n"
        "int sigprocmask(int how, const sigset_t *restrict set, sigset_t *restrict oldset);\n"
        "int sigsuspend(const sigset_t *mask);\n"
        "int sigaction(int sig, const struct sigaction *restrict act, struct sigaction *restrict oact);\n"
        "int sigpending(sigset_t *set);\n"
        "int sigwait(const sigset_t *restrict set, int *restrict sig);\n"
        "int sigwaitinfo(const sigset_t *restrict set, siginfo_t *restrict info);\n"
        "int sigtimedwait(const sigset_t *restrict set, siginfo_t *restrict info, const struct timespec *restrict timeout) __ZC_T64(\"__sigtimedwait_time64\");\n"
        "int sigqueue(pid_t pid, int sig, union sigval value);\n"
        "int pthread_sigmask(int how, const sigset_t *restrict set, sigset_t *restrict oldset);\n"
        "int pthread_kill(pthread_t thread, int sig);\n"
        "void psiginfo(const siginfo_t *pinfo, const char *s);\n"
        "void psignal(int sig, const char *s);\n"
        "#endif\n"
        "#if " ZC_TIME_XSI "\n"
        "#ifdef __aarch64__\n#define MINSIGSTKSZ 6144\n#define SIGSTKSZ 12288\n"
        "#else\n#define MINSIGSTKSZ 2048\n#define SIGSTKSZ 8192\n#endif\n"
        "#define SS_ONSTACK 1\n#define SS_DISABLE 2\n#define SS_AUTODISARM (1U << 31)\n"
        "int killpg(pid_t pgrp, int sig);\n"
        "int sigaltstack(const stack_t *restrict ss, stack_t *restrict oss);\n"
        "int sighold(int sig);\n"
        "int sigignore(int sig);\n"
        "int siginterrupt(int sig, int flag);\n"
        "int sigpause(int sig);\n"
        "int sigrelse(int sig);\n"
        "void (*sigset(int sig, void (*disp)(int)))(int);\n"
        "#endif\n"
        "#if " ZC_TIME_BSD "\n"
        "#define NSIG _NSIG\n"
        "typedef void (*sig_t)(int);\n"
        "typedef void (*sighandler_t)(int);\n"
        "void (*bsd_signal(int sig, void (*func)(int)))(int);\n"
        "int sigisemptyset(const sigset_t *set);\n"
        "int sigorset(sigset_t *dest, const sigset_t *left, const sigset_t *right);\n"
        "int sigandset(sigset_t *dest, const sigset_t *left, const sigset_t *right);\n"
        "#define SA_NOMASK SA_NODEFER\n#define SA_ONESHOT SA_RESETHAND\n"
        "#endif\n"
        "#else\n"
        "typedef void (*sighandler_t)(int);\n"
        "#endif\n"
        "#endif\n";
}

#endif
