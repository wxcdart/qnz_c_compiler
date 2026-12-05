#ifndef ZERO_CC_DRIVER_LINK_PIPELINE_H
#define ZERO_CC_DRIVER_LINK_PIPELINE_H

/* Shared surface between src/main.c (CLI, per-TU compilation) and
 * src/zero_cc/driver/link_pipeline.c (the compile-and-link stage,
 * Sprint 325 split). The helpers below are defined in main.c; the link
 * pipeline consumes them when compiling and resolving its inputs. */

#include "zero_cc/types/types.h"
#include "zero_cc/driver/driver_opts.h"

/* Entry point called by main(): dispatch PE/Mach-O outputs, else run the
 * pipeline stages and link with the own or system linker. */
int compile_and_link(CompileOptions *opts);

ZeroCCISA parse_target_arch(const char *target);
char *read_file(const char *path);
char *preprocess_with_options(const char *source, const CompileOptions *opts,
                              const char *main_file, const char *dep_target);
ZeroCCCompiler *jit_compile_tu(CompileOptions *opts, const char *input, int tu_index);
ZeroCCCompiler *lto_compile_tu_phase1(CompileOptions *opts, const char *source_name,
                                      const char *prep_source, int tu_index);
int compile_object_single(CompileOptions *opts, const char *input,
                          const char *output);
int write_compiled_object(ZeroCCCompiler *comp, CompileOptions *opts,
                          const char *output_path, const char *lto_prep_source);

#endif /* ZERO_CC_DRIVER_LINK_PIPELINE_H */
