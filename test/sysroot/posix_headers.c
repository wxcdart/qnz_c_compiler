#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <sys/wait.h>

int main(void) {
    struct dirent a = {.d_name = "a"};
    struct dirent b = {.d_name = "b"};
    const struct dirent *pa = &a;
    const struct dirent *pb = &b;
    int (*sort)(const struct dirent **, const struct dirent **) = alphasort;
    if (sort(&pa, &pb) >= 0 || sort(&pb, &pa) <= 0) return 1;

    siginfo_t info = {0};
    errno = 0;
    int status = waitid(P_ALL, 0, &info, WEXITED | WNOHANG);
    return status != -1 || errno != ECHILD;
}
