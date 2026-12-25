/* Sprint 1223: compile both header routes against the unistd query table. */
#ifdef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif

_Static_assert(_Generic((pid_t)0, int: 1, default: 0), "Linux PID type");
_Static_assert(_Generic((uid_t)0, unsigned int: 1, default: 0), "Linux UID type");
_Static_assert(_Generic((gid_t)0, unsigned int: 1, default: 0), "Linux GID type");
#define ZC_UNISTD_ID(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name);
#include "../../src/zero_cc/core/virtual_headers_unistd_ids.def"
#undef ZC_UNISTD_ID

#ifdef ZEROCC_CONFIGURED_UNISTD_ID_RUNTIME
#include <errno.h>
#include <stdio.h>

/* The harness sends its kernel observations through the controlling tty.
 * QEMU may synthesize procfs data read from inside the guest. */
int main(void) {
    unsigned uid = 0, gid = 0, egid = 0;
    int pid = 0, ppid = 0, pgrp = 0, sid = 0, foreground = 0;
    if (scanf("%u %u %u %d %d %d %d %d", &uid, &gid, &egid,
              &pid, &ppid, &pgrp, &sid, &foreground) != 8) return 1;
    if (getuid() != uid || getgid() != gid || getegid() != egid) return 2;
    if (getpid() != pid || getppid() != ppid || getpgrp() != pgrp) return 3;
    if (getpgid(0) != pgrp || getpgid(pid) != pgrp) return 4;
    if (getsid(0) != sid || getsid(pid) != sid) return 5;
    if (foreground <= 0 || tcgetpgrp(STDIN_FILENO) != foreground) return 6;
    if (tcgetpgrp(-1) != -1 || errno != EBADF) return 7;
    return 0;
}
#else
int main(void) { return 0; }
#endif
