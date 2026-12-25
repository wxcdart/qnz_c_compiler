/* Sprint 1220: path declarations and flag values do not require a linker provider. */
#ifdef ZEROCC_UNISTD_FIRST
#include <unistd.h>
#include <fcntl.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

_Static_assert(_Generic(&openat, int (*)(int, const char *, int, ...): 1, default: 0), "openat");
_Static_assert(_Generic(&faccessat, int (*)(int, const char *, int, int): 1, default: 0), "faccessat");
_Static_assert(_Generic(&fchdir, int (*)(int): 1, default: 0), "fchdir");
_Static_assert(_Generic(&link, int (*)(const char *, const char *): 1, default: 0), "link");
_Static_assert(_Generic(&linkat, int (*)(int, const char *, int, const char *, int): 1, default: 0), "linkat");
_Static_assert(_Generic(&readlinkat, ssize_t (*)(int, const char *, char *, size_t): 1, default: 0), "readlinkat");
_Static_assert(_Generic(&symlinkat, int (*)(const char *, int, const char *): 1, default: 0), "symlinkat");
_Static_assert(_Generic(&unlinkat, int (*)(int, const char *, int): 1, default: 0), "unlinkat");
_Static_assert(AT_FDCWD == -100 && AT_SYMLINK_NOFOLLOW == 0x100 && AT_REMOVEDIR == 0x200 &&
               AT_SYMLINK_FOLLOW == 0x400 && AT_EACCESS == 0x200, "Linux AT flags");

#ifdef ZEROCC_CONFIGURED_PATH_RUNTIME
/* The harness runs in a fresh working directory with fixture/emptydir. */
int main(void) {
    int dir = open("fixture", O_RDONLY);
    if (dir < 0) return 1;
    int file = openat(dir, "entry", O_CREAT | O_WRONLY | O_EXCL, 0600U);
    if (file < 0 || write(file, "Z", 1) != 1 || close(file)) return 2;
    if (link("fixture/entry", "fixture/legacy") || linkat(dir, "entry", dir, "relative", 0)) return 3;
    if (symlinkat("entry", dir, "named") || faccessat(dir, "named", F_OK, 0)) return 4;
    char target[6] = {0, 0, 0, 0, 0, '?'};
    if (readlinkat(dir, "named", target, 5) != 5 || target[0] != 'e' || target[4] != 'y' || target[5] != '?') return 5;
    if (readlinkat(dir, "missing", target, 5) != (ssize_t)-1) return 6;
    if (fchdir(dir) || unlinkat(AT_FDCWD, "entry", 0) || faccessat(dir, "named", F_OK, 0) == 0) return 7;
    file = openat(AT_FDCWD, "relative", O_RDONLY);
    char c = 0;
    if (file < 0 || read(file, &c, 1) != 1 || c != 'Z' || close(file)) return 8;
    if (unlinkat(dir, "legacy", 0) || unlinkat(dir, "relative", 0) || unlinkat(dir, "named", 0)) return 9;
    if (unlinkat(dir, "emptydir", AT_REMOVEDIR) || close(dir)) return 10;
    return 0;
}
#else
int main(void) { return 0; }
#endif
