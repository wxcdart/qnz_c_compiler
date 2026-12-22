/* Sprint 978: own-linker _start stubs never forwarded argc/argv/envp
 * (argc garbage or 0, argv/envp unset). Harness runs with no extra
 * args, so argc==1, argv[argc]==NULL, envp non-NULL on every ISA. */
#include <stdio.h>
extern char **environ;
int main(int argc, char **argv, char **envp) {
    printf("%d %d %d %d\n", argc, argv != 0, argv[argc] == 0,
           envp != 0 && environ == envp);
    return argc;
}
