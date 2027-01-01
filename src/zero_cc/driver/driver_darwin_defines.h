#ifndef ZERO_CC_DRIVER_DARWIN_DEFINES_H
#define ZERO_CC_DRIVER_DARWIN_DEFINES_H

/* Sprint 1594: Darwin target identity. Before this, a Mach-O target
 * defined __linux__ and not __APPLE__/__MACH__, so real code keying
 * on #ifdef __APPLE__ silently took the Linux path. Darwin is LP64
 * on x86-64 and arm64; __unix__ stays (Darwin is a Unix), __linux__
 * goes. The version-min macro follows the Availability encoding
 * (13.0 -> 130000) and is only defined when the user asked for a
 * floor with -mmacosx-version-min=, matching clang. */
static void add_darwin_defines(ZeroCCDefines *d, int macos_version_min) {
    static const char *const kv[][2] = {
        {"__APPLE__", "1"}, {"__MACH__", "1"},
        {"__unix__", "1"}, {"__unix", "1"},
    };
    static const char *const undef[] = {"__linux__", "__linux"};
    for (size_t k = 0; k < sizeof(kv) / sizeof(kv[0]); k++) {
        d->defs[d->count].name = strdup(kv[k][0]);
        d->defs[d->count].value = strdup(kv[k][1]);
        d->undef[d->count++] = 0;
    }
    for (size_t k = 0; k < sizeof(undef) / sizeof(undef[0]); k++) {
        d->defs[d->count].name = strdup(undef[k]);
        d->defs[d->count].value = NULL;
        d->undef[d->count++] = 1;
    }
    if (macos_version_min > 0) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", macos_version_min);
        d->defs[d->count].name = strdup("__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__");
        d->defs[d->count].value = strdup(buf);
        d->undef[d->count++] = 0;
        d->defs[d->count].name = strdup("__MAC_OS_X_VERSION_MIN_REQUIRED");
        d->defs[d->count].value = strdup(buf);
        d->undef[d->count++] = 0;
    }
}

#endif
