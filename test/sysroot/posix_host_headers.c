#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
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

    /* Taking the address requires a real declaration; implicit calls alone
     * would let a missing fcntl prototype slip through. */
    int (*fn_fcntl)(int, int, ...) = fcntl;
    int fd = open(".", O_RDONLY | O_DIRECTORY);
    if (fd < 0) return 8;
    int flags = fn_fcntl(fd, F_GETFL);
    if (flags < 0 || fn_fcntl(fd, F_SETFL, flags) != 0 || close(fd) != 0) return 9;
    errno = 0;
    if (fn_fcntl(-1, F_GETFL) != -1 || errno != EBADF) return 10;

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
