/* Sprint 1231: Linux dirent field types, record shape, and actual readdir. */
#ifdef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif
#include <dirent.h>
#include <stddef.h>
#ifndef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif

#define DIRENT_FIELD_TYPE(field, type) \
    _Static_assert(_Generic(((struct dirent *)0)->field, type: 1, default: 0), #field)
DIRENT_FIELD_TYPE(d_ino, __UINT64_TYPE__);
DIRENT_FIELD_TYPE(d_off, __INT64_TYPE__);
DIRENT_FIELD_TYPE(d_reclen, unsigned short);
DIRENT_FIELD_TYPE(d_type, unsigned char);
#undef DIRENT_FIELD_TYPE
_Static_assert(offsetof(struct dirent, d_ino) == 0, "d_ino offset");
_Static_assert(offsetof(struct dirent, d_off) == 8, "d_off offset");
_Static_assert(offsetof(struct dirent, d_reclen) == 16, "d_reclen offset");
_Static_assert(offsetof(struct dirent, d_type) == 18, "d_type offset");
_Static_assert(offsetof(struct dirent, d_name) == 19, "d_name offset");
_Static_assert(sizeof(((struct dirent *)0)->d_name) == 256, "d_name size");
_Static_assert(sizeof(struct dirent) == 280, "dirent size");
_Static_assert(_Alignof(struct dirent) == 8, "dirent alignment");

#ifdef ZEROCC_CONFIGURED_DIRENT_RUNTIME
#include <string.h>
#include <unistd.h>

int main(void) {
    DIR *dir = opendir(".");
    if (!dir) return 10;
    struct dirent *entry;
    int result = 11;
    while ((entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, "entry")) {
            result = write(STDOUT_FILENO, &entry->d_ino, sizeof(entry->d_ino)) == 8 ? 0 : 12;
            break;
        }
    }
    if (closedir(dir) && !result) return 13;
    return result;
}
#else
int main(void) { return 0; }
#endif
