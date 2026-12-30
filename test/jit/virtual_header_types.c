/* Types musl declares in these headers (Sprint 1461), and the fd_set reached
 * through sys/types.h. */
#define _GNU_SOURCE 1
#include <sys/types.h>
#include <dirent.h>
#include <math.h>
#include <pwd.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

static time_t t;
static clock_t c;
static clockid_t cid;
static timer_t tid;
static useconds_t us;
static suseconds_t sus;
static id_t id;
static key_t key;
static fsblkcnt_t blocks;
static fsfilcnt_t files;
static pthread_t thread;
static pthread_attr_t attr;
static u_int8_t u8;
static u_int64_t u64;
static uint u;
static ulong ul;
static quad_t q;
static register_t reg;
static float_t ft;
static double_t dt;
static ino_t ino;
static gid_t gid;
static mode_t mode;

int main(void) {
    fd_set set;
    struct timeval zero = { 0, 0 };
    char *p;

    FD_ZERO(&set);
    FD_SET(1, &set);
    if (!FD_ISSET(1, &set) || FD_ISSET(2, &set))
        return 1;
    FD_CLR(1, &set);
    if (FD_ISSET(1, &set) || sizeof(fd_set) != 128)
        return 2;
#if defined(__x86_64__) /* the cross runtime has no select */
    if (select(0, 0, 0, 0, &zero) != 0)
        return 3;
#else
    (void)zero;
#endif
#if __SIZEOF_POINTER__ == 8 /* zero_rt mmap takes a 64-bit length on ILP32 */
    p = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return 4;
    p[0] = 1;
    if (munmap(p, 4096) != 0)
        return 5;
#else
    (void)p;
#endif
    if (sizeof(t) != 8 || sizeof(u64) != 8 || sizeof(q) != 8 || sizeof(u8) != 1)
        return 6;
    (void)c; (void)cid; (void)tid; (void)us; (void)sus; (void)id; (void)key;
    (void)blocks; (void)files; (void)thread; (void)attr; (void)u; (void)ul;
    (void)reg; (void)ft; (void)dt; (void)ino; (void)gid; (void)mode;
    printf("virtual_header_types: ok\n");
    return 0;
}
