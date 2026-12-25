/* Sprint 1233: Linux declarations, POSIX record layout and musl behavior. */
#ifdef ZEROCC_DIRENT_TYPES_FIRST
#include <sys/types.h>
#include <unistd.h>
#endif
#include <dirent.h>
#include <stddef.h>
#ifndef ZEROCC_DIRENT_TYPES_FIRST
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef __linux__
#define ZC_CHECK_DECL(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*)params: 1, default: 0), #name);
#define ZC_DIRENT_BASE(ret, name, params) ZC_CHECK_DECL(ret, name, params)
#if defined(ZEROCC_CHECK_GETDENTS) || defined(ZEROCC_CONFIGURED_DIRENT_DECL_RUNTIME)
#define ZC_DIRENT_BSD_GNU(ret, name, params) ZC_CHECK_DECL(ret, name, params)
#else
#define ZC_DIRENT_BSD_GNU(ret, name, params)
#endif
#if defined(ZEROCC_CHECK_VERSIONSORT) || defined(ZEROCC_CONFIGURED_DIRENT_DECL_RUNTIME)
#define ZC_DIRENT_GNU(ret, name, params) ZC_CHECK_DECL(ret, name, params)
#else
#define ZC_DIRENT_GNU(ret, name, params)
#endif
#include "../../src/zero_cc/core/virtual_headers_dirent.def"
#undef ZC_DIRENT_GNU
#undef ZC_DIRENT_BSD_GNU
#undef ZC_DIRENT_BASE
#undef ZC_CHECK_DECL

_Static_assert(_Generic(((struct posix_dent *)0)->d_ino, __UINT64_TYPE__: 1, default: 0), "inode type");
_Static_assert(_Generic(((struct posix_dent *)0)->d_off, __INT64_TYPE__: 1, default: 0), "offset type");
_Static_assert(_Generic(((struct posix_dent *)0)->d_reclen, unsigned short: 1, default: 0), "length type");
_Static_assert(_Generic(((struct posix_dent *)0)->d_type, unsigned char: 1, default: 0), "entry type");
_Static_assert(_Generic((reclen_t)0, unsigned short: 1, default: 0), "reclen_t");
_Static_assert(sizeof(struct posix_dent) == 24 && _Alignof(struct posix_dent) == 8, "record size and alignment");
_Static_assert(offsetof(struct posix_dent, d_ino) == 0 && offsetof(struct posix_dent, d_off) == 8,
               "inode and offset fields");
_Static_assert(offsetof(struct posix_dent, d_reclen) == 16 && offsetof(struct posix_dent, d_type) == 18 &&
               offsetof(struct posix_dent, d_name) == 19, "record length, type and flexible name");
#endif

#ifdef ZEROCC_CONFIGURED_DIRENT_DECL_RUNTIME
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

static int wanted(const char *name) {
    if (!strcmp(name, "item2")) return 1;
    if (!strcmp(name, "item10")) return 2;
    return 0;
}

static int filter(const struct dirent *entry) { return wanted(entry->d_name) != 0; }

static int stream_check(void) {
    int fd = open(".", O_RDONLY);
    if (fd < 0) return 10;
    DIR *dir = fdopendir(fd);
    if (!dir || dirfd(dir) != fd) return 11;
    struct dirent slot, *result = NULL;
    int found = 0;
    for (;;) {
        if (readdir_r(dir, &slot, &result)) return 12;
        if (!result) break;
        found |= wanted(result->d_name);
    }
    if (found != 3) return 13;
    return closedir(dir) ? 14 : 0;
}

static int sort_check(void) {
    struct dirent **list = NULL;
    if (scandir(".", &list, filter, alphasort) != 2) return 20;
    const struct dirent *first = list[0], *second = list[1];
    if (strcmp(first->d_name, "item10") || strcmp(second->d_name, "item2")) return 21;
    if (versionsort(&first, &second) <= 0) return 22;
    free(list[0]);
    free(list[1]);
    free(list);
    return 0;
}

static int record_check(int posix) {
    _Alignas(struct dirent) unsigned char raw[4 * sizeof(struct dirent)];
    const size_t prefix = posix ? offsetof(struct posix_dent, d_name) : offsetof(struct dirent, d_name);
    const size_t length = posix ? offsetof(struct posix_dent, d_reclen) : offsetof(struct dirent, d_reclen);
    int fd = open(".", O_RDONLY);
    if (fd < 0) return 30;
    if (posix && (posix_getdents(fd, raw, sizeof(raw), 1) != -1 || errno != EOPNOTSUPP)) return 31;
    ssize_t count = posix ? posix_getdents(fd, raw, sizeof(raw), 0) : getdents(fd, (struct dirent *)raw, sizeof(raw));
    if (count <= 0 || (size_t)count > sizeof(raw) || close(fd)) return 32;
    int found = 0;
    for (size_t offset = 0; offset < (size_t)count;) {
        size_t remain = (size_t)count - offset;
        if (remain <= prefix || offset % _Alignof(struct posix_dent)) return 33;
        reclen_t reclen;
        memcpy(&reclen, raw + offset + length, sizeof(reclen));
        if (reclen <= prefix || reclen > remain) return 34;
        const char *name = (const char *)raw + offset + prefix;
        if (!memchr(name, 0, reclen - prefix)) return 35;
        found |= wanted(name);
        offset += reclen;
    }
    return found == 3 ? 0 : 36;
}

int main(void) {
    int code = stream_check();
    if (!code) code = sort_check();
    if (!code) code = record_check(0);
    if (!code) code = record_check(1);
    return code;
}
#else
int main(void) { return 0; }
#endif
