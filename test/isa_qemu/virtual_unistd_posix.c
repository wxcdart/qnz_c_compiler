/* Sprint 1433: the unistd.h names added for musl parity, with musl signatures. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SIG(name, ret, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name)
SIG(alarm, unsigned, (unsigned));
SIG(sleep, unsigned, (unsigned));
SIG(pause, int, (void));
SIG(fork, pid_t, (void));
SIG(setpgid, int, (pid_t, pid_t));
SIG(setsid, pid_t, (void));
SIG(tcsetpgrp, int, (int, pid_t));
SIG(getgroups, int, (int, gid_t []));
SIG(setuid, int, (uid_t));
SIG(seteuid, int, (uid_t));
SIG(setgid, int, (gid_t));
SIG(setegid, int, (gid_t));
SIG(getlogin, char *, (void));
SIG(getlogin_r, int, (char *, size_t));
SIG(gethostname, int, (char *, size_t));
SIG(ctermid, char *, (char *));
SIG(setreuid, int, (uid_t, uid_t));
SIG(setregid, int, (gid_t, gid_t));
SIG(gethostid, long, (void));
SIG(nice, int, (int));
SIG(sync, void, (void));
SIG(setpgrp, pid_t, (void));
SIG(crypt, char *, (const char *, const char *));
SIG(encrypt, void, (char *, int));
SIG(swab, void, (const void *, void *, ssize_t));
SIG(usleep, int, (unsigned));
SIG(ualarm, unsigned, (unsigned, unsigned));
SIG(brk, int, (void *));
SIG(vfork, pid_t, (void));
SIG(vhangup, int, (void));
SIG(chroot, int, (const char *));
SIG(sethostname, int, (const char *, size_t));
SIG(getdomainname, int, (char *, size_t));
SIG(setdomainname, int, (const char *, size_t));
SIG(setgroups, int, (size_t, const gid_t *));
SIG(getpass, char *, (const char *));
SIG(daemon, int, (int, int));
SIG(setusershell, void, (void));
SIG(endusershell, void, (void));
SIG(getusershell, char *, (void));
SIG(acct, int, (const char *));
SIG(syscall, long, (long, ...));
SIG(execvpe, int, (const char *, char *const [], char *const []));
SIG(issetugid, int, (void));
SIG(getentropy, int, (void *, size_t));

int main(void) {
/* Only the x86-64 route links a libc; the other targets check signatures. */
#ifdef __x86_64__
    char host[256] = "", term[64] = "", out[5] = {0}, rnd[8];
    printf("%u %u %d\n", alarm(0), sleep(0), usleep(0));
    printf("%d %d %d\n", getgroups(0, 0) >= 0, gethostname(host, sizeof host), nice(0));
    printf("%d %d %d %d\n", setuid(getuid()), setgid(getgid()), seteuid(geteuid()), setegid(getegid()));
    swab("badc", out, 4);
    printf("%s %d\n", out, ctermid(term) == term && strcmp(term, "/dev/tty") == 0);
    printf("%d\n", getentropy(rnd, sizeof rnd)); /* crypt needs -lcrypt on glibc */
#endif
    return 0;
}
