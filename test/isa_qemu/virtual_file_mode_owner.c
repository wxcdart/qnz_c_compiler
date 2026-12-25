/* Sprint 1228: verify Linux header ownership and the descriptor API types. */
#ifdef ZEROCC_FCHMOD_UNISTD_ONLY
#include <unistd.h>
__typeof__(&fchmod) must_not_be_declared;
#else
#ifdef ZEROCC_STAT_FIRST
#include <sys/stat.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_STAT_FIRST
#include <sys/stat.h>
#endif

_Static_assert(_Generic(&fchmod, int (*)(int, mode_t): 1, default: 0), "fchmod mode_t");
_Static_assert(_Generic(&fchown, int (*)(int, uid_t, gid_t): 1, default: 0), "fchown uid_t/gid_t");

#ifdef ZEROCC_CONFIGURED_FILE_MODE_RUNTIME
#include <errno.h>
#include <fcntl.h>

int main(int argc, char **argv) {
    if (argc != 2) return 10;
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) return 11;
    if (fchmod(fd, 0600)) return 12;
    if (fchown(fd, (uid_t)-1, (gid_t)-1)) return 13;
    if (close(fd)) return 14;
    if (fchmod(-1, 0600) != -1 || errno != EBADF) return 15;
    if (fchown(-1, (uid_t)-1, (gid_t)-1) != -1 || errno != EBADF) return 16;
    return 0;
}
#else
int main(void) { return 0; }
#endif
#endif
