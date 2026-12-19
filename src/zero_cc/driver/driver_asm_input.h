#ifndef ZERO_CC_DRIVER_DRIVER_ASM_INPUT_H
#define ZERO_CC_DRIVER_DRIVER_ASM_INPUT_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/driver/asm_source.h"
#include "zero_cc/driver/link_pipeline.h"

static inline bool zc_is_asm_cpp_input(const char *path) {
    size_t len = strlen(path);
    return len > 2 && strcmp(path + len - 2, ".S") == 0;
}

/* Source .S is GNU assembly, not the compiler's C/inline-asm language.
 * Preprocess and assemble in process, without a host assembler. */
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

    int status = zc_asm_source_elf(input, text, output);
    free(text);
    return status;
}

#endif
