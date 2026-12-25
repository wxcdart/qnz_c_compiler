/* Sprint 1232: seekdir and telldir must follow Linux musl feature visibility. */
#ifdef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif
#include <dirent.h>
#ifndef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif

#if defined(ZEROCC_CHECK_DIRENT_PROFILE) || defined(ZEROCC_CONFIGURED_DIRENT_SEEK_RUNTIME)
_Static_assert(_Generic(&seekdir, void (*)(DIR *, long): 1, default: 0), "seekdir");
_Static_assert(_Generic(&telldir, long (*)(DIR *): 1, default: 0), "telldir");
#endif

#ifdef ZEROCC_CONFIGURED_DIRENT_SEEK_RUNTIME
#include <string.h>

static int contains_entry(DIR *dir) {
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, "entry")) return 1;
    }
    return 0;
}

int main(void) {
    DIR *dir = opendir(".");
    if (!dir) return 10;
    int result = 0;
    if (!contains_entry(dir)) result = 11;
    seekdir(dir, 0);
    if (telldir(dir) != 0 || !contains_entry(dir)) result = 12;
    if (closedir(dir) && !result) return 13;
    return result;
}
#else
int main(void) { return 0; }
#endif
