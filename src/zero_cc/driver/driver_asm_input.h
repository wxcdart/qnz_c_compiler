#ifndef ZERO_CC_DRIVER_DRIVER_ASM_INPUT_H
#define ZERO_CC_DRIVER_DRIVER_ASM_INPUT_H

#include <errno.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "zero_cc/driver/link_pipeline.h"

extern char **environ;

static inline bool zc_is_asm_cpp_input(const char *path) {
    size_t len = strlen(path);
    return len > 2 && strcmp(path + len - 2, ".S") == 0;
}

/* Source .S is GNU assembly, not the compiler's C/inline-asm language.
 * Keep preprocessing in ZeroCC and ask the assembler for an ELF object. */
static inline int zc_assemble_cpp_input(const CompileOptions *opts, const char *input,
                                       const char *output, const char *dep_target) {
    if (opts->is_pe || opts->is_macho || parse_target_arch(opts->target_arch) != ISA_X86_64) {
        fprintf(stderr, "zerocc: error: %s: .S object input is only supported for x86-64 ELF\n", input);
        return 1;
    }
    char *source = read_file(input);
    if (!source) return 1;
    char *text = preprocess_with_options(source, opts, input, dep_target);
    free(source);
    if (!text) return 1;

    char temp[] = "/tmp/zerocc-asm-XXXXXX";
    int fd = mkstemp(temp);
    if (fd < 0) {
        perror("zerocc: temporary assembly input");
        free(text);
        return 1;
    }
    FILE *stream = fdopen(fd, "w");
    if (!stream) {
        perror("zerocc: temporary assembly input");
        close(fd);
        unlink(temp);
        free(text);
        return 1;
    }
    bool written = fputs(text, stream) >= 0;
    if (fclose(stream) != 0) written = false;
    free(text);
    if (!written) {
        perror("zerocc: writing temporary assembly input");
        unlink(temp);
        return 1;
    }

    char *argv[] = {"as", "--64", "-o", (char *)output, temp, NULL};
    pid_t pid;
    int error = posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ);
    if (error) {
        fprintf(stderr, "zerocc: error: %s: cannot run GNU assembler (as --64): %s\n",
                input, strerror(error));
        unlink(temp);
        return 1;
    }
    int status;
    pid_t waited;
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    unlink(temp);
    if (waited < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "zerocc: error: %s: assembly failed\n", input);
        return 1;
    }
    return 0;
}

#endif
