/* mmap, mprotect and munmap, with a page-offset file mapping (Sprint 1462). */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void) {
    char buf[64];
    char *p, *q;
    int fd;

    p = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return 1;
    p[0] = 1;
    p[8191] = 2;
    if (mprotect(p, 8192, PROT_READ) != 0 || p[0] + p[8191] != 3)
        return 2;
    if (munmap(p, 8192) != 0)
        return 3;
    if (mmap(0, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 1) != MAP_FAILED)
        return 4;

    fd = open("/proc/self/exe", O_RDONLY);
    if (fd < 0 || lseek(fd, 4096, SEEK_SET) != 4096 || read(fd, buf, sizeof(buf)) != sizeof(buf))
        return 5;
    q = mmap(0, sizeof(buf), PROT_READ, MAP_PRIVATE, fd, 4096);
    if (q == MAP_FAILED || memcmp(q, buf, sizeof(buf)) != 0)
        return 6;
    if (munmap(q, sizeof(buf)) != 0 || close(fd) != 0)
        return 7;
    puts("rt_mmap_offset: ok");
    return 0;
}
