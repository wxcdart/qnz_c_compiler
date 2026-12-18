#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int main(void) {
    time_t epoch = 0;
    struct tm utc;
    if (gmtime_r(&epoch, &utc) != &utc || utc.tm_gmtoff != 0) return 1;
    if (!environ || sysconf(_SC_OPEN_MAX) < 1) return 2;

    struct winsize ws;
    errno = 0;
    if (ioctl(-1, TIOCGWINSZ, &ws) != -1 || errno != EBADF) return 3;

    struct pollfd bad = {.fd = 1073741824, .events = POLLIN};
    if (poll(&bad, 1, 0) != 1 || !(bad.revents & POLLNVAL)) return 4;

    struct stat info;
    if (stat(".", &info)) return 5;
    if (setenv("ZEROCC_SYSROOT_TEST", "1", 1) != 0) return 6;
    FILE *(*fn_fdopen)(int, const char *) = fdopen;
    char *(*fn_mkdtemp)(char *) = mkdtemp;
    if (!fn_fdopen || !fn_mkdtemp) return 7;
    return info.st_atim.tv_nsec < 0 || info.st_atim.tv_nsec > 999999999
        || info.st_mtim.tv_nsec < 0 || info.st_mtim.tv_nsec > 999999999
        || info.st_ctim.tv_nsec < 0 || info.st_ctim.tv_nsec > 999999999;
}
