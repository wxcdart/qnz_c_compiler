/* Sprint 1434: time.h and sys/time.h names, musl signatures and layouts. */
#include <stdio.h>
#include <sys/time.h>
#include <time.h>

#define SIG(name, ret, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name)
SIG(clock, clock_t, (void));
SIG(mktime, time_t, (struct tm *));
SIG(strftime, size_t, (char *, size_t, const char *, const struct tm *));
SIG(strftime_l, size_t, (char *, size_t, const char *, const struct tm *, locale_t));
SIG(asctime, char *, (const struct tm *));
SIG(asctime_r, char *, (const struct tm *, char *));
SIG(ctime_r, char *, (const time_t *, char *));
SIG(timespec_get, int, (struct timespec *, int));
SIG(tzset, void, (void));
SIG(clock_getres, int, (clockid_t, struct timespec *));
SIG(clock_settime, int, (clockid_t, const struct timespec *));
SIG(clock_nanosleep, int, (clockid_t, int, const struct timespec *, struct timespec *));
SIG(clock_getcpuclockid, int, (pid_t, clockid_t *));
SIG(timer_create, int, (clockid_t, struct sigevent *, timer_t *));
SIG(timer_delete, int, (timer_t));
SIG(timer_settime, int, (timer_t, int, const struct itimerspec *, struct itimerspec *));
SIG(timer_gettime, int, (timer_t, struct itimerspec *));
SIG(timer_getoverrun, int, (timer_t));
SIG(strptime, char *, (const char *, const char *, struct tm *));
SIG(getdate, struct tm *, (const char *));
SIG(stime, int, (const time_t *));
SIG(timegm, time_t, (struct tm *));
SIG(gettimeofday, int, (struct timeval *, void *));
SIG(getitimer, int, (int, struct itimerval *));
SIG(setitimer, int, (int, const struct itimerval *, struct itimerval *));
SIG(utimes, int, (const char *, const struct timeval [2]));
SIG(futimes, int, (int, const struct timeval [2]));
SIG(futimesat, int, (int, const char *, const struct timeval [2]));
SIG(lutimes, int, (const char *, const struct timeval [2]));
SIG(settimeofday, int, (const struct timeval *, const struct timezone *));
SIG(adjtime, int, (const struct timeval *, struct timeval *));

/* musl keeps a 16-byte timeval on 32-bit time64 targets too. */
_Static_assert(sizeof(struct timeval) == 16, "timeval size");
_Static_assert(sizeof(struct itimerval) == 32, "itimerval size");
_Static_assert(sizeof(suseconds_t) == 8, "suseconds_t size");

int main(void) {
    struct timeval a = {5, 900000}, b = {2, 200000}, sum, diff;
    timeradd(&a, &b, &sum);
    timersub(&b, &a, &diff);
    printf("%ld %ld %ld %ld %d\n", (long)sum.tv_sec, (long)sum.tv_usec,
           (long)diff.tv_sec, (long)diff.tv_usec, (int)timercmp(&a, &b, >));
/* Only the x86-64 route links a libc; the other targets check signatures. */
#ifdef __x86_64__
    struct { struct timeval tv; unsigned guard[4]; } s = {{0, 0}, {1, 2, 3, 4}};
    struct timespec res;
    struct itimerval it;
    struct tm tm = {0};
    char buf[64], line[64];
    int ok = gettimeofday(&s.tv, 0);
    printf("%d %d %u\n", ok, s.tv.tv_sec > 1000000000, s.guard[0] + s.guard[1] + s.guard[2] + s.guard[3]);
    printf("%d %d\n", clock_getres(CLOCK_MONOTONIC, &res), getitimer(ITIMER_REAL, &it));
    tm.tm_year = 126; tm.tm_mon = 11; tm.tm_mday = 30; tm.tm_hour = 12;
    time_t t = timegm(&tm);
    printf("%lld %d\n", (long long)t, tm.tm_wday);
    strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    printf("%s %s", buf, asctime_r(&tm, line));
#endif
    return 0;
}
