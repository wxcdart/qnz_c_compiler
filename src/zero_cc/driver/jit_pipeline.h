#ifndef ZERO_CC_DRIVER_JIT_PIPELINE_H
#define ZERO_CC_DRIVER_JIT_PIPELINE_H

/* Native CLI JIT pipeline, included after main.c's compile helpers. */
/* Verbose native JIT breadcrumbs stay on stderr, outside program output. */
static void jit_phase(const CompileOptions *opts, const char *phase,
                      const char *state, const char *input) {
    if (!opts->verbose) return;
    if (input) fprintf(stderr, "JIT phase: %s %s: %s\n", phase, state, input);
    else fprintf(stderr, "JIT phase: %s %s\n", phase, state);
    fflush(stderr);
}

static ZeroCCCompiler *jit_compile_reported(CompileOptions *opts, int index) {
    const char *input = opts->input_files[index];
    jit_phase(opts, "compile", "begin", input);
    ZeroCCCompiler *comp = jit_compile_tu(opts, input, index);
    jit_phase(opts, "compile", comp ? "end" : "failed", input);
    return comp;
}

static int jit_execute_reported(CompileOptions *opts, ZeroCCCompiler *comp) {
    jit_phase(opts, "execute", "begin", NULL);
    int result = zero_cc_execute_jit(comp, NULL);
    jit_phase(opts, "execute", "end", NULL);
    return result;
}

static int compile_jit(CompileOptions *opts) {
    if ((opts->input_count > 1 || opts->lto) && reject_zir(opts, "is not supported in multi-input or LTO JIT mode; run a single .zir input")) return 1; /* Sprint 702 */
    if (opts->lto) {
        ZeroCCLTOContext lto;
        zero_cc_lto_init(&lto);
        for (int i = 0; i < opts->input_count; i++) {
            char *source = read_file(opts->input_files[i]);
            if (!source) {
                zero_cc_lto_cleanup(&lto);
                return 1;
            }
            char *prep = preprocess_with_options(source, opts, opts->input_files[i], opts->dep_target);
            free(source);
            if (!prep) {
                zero_cc_lto_cleanup(&lto);
                return 1;
            }
            ZeroCCCompiler *tu = lto_compile_tu_phase1(opts, opts->input_files[i], prep, lto.tu_count);
            free(prep);
            if (!tu || zero_cc_lto_add_tu(&lto, tu) != 0) {
                if (tu) zero_cc_compiler_free(tu);
                if (lto.had_error) fprintf(stderr, "zerocc: error: %s\n", lto.error_msg);
                zero_cc_lto_cleanup(&lto);
                return 1;
            }
        }
        if (zero_cc_lto_analyze(&lto) != 0 || zero_cc_lto_optimize_and_lower(&lto) != 0) {
            fprintf(stderr, "zerocc: error: %s\n", lto.error_msg[0] ? lto.error_msg : "LTO failed");
            zero_cc_lto_cleanup(&lto);
            return 1;
        }
        ZeroCCCompiler *base = lto.tus[0];
        for (int i = 1; i < lto.tu_count; i++) {
            char err[256];
            if (zero_cc_tu_merge(base, lto.tus[i], err, sizeof(err)) != 0) {
                fprintf(stderr, "zerocc: error: %s\n", err);
                zero_cc_lto_cleanup(&lto);
                return 1;
            }
        }
        ZeroCCFunction *main_fn = zero_cc_find_function(base, "main");
        if (!main_fn || main_fn->is_prototype) {
            fprintf(stderr, "zerocc: error: undefined reference to 'main'\n");
            zero_cc_lto_cleanup(&lto);
            return 1;
        }
        if (opts->profile_opts) {
            opt_profile_dump(stderr);
        }
        base->jit.argc = opts->jit_argc;
        base->jit.argv = opts->jit_argv;
        if (opts->profile_generate) {
            __zc_pgo_reset();
            if (opts->profile_generate_path) __zc_pgo_set_file(opts->profile_generate_path);
        }
        int result = zero_cc_execute_jit(base, NULL);
        if (opts->profile_generate) {
            __zc_pgo_dump();
        }
        if (opts->verbose) {
            printf("JIT execution result: %d\n", result);
        }
        zero_cc_lto_cleanup(&lto);
        return result;
    }

    ZeroCCCompiler *comp = jit_compile_reported(opts, 0);
    if (!comp) {
        return 1;
    }
    comp->jit.argc = opts->jit_argc;
    comp->jit.argv = opts->jit_argv;

    if (opts->input_count > 1) {
        /* Multi-TU (T1): merge each remaining TU into the first one, then
         * run the single merged image (text/rodata/data appended with
         * re-based relocations; see zero_cc/core/multi_tu.h).
         *
         * Global-registry bookkeeping: every zero_cc_compile_c99 starts
         * with reset_global_vars(), so compiling TU_i wipes the merged
         * registry. We snapshot it before each compile and, after the
         * TU's own entries are re-based into the merged data layout,
         * re-append the snapshot (already in merged layout). */
        for (int i = 1; i < opts->input_count; i++) {
            ZeroCCCompiler *tu = jit_compile_reported(opts, i);
            if (!tu) {
                zero_cc_compiler_free(comp);
                return 1;
            }

            char err[256];
            jit_phase(opts, "merge", "begin", opts->input_files[i]);
            if (zero_cc_tu_merge(comp, tu, err, sizeof(err)) != 0) {
                jit_phase(opts, "merge", "failed", opts->input_files[i]);
                fprintf(stderr, "zerocc: error: %s\n", err);
                zero_cc_compiler_free(comp);
                zero_cc_compiler_free(tu);
                return 1;
            }
            jit_phase(opts, "merge", "end", opts->input_files[i]);
            /* Sections/tables were copied into `comp`; drop the per-TU one. */
            zero_cc_compiler_free(tu);
        }

        ZeroCCFunction *main_fn = zero_cc_find_function(comp, "main");
        if (!main_fn || main_fn->is_prototype) {
            fprintf(stderr, "zerocc: error: undefined reference to 'main'\n");
            zero_cc_compiler_free(comp);
            return 1;
        }

        if (opts->profile_generate) {
            __zc_pgo_reset();
            if (opts->profile_generate_path) __zc_pgo_set_file(opts->profile_generate_path);
        }
        int result = jit_execute_reported(opts, comp);
        if (opts->profile_generate) {
            __zc_pgo_dump();
        }
        if (opts->verbose) {
            printf("JIT execution result: %d\n", result);
        }
        zero_cc_compiler_free(comp);
        return result;
    }

    /* Single-TU: execute (the legacy -S branch here was unreachable - main()
     * routes emit_asm through compile_object - so it is gone). */
    if (opts->profile_opts) {
        opt_profile_dump(stderr);
    }

    if (opts->profile_generate) {
        __zc_pgo_reset();
        if (opts->profile_generate_path) __zc_pgo_set_file(opts->profile_generate_path);
    }
    int result = jit_execute_reported(opts, comp);
    if (opts->profile_generate) {
        __zc_pgo_dump();
    }
    if (opts->verbose) {
        printf("JIT execution result: %d\n", result);
    }

    zero_cc_compiler_free(comp);
    return result;
}

#endif /* ZERO_CC_DRIVER_JIT_PIPELINE_H */
