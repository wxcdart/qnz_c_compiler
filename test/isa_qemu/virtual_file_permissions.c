/* Sprint 1230: Linux file permissions, creation and ownership header parity. */
#ifdef ZEROCC_STAT_FIRST
#include <sys/stat.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_STAT_FIRST
#include <sys/stat.h>
#endif

#define ZC_STAT_FILE(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name);
#define ZC_UNISTD_OWNER(ret, name, params) ZC_STAT_FILE(ret, name, params)
#include "../../src/zero_cc/core/virtual_headers_file_permissions.def"
#undef ZC_UNISTD_OWNER
#undef ZC_STAT_FILE

#ifdef ZEROCC_CONFIGURED_FILE_PERMISSIONS_RUNTIME
#include <errno.h>
#include <fcntl.h>

static int check_creation(int dir) {
    mode_t old = umask(0027);
    if (mkdirat(dir, "new-dir", 0777)) return 11;
    if (mkfifo("named-fifo", 0666)) return 12;
    if (mkfifoat(dir, "relative-fifo", 0666)) return 13;
    if (umask(old) != 0027) return 14;
    if (fchmodat(dir, "target", 0604, 0)) return 15;
    if (fchmodat(-1, "target", 0600, 0) != -1 || errno != EBADF) return 16;
    return 0;
}

static int check_ownership(int dir) {
    if (chown("target", (uid_t)-1, (gid_t)-1)) return 21;
    if (lchown("dangling", (uid_t)-1, (gid_t)-1)) return 22;
    if (fchownat(dir, "dangling", (uid_t)-1, (gid_t)-1, AT_SYMLINK_NOFOLLOW)) return 23;
    if (fchownat(dir, "dangling", (uid_t)-1, (gid_t)-1, 0) != -1 || errno != ENOENT) return 24;
    if (chown("missing", (uid_t)-1, (gid_t)-1) != -1 || errno != ENOENT) return 25;
    return 0;
}

int main(void) {
    int dir = open(".", O_RDONLY);
    if (dir < 0) return 10;
    int result = check_creation(dir);
    if (!result) result = check_ownership(dir);
    if (close(dir) && !result) return 26;
    return result;
}
#else
int main(void) { return 0; }
#endif
