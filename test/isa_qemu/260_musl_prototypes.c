/* Sprint 1507: built-in header prototypes match musl, so a program that repeats
 * a standard declaration compiles, and threads.h coexists with pthread.h. */
#define _GNU_SOURCE
#include <pthread.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <threads.h>
#include <unistd.h>

extern int setvbuf(FILE *, char *, int, size_t);
extern void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
extern ssize_t readlink(const char *, char *, size_t);
extern void *sbrk(intptr_t);
extern int getopt(int, char *const *, const char *);
extern int chmod(const char *, mode_t);
extern int mkdir(const char *, mode_t);
extern int ioctl(int, int, ...);
extern int getpwnam_r(const char *, struct passwd *, char *, size_t, struct passwd **);
extern int getpwuid_r(uid_t, struct passwd *, char *, size_t, struct passwd **);
extern int thrd_sleep(const struct timespec *, struct timespec *);
extern int cnd_timedwait(cnd_t *, mtx_t *, const struct timespec *);

static int up(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int main(void) {
    int v[] = {4, 1, 3, 2};
    qsort(v, 4, sizeof v[0], up);
    printf("%d%d%d%d\n", v[0], v[1], v[2], v[3]);
    return 0;
}
