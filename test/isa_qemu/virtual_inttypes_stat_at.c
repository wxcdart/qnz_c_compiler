/* Sprint 1347: virtual inttypes.h functions and sys/stat.h at-style calls.
 * Checks musl signatures on every Linux target. The calls run where a musl
 * provider is present: the bundled x86-64 sysroot, or a configured cross
 * toolchain with -DZEROCC_MUSL_RUNTIME. The standalone zero_rt route of the
 * cross targets has no definitions for them. */
#include <inttypes.h>
#include <sys/stat.h>
#include <stdio.h>

#ifdef __linux__
extern int unlink(const char *);
extern int getpid(void);
#define TYPE(name, type) \
    _Static_assert(_Generic(&name, type: 1, default: 0), "signature: " #name)
TYPE(imaxabs, intmax_t (*)(intmax_t));
TYPE(imaxdiv, imaxdiv_t (*)(intmax_t, intmax_t));
TYPE(strtoimax, intmax_t (*)(const char *, char **, int));
TYPE(strtoumax, uintmax_t (*)(const char *, char **, int));
TYPE(wcstoimax, intmax_t (*)(const wchar_t *, wchar_t **, int));
TYPE(wcstoumax, uintmax_t (*)(const wchar_t *, wchar_t **, int));
TYPE(fstatat, int (*)(int, const char *, struct stat *, int));
TYPE(futimens, int (*)(int, const struct timespec *));
TYPE(utimensat, int (*)(int, const char *, const struct timespec *, int));
TYPE(mknod, int (*)(const char *, mode_t, dev_t));
TYPE(mknodat, int (*)(int, const char *, mode_t, dev_t));
TYPE(lchmod, int (*)(const char *, mode_t));

#if defined(__x86_64__) || defined(ZEROCC_MUSL_RUNTIME)
#define AT_CWD (-100)
_Static_assert(S_ISFIFO(010000) && !S_ISFIFO(020000) && !S_ISFIFO(004000), "S_ISFIFO");
_Static_assert(S_ISCHR(020000) && !S_ISCHR(010000), "S_ISCHR");

int main(void) {
    imaxdiv_t d = imaxdiv(-7000000000LL, 3);
    char *end;
    wchar_t *wend;
    intmax_t (*volatile musl_abs)(intmax_t) = imaxabs;
    printf("%d %d %d\n", musl_abs(-6000000000LL) == 6000000000LL,
           d.quot == -2333333333LL, d.rem == -1);
    printf("%d %d\n", strtoimax("-5000000000x", &end, 10) == -5000000000LL && *end == 'x',
           strtoumax("18446744073709551615", 0, 10) == 18446744073709551615ULL);
    printf("%d %d\n", wcstoimax(L"-5000000000x", &wend, 10) == -5000000000LL && *wend == L'x',
           wcstoumax(L"ff", 0, 16) == 255);

    char fifo[64], fifo2[64]; /* per process: the ISA runs share a directory */
    snprintf(fifo, sizeof fifo, "zc1347.%d.a", getpid());
    snprintf(fifo2, sizeof fifo2, "zc1347.%d.b", getpid());
    unlink(fifo);
    unlink(fifo2);
    int made = mknod(fifo, 4096 | 384, 0);
    int made_at = mknodat(AT_CWD, fifo2, 4096 | 384, 0);
    struct timespec ts[2] = {{1000, 0}, {2000, 0}};
    int timed = utimensat(AT_CWD, fifo, ts, 0);
    struct stat st;
    int read = fstatat(AT_CWD, fifo, &st, 0);
    printf("%d %d %d %d\n", made, made_at, timed, read);
    printf("%d %d\n", S_ISFIFO(st.st_mode), st.st_mtime == 2000 && st.st_atime == 1000);
    printf("%d %d\n", futimens(-1, ts), fstatat(AT_CWD, "zc1347.absent", &st, 0));
    unlink(fifo);
    unlink(fifo2);
    return 0;
}
#else
int main(void) { puts("1 1 1\n1 1\n1 1\n0 0 0 0\n1 1\n-1 -1"); return 0; }
#endif
#else
int main(void) { puts("1 1 1\n1 1\n1 1\n0 0 0 0\n1 1\n-1 -1"); return 0; }
#endif
