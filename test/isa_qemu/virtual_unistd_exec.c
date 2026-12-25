/* Sprint 1226: verify process-image declarations on physical and virtual routes. */
#ifdef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif
#include <unistd.h>
#ifndef ZEROCC_SYS_TYPES_FIRST
#include <sys/types.h>
#endif

#define ZC_UNISTD_EXEC(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name);
#define ZC_UNISTD_NORETURN(ret, name, params) ZC_UNISTD_EXEC(ret, name, params)
#include "../../src/zero_cc/core/virtual_headers_unistd_exec.def"
#undef ZC_UNISTD_NORETURN
#undef ZC_UNISTD_EXEC

#if defined(ZEROCC_EXEC_CHILD)
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *marker = getenv("ZC_1226_MARKER");
    const char *inherited = getenv("ZC_1226_PARENT_ONLY");
    if (argc != 2 || strcmp(argv[0], "fixture-exec") || strcmp(argv[1], "argument") || !marker) return 91;
    if (!strcmp(marker, "inherited") && inherited && !strcmp(inherited, "kept")) return 37;
    if (!strcmp(marker, "explicit") && !inherited) return 38;
    return 92;
}
#elif defined(ZEROCC_CONFIGURED_UNISTD_EXEC_RUNTIME)
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

static void check_no_exit_callbacks(void) {
    (void)write(STDERR_FILENO, "unexpected callback\n", 20);
}

static int check_failures(char *const args[], char *const env[]) {
    if (execve("./nonexistent-executable", args, env) != -1 || errno != ENOENT) return 83;
    if (fexecve(-1, args, env) != -1 || errno != EBADF) return 84;
    if (execvp("nonexistent-executable", args) != -1 || errno != ENOENT) return 85;
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 3) return 94;
    const char *op = argv[1];
    const char *path = argv[2];
    char *args[] = {"fixture-exec", "argument", 0};
    char *env[] = {"ZC_1226_MARKER=explicit", 0};
    if (!strcmp(op, "execl")) execl(path, args[0], args[1], (char *)0);
    if (!strcmp(op, "execle")) execle(path, args[0], args[1], (char *)0, env);
    if (!strcmp(op, "execlp")) execlp(args[0], args[0], args[1], (char *)0);
    if (!strcmp(op, "execv")) execv(path, args);
    if (!strcmp(op, "execve")) execve(path, args, env);
    if (!strcmp(op, "execvp")) execvp(args[0], args);
    if (!strcmp(op, "fexecve")) {
        int fd = open(path, O_RDONLY);
        if (fd < 0) return 93;
        fexecve(fd, args, env);
        close(fd);
    }
    if (!strcmp(op, "_exit")) {
        if (atexit(check_no_exit_callbacks)) return 95;
        _exit(41);
    }
    if (!strcmp(op, "fail")) return check_failures(args, env);
    return 100 + errno;
}
#else
int main(void) { return 0; }
#endif
