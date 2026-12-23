#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <pwd.h>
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

    /* Bundled musl limits.h, not the freestanding shim (Sprint 780):
     * SSIZE_MAX/HOST_NAME_MAX only exist in the physical header. */
    if (SSIZE_MAX != LONG_MAX || HOST_NAME_MAX != 255) return 11;
    if (PATH_MAX != 4096 || NAME_MAX != 255) return 12;

    /* Bundled musl inttypes.h (Sprint 780): PRIdMAX/strtoumax only
     * exist in the physical header. */
    uintmax_t (*fn_strtoumax)(const char *, char **, int) = strtoumax;
    if (!fn_strtoumax || fn_strtoumax("42", 0, 10) != 42) return 13;
    if (sizeof(PRIdMAX) < 2) return 14;

    /* Bundled musl string.h (Sprint 780): strndup/strsignal only
     * exist in the physical header; implicit declarations truncated
     * the returned pointer in sbase printf. */
    char *(*fn_strndup)(const char *, size_t) = strndup;
    char *dup = fn_strndup ? fn_strndup("abcdef", 3) : 0;
    if (!dup || strcmp(dup, "abc") != 0) return 15;
    free(dup);
    if (!strsignal(9)) return 16;

    if (major(makedev(8, 1)) != 8 || minor(makedev(8, 1)) != 1) return 17;

    /* Sprint 781 (nginx): BSD types from sys/types.h. */
    if (sizeof(u_char) != 1 || sizeof(u_short) != 2 || sizeof(u_int) != 4
        || sizeof(u_long) != sizeof(long)) return 18;
    caddr_t ca = (caddr_t)0;
    if (ca) return 19;
    struct passwd *(*fn_getpwnam)(const char *) = getpwnam;
    if (!fn_getpwnam) return 20;

    /* Use typed addresses and real calls through the bundled POSIX surface. */
    void (*begin_passwd)(void) = setpwent;
    struct passwd *(*next_passwd)(void) = getpwent;
    void (*end_passwd)(void) = endpwent;
    begin_passwd();
    struct passwd *first = next_passwd();
    if (!first) { end_passwd(); return 21; }
    uid_t first_uid = first->pw_uid;
    end_passwd();
    begin_passwd();
    first = next_passwd();
    int same_first = first && first->pw_uid == first_uid;
    end_passwd();
    if (!same_first) return 22;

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
