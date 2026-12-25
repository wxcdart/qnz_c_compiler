/* Sprint 1224: compile both unistd routes against the descriptor API tables. */
#ifdef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif

_Static_assert(sizeof(off_t) == 8, "Linux file offset width");
#define ZC_UNISTD_FD(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name);
#include "../../src/zero_cc/core/virtual_headers_unistd_fd.def"
#undef ZC_UNISTD_FD
#define ZC_UNISTD_CONFIG(name, value) _Static_assert((name) == (value), #name);
#include "../../src/zero_cc/core/virtual_headers_unistd_config.def"
#undef ZC_UNISTD_CONFIG

#ifdef ZEROCC_CONFIGURED_UNISTD_FD_RUNTIME
#include <errno.h>
#include <fcntl.h>
#include <string.h>

static int check_descriptors(void) {
    int fds[2];
    char ch = 0;
    if (pipe2(fds, O_NONBLOCK)) return 1;
    if (read(fds[0], &ch, 1) != -1 || errno != EAGAIN) return 2;
    if (dup3(fds[0], fds[0], 0) != -1 || errno != EINVAL) return 3;
    int copy = dup(fds[1]);
    if (copy < 0 || dup3(fds[0], copy, 0) != copy) return 4;
    if (write(fds[1], "Z", 1) != 1 || read(copy, &ch, 1) != 1 || ch != 'Z') return 5;
    if (fpathconf(copy, _PC_PIPE_BUF) != 4096) return 6;
    if (posix_close(copy, POSIX_CLOSE_RESTART) || read(copy, &ch, 1) != -1 || errno != EBADF) return 7;
    if (close(fds[0]) || close(fds[1])) return 8;
    return 0;
}

static int check_terminal(const char *expected) {
    char buf[128];
    const char *terminal = ttyname(STDIN_FILENO);
    if (!terminal || strcmp(terminal, expected)) return 9;
    if (ttyname_r(STDIN_FILENO, buf, sizeof(buf)) || strcmp(buf, expected)) return 10;
    if (ttyname_r(STDIN_FILENO, buf, 1) != ERANGE) return 11;
    if (ttyname(-1) || errno != EBADF || ttyname_r(-1, buf, sizeof(buf)) != EBADF) return 12;
    return 0;
}

static int check_configuration(void) {
    char buf[64];
    static const char expected[] = "/bin:/usr/bin";
    if (confstr(_CS_PATH, buf, sizeof(buf)) != sizeof(expected) || strcmp(buf, expected)) return 13;
    if (confstr(_CS_PATH, 0, 0) != sizeof(expected)) return 14;
    if (confstr(_CS_PATH, buf, 3) != sizeof(expected) || strcmp(buf, "/b")) return 15;
    if (confstr(-1, buf, sizeof(buf)) || errno != EINVAL) return 16;
    return 0;
}

static int check_file(const char *path) {
    static const off_t large = (off_t)0x100000002LL;
    char buf[8] = {0};
    int file = open(path, O_CREAT | O_EXCL | O_RDWR, 0600U);
    if (file < 0 || write(file, "actual", 6) != 6) return 17;
    if (pathconf(path, _PC_NAME_MAX) != 255 || fpathconf(file, _PC_NAME_MAX) != 255) return 18;
    if (pathconf(path, -1) != -1 || errno != EINVAL) return 19;
    if (truncate(path, large) || lseek(file, 0, SEEK_END) != large) return 20;
    if (truncate(path, (off_t)2) || lseek(file, 0, SEEK_SET)) return 21;
    if (read(file, buf, sizeof(buf)) != 2 || strcmp(buf, "ac")) return 22;
    if (close(file) || unlink(path)) return 23;
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 3) return 24;
    int rc = check_descriptors();
    if (!rc) rc = check_terminal(argv[1]);
    if (!rc) rc = check_configuration();
    if (!rc) rc = check_file(argv[2]);
    return rc;
}
#else
int main(void) { return 0; }
#endif
