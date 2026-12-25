/* Sprint 1219: test hosted Linux identity types without a provider dependency. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef ZEROCC_PWD_FIRST
#include <pwd.h>
#endif
#include <unistd.h>
#include <sys/types.h>
#ifndef ZEROCC_PWD_FIRST
#include <pwd.h>
#endif

_Static_assert(sizeof(pid_t) == 4, "Linux pid_t has four bytes");
_Static_assert(_Generic((pid_t)0, int: 1, default: 0), "Linux pid_t has int rank");
_Static_assert(_Generic((uid_t)0, unsigned int: 1, default: 0), "Linux uid_t is unsigned int");
_Static_assert(_Generic(&getpid, pid_t (*)(void): 1, default: 0), "getpid signature");
_Static_assert(_Generic(&geteuid, uid_t (*)(void): 1, default: 0), "geteuid signature");

int main(void) { return 0; }
