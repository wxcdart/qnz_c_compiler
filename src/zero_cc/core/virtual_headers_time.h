#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_TIME_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_TIME_H

#include "zero_cc/core/virtual_headers_posix_stat_types.h"
#include "zero_cc/core/virtual_headers_posix_types.h"

/* Owns the virtual time.h and sys/time.h payloads (Sprint 1434). Feature
 * guards follow musl features.h; ARM time64 symbol names follow its __REDIR. */
#define ZC_TIME_BSD \
    "defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || " \
    "defined(_ALL_SOURCE) || (!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && " \
    "!defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))"
#define ZC_TIME_XSI ZC_TIME_BSD " || defined(_XOPEN_SOURCE)"
#define ZC_TIME_POSIX ZC_TIME_XSI " || defined(_POSIX_SOURCE) || defined(_POSIX_C_SOURCE)"

#define ZC_TIME_T64_MACRO \
    "#if " ZC_VIRTUAL_LINUX_ARM_TIME64 "\n#define __ZC_T64(name) __asm__(name)\n" \
    "#else\n#define __ZC_T64(name)\n#endif\n"

#define ZC_TIME_TIMESPEC \
    "#if " ZC_VIRTUAL_LINUX_LP64_STAT "\n" \
    ZC_VIRTUAL_LP64_TIMESPEC \
    "#elif " ZC_VIRTUAL_LINUX_ILP32_TIME64 "\n" \
    ZC_VIRTUAL_ILP32_TIMESPEC \
    "#else\n" \
    "typedef long time_t;\n" \
    "#endif\n"

static inline const char *zc_builtin_time_h(void) {
    return
        "#ifndef _TIME_H\n#define _TIME_H 1\n"
        ZC_TIME_TIMESPEC
        "#ifdef __linux__\n"
        "#if " ZC_TIME_BSD "\n"
        "#define __tm_gmtoff tm_gmtoff\n#define __tm_zone tm_zone\n"
        "#endif\n"
        "struct tm { int tm_sec; int tm_min; int tm_hour; int tm_mday; int tm_mon; int tm_year;\n"
        "  int tm_wday; int tm_yday; int tm_isdst; long __tm_gmtoff; const char *__tm_zone; };\n"
        "#else\n"
        "struct tm { int tm_sec; int tm_min; int tm_hour; int tm_mday; int tm_mon; int tm_year; int tm_wday; int tm_yday; int tm_isdst; };\n"
        "#endif\n"
        "#if " ZC_VIRTUAL_LINUX_ARM_TIME64 "\n"
        "time_t time(time_t *t) __asm__(\"__time64\");\n"
        "double difftime(time_t stop, time_t start) __asm__(\"__difftime64\");\n"
        "struct tm *gmtime(const time_t *t) __asm__(\"__gmtime64\");\n"
        "struct tm *localtime(const time_t *t) __asm__(\"__localtime64\");\n"
        "char *ctime(const time_t *t) __asm__(\"__ctime64\");\n"
        "#define CLOCK_REALTIME 0\n#define CLOCK_MONOTONIC 1\n"
        "int clock_gettime(int clk_id, struct timespec *tp) __asm__(\"__clock_gettime64\");\n"
        "int nanosleep(const struct timespec *rq, struct timespec *rm) __asm__(\"__nanosleep_time64\");\n"
        "struct tm *gmtime_r(const time_t *t, struct tm *buf) __asm__(\"__gmtime64_r\");\n"
        "struct tm *localtime_r(const time_t *t, struct tm *buf) __asm__(\"__localtime64_r\");\n"
        "#else\n"
        "time_t time(time_t *t);\n"
        "double difftime(time_t stop, time_t start);\n"
        "struct tm *gmtime(const time_t *t);\n"
        "struct tm *localtime(const time_t *t);\n"
        "char *ctime(const time_t *t);\n"
        "#if !(" ZC_VIRTUAL_LINUX_LP64_STAT ") && !(" ZC_VIRTUAL_LINUX_ILP32_TIME64 ")\n"
        "struct timespec { long tv_sec; long tv_nsec; };\n"
        "#endif\n"
        "#define CLOCK_REALTIME 0\n#define CLOCK_MONOTONIC 1\n"
        "int clock_gettime(int clk_id, struct timespec *tp);\n"
        "int nanosleep(const struct timespec *rq, struct timespec *rm);\n"
        "struct tm *gmtime_r(const time_t *t, struct tm *buf);\n"
        "struct tm *localtime_r(const time_t *t, struct tm *buf);\n"
        "#endif\n"
        "#ifdef __linux__\n"
        ZC_TIME_T64_MACRO
        "typedef __SIZE_TYPE__ size_t;\n"
        "#ifndef NULL\n#define NULL ((void*)0)\n#endif\n"
        "#ifndef __DEFINED_clock_t\ntypedef long clock_t;\n#define __DEFINED_clock_t\n#endif\n"
        "#define CLOCKS_PER_SEC 1000000L\n#define TIME_UTC 1\n"
        "clock_t clock(void);\n"
        "time_t mktime(struct tm *tm) __ZC_T64(\"__mktime64\");\n"
        "size_t strftime(char *s, size_t n, const char *f, const struct tm *tm);\n"
        "char *asctime(const struct tm *tm);\n"
        "int timespec_get(struct timespec *ts, int base) __ZC_T64(\"__timespec_get_time64\");\n"
        "#if " ZC_TIME_POSIX "\n"
        "#ifndef __DEFINED_clockid_t\ntypedef int clockid_t;\n#define __DEFINED_clockid_t\n#endif\n"
        "#ifndef __DEFINED_timer_t\ntypedef void *timer_t;\n#define __DEFINED_timer_t\n#endif\n"
        ZC_VIRTUAL_LINUX_PID_T
        "#ifndef __DEFINED_locale_t\ntypedef struct __locale_struct *locale_t;\n#define __DEFINED_locale_t\n#endif\n"
        "struct itimerspec { struct timespec it_interval; struct timespec it_value; };\n"
        "#define CLOCK_PROCESS_CPUTIME_ID 2\n#define CLOCK_THREAD_CPUTIME_ID 3\n"
        "#define CLOCK_MONOTONIC_RAW 4\n#define CLOCK_REALTIME_COARSE 5\n"
        "#define CLOCK_MONOTONIC_COARSE 6\n#define CLOCK_BOOTTIME 7\n"
        "#define CLOCK_REALTIME_ALARM 8\n#define CLOCK_BOOTTIME_ALARM 9\n"
        "#define CLOCK_SGI_CYCLE 10\n#define CLOCK_TAI 11\n#define TIMER_ABSTIME 1\n"
        "size_t strftime_l(char *s, size_t n, const char *f, const struct tm *tm, locale_t l);\n"
        "char *asctime_r(const struct tm *tm, char *buf);\n"
        "char *ctime_r(const time_t *t, char *buf) __ZC_T64(\"__ctime64_r\");\n"
        "void tzset(void);\n"
        "extern char *tzname[2];\n"
        "int clock_getres(clockid_t id, struct timespec *ts) __ZC_T64(\"__clock_getres_time64\");\n"
        "int clock_settime(clockid_t id, const struct timespec *ts) __ZC_T64(\"__clock_settime64\");\n"
        "int clock_nanosleep(clockid_t id, int flags, const struct timespec *rq, struct timespec *rm) __ZC_T64(\"__clock_nanosleep_time64\");\n"
        "int clock_getcpuclockid(pid_t pid, clockid_t *id);\n"
        "struct sigevent;\n"
        "int timer_create(clockid_t id, struct sigevent *ev, timer_t *timer);\n"
        "int timer_delete(timer_t timer);\n"
        "int timer_settime(timer_t timer, int flags, const struct itimerspec *value, struct itimerspec *old) __ZC_T64(\"__timer_settime64\");\n"
        "int timer_gettime(timer_t timer, struct itimerspec *value) __ZC_T64(\"__timer_gettime64\");\n"
        "int timer_getoverrun(timer_t timer);\n"
        "#endif\n"
        "#if " ZC_TIME_XSI "\n"
        "char *strptime(const char *s, const char *f, struct tm *tm);\n"
        "extern int daylight;\nextern long timezone;\nextern int getdate_err;\n"
        "struct tm *getdate(const char *s);\n"
        "#endif\n"
        "#if " ZC_TIME_BSD "\n"
        "int stime(const time_t *t) __ZC_T64(\"__stime64\");\n"
        "time_t timegm(struct tm *tm) __ZC_T64(\"__timegm_time64\");\n"
        "#endif\n"
        "#endif\n"
        "#endif\n";
}

static inline const char *zc_builtin_sys_time_h(void) {
    return
        "#ifndef _SYS_TIME_H\n#define _SYS_TIME_H 1\n"
        "#ifdef __linux__\n"
        ZC_TIME_TIMESPEC
        ZC_TIME_T64_MACRO
        /* musl suseconds_t is 64-bit on every time64 target. */
        "#ifndef __DEFINED_suseconds_t\n"
        "#if " ZC_VIRTUAL_LINUX_ILP32_TIME64 "\ntypedef long long suseconds_t;\n"
        "#else\ntypedef long suseconds_t;\n#endif\n#define __DEFINED_suseconds_t\n#endif\n"
        "#ifndef __DEFINED_struct_timeval\n"
        "#ifndef __timeval_defined\n#define __timeval_defined 1\n"
        "#ifndef __DEFINED_struct_timeval\n"
        "struct timeval { time_t tv_sec; suseconds_t tv_usec; };\n"
        "#define __DEFINED_struct_timeval\n#endif\n#endif\n"
        "#include <sys/select.h>\n"
        "#define __DEFINED_struct_timeval\n#endif\n"
        "#define ITIMER_REAL 0\n#define ITIMER_VIRTUAL 1\n#define ITIMER_PROF 2\n"
        "struct itimerval { struct timeval it_interval; struct timeval it_value; };\n"
        "int gettimeofday(struct timeval *tv, void *tz) __ZC_T64(\"__gettimeofday_time64\");\n"
        "int getitimer(int which, struct itimerval *value) __ZC_T64(\"__getitimer_time64\");\n"
        "int setitimer(int which, const struct itimerval *value, struct itimerval *old) __ZC_T64(\"__setitimer_time64\");\n"
        "int utimes(const char *file, const struct timeval tv[2]) __ZC_T64(\"__utimes_time64\");\n"
        "#if " ZC_TIME_BSD "\n"
        "struct timezone { int tz_minuteswest; int tz_dsttime; };\n"
        "int futimes(int fd, const struct timeval tv[2]) __ZC_T64(\"__futimes_time64\");\n"
        "int futimesat(int fd, const char *file, const struct timeval tv[2]) __ZC_T64(\"__futimesat_time64\");\n"
        "int lutimes(const char *file, const struct timeval tv[2]) __ZC_T64(\"__lutimes_time64\");\n"
        "int settimeofday(const struct timeval *tv, const struct timezone *tz) __ZC_T64(\"__settimeofday_time64\");\n"
        "int adjtime(const struct timeval *delta, struct timeval *old) __ZC_T64(\"__adjtime64\");\n"
        "#define timerisset(t) ((t)->tv_sec || (t)->tv_usec)\n"
        "#define timerclear(t) ((t)->tv_sec = (t)->tv_usec = 0)\n"
        "#define timercmp(s, t, op) ((s)->tv_sec == (t)->tv_sec ? \\\n"
        "    (s)->tv_usec op (t)->tv_usec : (s)->tv_sec op (t)->tv_sec)\n"
        "#define timeradd(s, t, a) (void)((a)->tv_sec = (s)->tv_sec + (t)->tv_sec, \\\n"
        "    ((a)->tv_usec = (s)->tv_usec + (t)->tv_usec) >= 1000000 && \\\n"
        "    ((a)->tv_usec -= 1000000, (a)->tv_sec++))\n"
        "#define timersub(s, t, a) (void)((a)->tv_sec = (s)->tv_sec - (t)->tv_sec, \\\n"
        "    ((a)->tv_usec = (s)->tv_usec - (t)->tv_usec) < 0 && \\\n"
        "    ((a)->tv_usec += 1000000, (a)->tv_sec--))\n"
        "#endif\n"
        "#else\n"
        "struct timeval { long tv_sec; long tv_usec; };\n"
        "int gettimeofday(struct timeval *tv, void *tz);\n"
        "int utimes(const char *file, const struct timeval *tv);\n"
        "#endif\n"
        "#endif\n";
}

#endif
