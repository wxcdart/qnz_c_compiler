/* Sprint 1222: compile-only in the raw corpus; each runtime case uses musl. */
#ifndef ZEROCC_STDIO_V_TEST
#define ZEROCC_STDIO_V_TEST 0
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#endif
#include <stdarg.h>
#include <stdio.h>

#if ZEROCC_STDIO_V_TEST == 0 || ZEROCC_STDIO_V_TEST == 1
_Static_assert(_Generic(&vsscanf, int (*)(const char *, const char *, va_list): 1, default: 0), "vsscanf");
#endif
#if ZEROCC_STDIO_V_TEST == 0 || ZEROCC_STDIO_V_TEST == 2
_Static_assert(_Generic(&vdprintf, int (*)(int, const char *, va_list): 1, default: 0), "vdprintf");
#endif
#if ZEROCC_STDIO_V_TEST == 0 || ZEROCC_STDIO_V_TEST == 3
_Static_assert(_Generic(&vasprintf, int (*)(char **, const char *, va_list): 1, default: 0), "vasprintf");
#endif

#if !defined(ZEROCC_CONFIGURED_STDIO_V_RUNTIME)
int main(void) { return 0; }
#elif ZEROCC_STDIO_V_TEST == 1
#include <string.h>

static int parse(const char *source, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsscanf(source, fmt, ap);
    va_end(ap);
    return n;
}

int main(void) {
    int i = 0;
    long long big = 0;
    double f = 0;
    char s[8] = {0};
    int n = parse("-17 1234567890123 6.25 label", "%d %lld %lf %7s", &i, &big, &f, s);
    return !(n == 4 && i == -17 && big == 1234567890123LL && f == 6.25 && !strcmp(s, "label"));
}
#elif ZEROCC_STDIO_V_TEST == 2
#include <string.h>
#include <unistd.h>

static int send_to(int fd, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vdprintf(fd, fmt, ap);
    va_end(ap);
    return n;
}

int main(void) {
    static const char expected[] = "label:-17:1234567890123:6.25:9";
    int fd[2];
    char actual[64] = {0};
    if (pipe(fd) != 0) return 1;
    int n = send_to(fd[1], "%s:%d:%lld:%.2f:%d", "label", -17, 1234567890123LL, 6.25, 9);
    if (close(fd[1]) != 0) return 2;
    ssize_t got = read(fd[0], actual, sizeof actual - 1);
    int closed = close(fd[0]);
    return !(n == (int)sizeof expected - 1 && got == n && !closed && !strcmp(actual, expected));
}
#elif ZEROCC_STDIO_V_TEST == 3
#include <stdlib.h>
#include <string.h>

static int format(char **out, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vasprintf(out, fmt, ap);
    va_end(ap);
    return n;
}

int main(void) {
    static const char expected[] = "label:-17:1234567890123:6.25:9";
    char *out = 0;
    int n = format(&out, "%s:%d:%lld:%.2f:%d", "label", -17, 1234567890123LL, 6.25, 9);
    int ok = out && n == (int)sizeof expected - 1 && !strcmp(out, expected);
    free(out);
    return !ok;
}
#else
#error Select an individual runtime case
#endif
