#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_SELECT_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_SELECT_H

#include "zero_cc/core/virtual_headers_alltypes.h"
#include "zero_cc/core/virtual_headers_signal.h"
#include "zero_cc/core/virtual_headers_time.h"

/* Owns the virtual sys/select.h payload (Sprint 1461). musl reaches it from
 * sys/types.h and sys/time.h. */
static inline const char *zc_builtin_sys_select_h(void) {
    return
        "#ifndef _SYS_SELECT_H\n#define _SYS_SELECT_H 1\n"
        "#ifdef __linux__\n"
        ZC_TIME_TIMESPEC
        ZC_TIME_T64_MACRO
        ZC_SIGNAL_SIGSET_T
        ZC_TYPE_TIME_T
        ZC_TYPE_SUSECONDS_T
        "#ifndef __timeval_defined\n#define __timeval_defined 1\n"
        "#ifndef __DEFINED_struct_timeval\n"
        "struct timeval { time_t tv_sec; suseconds_t tv_usec; };\n"
        "#define __DEFINED_struct_timeval\n#endif\n#endif\n"
        "#define FD_SETSIZE 1024\n"
        "typedef struct { unsigned long fds_bits[FD_SETSIZE / 8 / sizeof(long)]; } fd_set;\n"
        "#define FD_ZERO(s) do { unsigned long *__b = (s)->fds_bits; "
        "for (int __i = sizeof(fd_set) / sizeof(long); __i; __i--) *__b++ = 0; } while (0)\n"
        "#define FD_SET(d, s) ((s)->fds_bits[(d) / (8 * sizeof(long))] |= (1UL << ((d) % (8 * sizeof(long)))))\n"
        "#define FD_CLR(d, s) ((s)->fds_bits[(d) / (8 * sizeof(long))] &= ~(1UL << ((d) % (8 * sizeof(long)))))\n"
        "#define FD_ISSET(d, s) !!((s)->fds_bits[(d) / (8 * sizeof(long))] & (1UL << ((d) % (8 * sizeof(long)))))\n"
        "int select(int n, fd_set *__restrict rfds, fd_set *__restrict wfds, fd_set *__restrict efds, "
        "struct timeval *__restrict tv) __ZC_T64(\"__select_time64\");\n"
        "int pselect(int n, fd_set *__restrict rfds, fd_set *__restrict wfds, fd_set *__restrict efds, "
        "const struct timespec *__restrict ts, const sigset_t *__restrict mask) __ZC_T64(\"__pselect_time64\");\n"
        "#if defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || "
        "(!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "#define NFDBITS (8 * (int)sizeof(long))\n"
        "#endif\n"
        "#endif\n"
        "#endif\n";
}

#endif
