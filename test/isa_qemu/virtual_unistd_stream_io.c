/* Sprint 1235: read/write have the same public types on both Linux routes. */
#ifdef ZEROCC_STREAM_PROVIDER_TYPES
#include <sys/types.h>
#include "../../zero_rt/linux/os.c"
#else
#ifdef ZEROCC_STREAM_TYPES_FIRST
#include <sys/types.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_STREAM_TYPES_FIRST
#include <sys/types.h>
#endif
#endif

#ifdef __linux__
#define ZC_STREAM_IO(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*)params: 1, default: 0), #name);
#include "../../src/zero_cc/core/virtual_headers_unistd_stream_io.def"
#undef ZC_STREAM_IO
_Static_assert(sizeof(ssize_t) == sizeof(size_t) && (ssize_t)-1 < 0, "signed result width");
#endif

#if defined(ZEROCC_STREAM_CONFIGURED_RUNTIME) || defined(ZEROCC_STREAM_STANDALONE_RUNTIME)
#include <errno.h>

int main(void) {
    char data[8] = {0};
    if (read(0, data, sizeof(data)) != 3) return 10;
    if (data[0] != 'a' || data[1] != 'b' || data[2] != 'c') return 11;
    if (read(0, data + 3, 1) != 0) return 12;
    if (write(1, data, 3) != 3 || write(1, data, 0) != 0) return 13;
#ifdef ZEROCC_STREAM_STANDALONE_RUNTIME
    if (read(-1, data, 1) != -(ssize_t)EBADF) return 14;
    if (write(-1, data, 1) != -(ssize_t)EBADF) return 15;
#else
    if (read(-1, data, 1) != (ssize_t)-1 || errno != EBADF) return 14;
    if (write(-1, data, 1) != (ssize_t)-1 || errno != EBADF) return 15;
#endif
    return 0;
}
#else
int main(void) { return 0; }
#endif
