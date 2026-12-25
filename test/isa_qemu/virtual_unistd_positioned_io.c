/* Sprint 1234: Linux positioned I/O uses musl sizes, signed results and offsets. */
#ifdef ZEROCC_POSITIONED_TYPES_FIRST
#include <sys/types.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_POSITIONED_TYPES_FIRST
#include <sys/types.h>
#endif

#ifdef __linux__
#define ZC_POSITIONED_IO(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*)params: 1, default: 0), #name);
#include "../../src/zero_cc/core/virtual_headers_unistd_positioned_io.def"
#undef ZC_POSITIONED_IO
_Static_assert(sizeof(ssize_t) == sizeof(size_t) && (ssize_t)-1 < 0, "signed word-sized result");
_Static_assert(sizeof(off_t) == 8 && (off_t)-1 < 0, "signed 64-bit offset");
#endif

#ifdef ZEROCC_CONFIGURED_POSITIONED_RUNTIME
#include <errno.h>
#include <fcntl.h>

int main(void) {
    const off_t far = ((off_t)1 << 32) + 19;
    const char input[] = "abc";
    char out[sizeof(input)] = {0};
    const size_t len = sizeof(input);
    int fd = open("positioned.bin", O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return 10;
    if (pwrite(fd, input, len, far) != (ssize_t)len) return 11;
    if (pread(fd, out, len, far) != (ssize_t)len) return 12;
    for (size_t i = 0; i < len; ++i) {
        if (input[i] != out[i]) return 13;
    }
    if (lseek(fd, 0, SEEK_CUR) != 0) return 14;
    if (pread(fd, out, len, far + 2) != 2) return 15;
    if (pread(fd, out, len, far + (off_t)len) != 0) return 16;
    if (pread(-1, out, len, 0) != (ssize_t)-1 || errno != EBADF) return 17;
    if (close(fd)) return 18;
    fd = open("positioned.bin", O_RDONLY);
    if (fd < 0) return 19;
    if (pwrite(fd, input, len, 0) != (ssize_t)-1 || errno != EBADF) return 20;
    if (close(fd) || unlink("positioned.bin")) return 21;
    return 0;
}
#else
int main(void) { return 0; }
#endif
