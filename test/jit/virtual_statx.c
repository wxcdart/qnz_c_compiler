/* Sprint 1610: virtual sys/stat.h statx record and declaration. */
#define _GNU_SOURCE 1
#include <sys/stat.h>
#include <stddef.h>
#include <stdio.h>

_Static_assert(sizeof(struct statx) == 256, "statx size");
_Static_assert(sizeof(struct statx_timestamp) == 16, "statx_timestamp size");
_Static_assert(offsetof(struct statx, stx_mask) == 0, "stx_mask");
_Static_assert(offsetof(struct statx, stx_attributes) == 8, "stx_attributes");
_Static_assert(offsetof(struct statx, stx_mode) == 28, "stx_mode");
_Static_assert(offsetof(struct statx, stx_ino) == 32, "stx_ino");
_Static_assert(offsetof(struct statx, stx_atime) == 64, "stx_atime");
_Static_assert(offsetof(struct statx, stx_mtime) == 112, "stx_mtime");
_Static_assert(offsetof(struct statx, stx_dev_major) == 136, "stx_dev_major");
_Static_assert(offsetof(struct statx, stx_mnt_id) == 144, "stx_mnt_id");
_Static_assert(offsetof(struct statx, stx_subvol) == 160, "stx_subvol");
_Static_assert(_Generic(&statx,
                        int (*)(int, const char *restrict, int, unsigned int,
                                struct statx *restrict) : 1,
                        default : 0),
               "statx type");

int main(void) {
    struct statx st;
    if (statx(-100, ".", 0, STATX_BASIC_STATS, &st) != 0) {
        puts("virtual_statx: statx failed");
        return 1;
    }
    if ((st.stx_mask & STATX_TYPE) == 0 || !S_ISDIR(st.stx_mode)) {
        puts("virtual_statx: bad mask/mode");
        return 1;
    }
    if (st.stx_blksize == 0 || st.stx_nlink == 0) {
        puts("virtual_statx: bad blksize/nlink");
        return 1;
    }
    puts("virtual_statx: ok");
    return 0;
}
