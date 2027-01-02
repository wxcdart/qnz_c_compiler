/*
 * ZeroCC CLI Driver
 *
 * A GCC-compatible command-line interface for the ZeroCC C compiler.
 * Supports JIT mode, object file output, and various optimization levels.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(__unix__) || defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

#include "zero_cc.h"
#include "zero_cc/isa/aarch32/aarch32_soft_float.h"
#include "zero_cc/isa/riscv/riscv32_softfp.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/opt/opt_pgo.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/ir/zir_backend.h"
#include "zero_cc/jit/elf_writer.h"
#include "zero_cc/driver/elf_constructors.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/parser/decl_struct.h"  /* zero_cc_parse_struct_body (Sprint 114: was transitive via compile.h) */
#include "zero_cc/types/global_vars.h"
#include "zero_cc/core/multi_tu.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/linker/elf_reader.h"
#include "zero_cc/linker/partial_link.h"
#include "zero_cc/linker/ar_reader.h"
#include "zero_cc/linker/linker.h"
#include "zero_cc/linker/ar_writer.h"
#include "zero_cc/linker/pe_writer.h"
#include "zero_cc/linker/macho_writer.h"
#include "zero_cc/linker/foreign_loader.h"

void __zc_pgo_reset(void);
void __zc_pgo_set_file(const char *path);
void __zc_pgo_dump(void);

#include "zero_cc/driver/driver_opts.h"
#include "zero_cc/driver/driver_mode_table.h"
#include "zero_cc/isa/x86/x86_tramp_pool.h"
#include "zero_cc/driver/response_args.h"
#include "zero_cc/driver/driver_sysroot.h"
#include "zero_cc/driver/driver_llp64_defines.h"
#include "zero_cc/driver/driver_darwin_defines.h"
#include "zero_cc/driver/driver_asm.h"
#include "zero_cc/driver/link_pipeline.h"
#include "zero_cc/driver/driver_asm_input.h"
#include "zero_cc/dwarf/dwarf.h"


/* Sprint 443: the preprocessor's built-in limits and type names are LP64.
 * 32-bit targets (ILP32) override them so __SIZEOF_POINTER__, __LONG_MAX__,
 * SIZE_MAX, intptr/size types and friends match the real type sizes. */
static void add_ilp32_defines(ZeroCCDefines *d) {
    static const char *const kv[][2] = {
        {"__LONG_MAX__", "2147483647L"}, {"__LONG_MIN__", "(-2147483647L-1)"}, {"__LONG_WIDTH__", "32"},
        {"LONG_MAX", "2147483647L"}, {"LONG_MIN", "(-2147483647L-1)"}, {"LONG_WIDTH", "32"},
        {"__SIZE_MAX__", "4294967295U"}, {"__PTRDIFF_MAX__", "2147483647"}, {"__INTPTR_MAX__", "2147483647"},
        {"__UINTPTR_MAX__", "4294967295U"}, {"__SIZEOF_LONG__", "4"}, {"__SIZEOF_POINTER__", "4"},
        {"__SIZEOF_SIZE_T__", "4"}, {"__SIZEOF_PTRDIFF_T__", "4"},
        {"__SIZE_TYPE__", "unsigned int"},
        {"__INTPTR_TYPE__", "int"}, {"__UINTPTR_TYPE__", "unsigned int"}, {"__PTRDIFF_TYPE__", "int"},
        {"__INT_FAST8_TYPE__", "signed char"}, {"__INT_FAST16_TYPE__", "int"}, {"__INT_FAST32_TYPE__", "int"},
        {"__UINT_FAST8_TYPE__", "unsigned char"}, {"__UINT_FAST16_TYPE__", "unsigned int"}, {"__UINT_FAST32_TYPE__", "unsigned int"},
        {"__INT64_TYPE__", "long long int"}, {"__UINT64_TYPE__", "long long unsigned int"},
        {"__INT_LEAST64_TYPE__", "long long int"}, {"__UINT_LEAST64_TYPE__", "long long unsigned int"},
        {"__INT_FAST64_TYPE__", "long long int"}, {"__UINT_FAST64_TYPE__", "long long unsigned int"},
        {"__INTMAX_TYPE__", "long long int"}, {"__UINTMAX_TYPE__", "long long unsigned int"},
        {"__INTMAX_MAX__", "9223372036854775807LL"}, {"__UINTMAX_MAX__", "18446744073709551615ULL"},
    };
    for (size_t k = 0; k < sizeof(kv) / sizeof(kv[0]); k++) {
        d->defs[d->count].name = strdup(kv[k][0]);
        d->defs[d->count].value = strdup(kv[k][1]);
        d->undef[d->count++] = 0;
    }
}

static void zero_cc_init_compiler_with_target(ZeroCCCompiler *comp, ZeroCCISA target_isa);


char *read_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        perror(path);
        return NULL;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    char *buf = malloc(size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t read = fread(buf, 1, size, f);
    buf[read] = '\0';
    fclose(f);

    return buf;
}
/* Run the preprocessor with the CLI-provided -I include dirs and -D
 * defines (Sprint 41).  Both are optional; with neither present this
 * is exactly the old `zero_cc_preprocess(source, NULL)` behavior.
 * Also handles dependency generation for -MD/-MMD/-MF/-MT (Toolchain T0). */
char *preprocess_with_options(const char *source, const CompileOptions *opts,
                                     const char *main_file, const char *dep_target) {
    ZeroCCIncludeDirs inc_dirs;
    ZeroCCDefines defines;
    memset(&inc_dirs, 0, sizeof(inc_dirs));
    for (int d = 0; d < opts->include_count; d++) {
        if (inc_dirs.count < ZERO_CC_MAX_INCLUDE_PATHS) {
            inc_dirs.system[inc_dirs.count] = opts->include_is_system[d];
            inc_dirs.paths[inc_dirs.count++] = opts->include_dirs[d];
        }
    }
    memset(&defines, 0, sizeof(defines));
    if (main_file && zc_is_asm_cpp_input(main_file)) {
        defines.defs[defines.count].name = strdup("__ASSEMBLER__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    ZeroCCISA target_isa = parse_target_arch(opts->target_arch);
    defines.no_dfp = !zero_cc_get_target_traits(target_isa)->has_dfp;
    defines.long_double_model = target_isa == ISA_X86_64 && !opts->is_win64_abi && !opts->is_pe
        ? ZC_CPP_LDOUBLE_EXT80 : ZC_CPP_LDOUBLE_LEGACY;
    bool hosted_quad = target_isa == ISA_AARCH64 || target_isa == ISA_RISCV64 || target_isa == ISA_RISCV32;
    if (hosted_quad && !opts->baremetal && !opts->is_pe && !opts->is_macho && !opts->is_win64_abi)
        defines.long_double_model = ZC_CPP_LDOUBLE_BINARY128;
    if (target_isa == ISA_AARCH64) {
        defines.defs[defines.count].name = strdup("__x86_64__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__aarch64__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__LP64__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        /* AAPCS64 (Linux): long double is IEEE binary128 (16 bytes). */
        defines.defs[defines.count].name = strdup("__SIZEOF_LONG_DOUBLE__");
        defines.defs[defines.count].value = strdup("16");
        defines.undef[defines.count++] = 0;
        if (defines.long_double_model != ZC_CPP_LDOUBLE_BINARY128) {
            defines.defs[defines.count].name = strdup("__LDBL_MANT_DIG__");
            defines.defs[defines.count].value = strdup("113");
            defines.undef[defines.count++] = 0;
        }
    } else if (target_isa == ISA_AARCH32) {
        add_ilp32_defines(&defines);
        defines.defs[defines.count].name = strdup("__SIZEOF_LONG_DOUBLE__");
        defines.defs[defines.count].value = strdup("8");
        defines.undef[defines.count++] = 0;
        defines.defs[defines.count].name = strdup("__x86_64__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__LP64__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__arm__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup(opts->v6m ? "__ARM_ARCH_6M__" : "__ARM_ARCH_7A__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__ARM_EABI__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__ILP32__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    } else if (target_isa == ISA_RISCV64) {
        defines.defs[defines.count].name = strdup("__x86_64__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__riscv");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__riscv_xlen");
        defines.defs[defines.count].value = strdup("64");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__LP64__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    } else if (target_isa == ISA_RISCV32) {
        add_ilp32_defines(&defines);
        defines.defs[defines.count].name = strdup("__x86_64__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__LP64__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__riscv");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__riscv_xlen");
        defines.defs[defines.count].value = strdup("32");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__ILP32__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }

    /* Sprint 452: plain-char / wchar_t signedness is per-ABI. Plain char
     * is unsigned on AAPCS/AAPCS64/RISC-V (signed on x86-64 SysV);
     * wchar_t is unsigned int on AAPCS/AAPCS64 (int on x86-64/RISC-V).
     * The virtual limits.h keys CHAR_MIN/CHAR_MAX off __CHAR_UNSIGNED__,
     * and the wchar_t typedefs expand __WCHAR_TYPE__. */
    if (target_isa != ISA_X86_64) {
        static const char *const kv[][2] = {
            {"__CHAR_UNSIGNED__", "1"},
            {"__CHAR_MIN__", "0"},
            {"__CHAR_MAX__", "255"},
        };
        for (size_t k = 0; k < sizeof(kv) / sizeof(kv[0]); k++) {
            defines.defs[defines.count].name = strdup(kv[k][0]);
            defines.defs[defines.count].value = strdup(kv[k][1]);
            defines.undef[defines.count++] = 0;
        }
    }
    if (target_isa == ISA_AARCH64 || target_isa == ISA_AARCH32) {
        static const char *const kv[][2] = {
            {"__WCHAR_TYPE__", "unsigned int"},
            {"__WCHAR_MIN__", "0U"},
            {"__WCHAR_MAX__", "0xffffffffU"},
        };
        for (size_t k = 0; k < sizeof(kv) / sizeof(kv[0]); k++) {
            defines.defs[defines.count].name = strdup(kv[k][0]);
            defines.defs[defines.count].value = strdup(kv[k][1]);
            defines.undef[defines.count++] = 0;
        }
    }
    zc_add_riscv_float_defines(&defines, opts, target_isa); zc_add_v6m_defines(&defines, opts);
    if (opts->is_pe && target_isa == ISA_X86_64) add_llp64_defines(&defines); if (opts->is_macho) add_darwin_defines(&defines, opts->macos_version_min);
    if (opts->baremetal) {
        defines.defs[defines.count].name = strdup("__linux__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__unix__");
        defines.defs[defines.count].value = NULL;
        defines.undef[defines.count++] = 1;

        defines.defs[defines.count].name = strdup("__STDC_HOSTED__");
        defines.defs[defines.count].value = strdup("0");
        defines.undef[defines.count++] = 0;

        defines.defs[defines.count].name = strdup("__BAREMETAL__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    } else {
        defines.defs[defines.count].name = strdup("__STDC_HOSTED__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }

    if (opts->has_aes && target_isa == ISA_X86_64) {
        defines.defs[defines.count].name = strdup("__AES__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_pclmul && target_isa == ISA_X86_64) {
        defines.defs[defines.count].name = strdup("__PCLMUL__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_avx) {
        defines.defs[defines.count].name = strdup("__AVX__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_avx2) {
        defines.defs[defines.count].name = strdup("__AVX2__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_avx512f) {
        defines.defs[defines.count].name = strdup("__AVX512F__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_avx512bw) {
        defines.defs[defines.count].name = strdup("__AVX512BW__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_avx512dq) {
        defines.defs[defines.count].name = strdup("__AVX512DQ__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    for (size_t xi = 0; xi < sizeof(zc_avx512_exts) / sizeof(zc_avx512_exts[0]); xi++) {
        if (!(opts->avx512_ext & zc_avx512_exts[xi].bit)) continue;
        defines.defs[defines.count].name = strdup(zc_avx512_exts[xi].macro);
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_sve) {
        defines.defs[defines.count].name = strdup("__ARM_FEATURE_SVE");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_sve2) {
        defines.defs[defines.count].name = strdup("__ARM_FEATURE_SVE2");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    if (opts->has_rvv) {
        defines.defs[defines.count].name = strdup("__riscv_v_intrinsic");
        defines.defs[defines.count].value = strdup("1000000");
        defines.undef[defines.count++] = 0;
        defines.defs[defines.count].name = strdup("__riscv_vector");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    } if (opts->has_zvfhmin) { defines.defs[defines.count].name = strdup("__riscv_zvfhmin"); defines.defs[defines.count].value = strdup("1"); defines.undef[defines.count++] = 0; }

    /* Header feature selection tracks the requested dialect even though
     * the parser stays permissive. Command-line -D/-U still wins. */
    if (opts->std_dialect == ZC_STD_C99 || opts->std_dialect == ZC_STD_C11 ||
        opts->std_dialect == ZC_STD_C17 || opts->std_dialect == ZC_STD_C23) {
        defines.defs[defines.count].name = strdup("__STRICT_ANSI__");
        defines.defs[defines.count].value = strdup("1");
        defines.undef[defines.count++] = 0;
    }
    zc_add_pic_defines(opts, &defines);
    for (int d = 0; d < opts->macro_opt_count; d++) {
        if (defines.count >= 128) break;
        /* Copy the option string: the caller's CompileOptions must stay
         * intact for a potential second compile in the same process. */
        char *name_copy = strdup(opts->macro_opts[d]);
        char *value_copy = NULL;
        if (opts->macro_opt_kind[d] == 'D') {
            char *eq = strchr(name_copy, '=');
            if (eq) {
                *eq = '\0';
                value_copy = strdup(eq + 1);
            }
        }
        defines.defs[defines.count].name = name_copy;
        defines.defs[defines.count].value = value_copy;
        defines.undef[defines.count] = (opts->macro_opt_kind[d] == 'U');
        defines.count++;
    }

    const char *final_dep_target = dep_target;
    if (!final_dep_target || !final_dep_target[0]) {
        final_dep_target = opts->dep_target;
    }
    char default_target_buf[512];
    if (!final_dep_target || !final_dep_target[0]) {
        const char *ref = opts->dep_source_target ? NULL : opts->output_file;
        if (ref) {
            const char *slash = strrchr(ref, '/');
            final_dep_target = slash && opts->gen_deps != ZC_DEPS_ALL ? slash + 1 : ref;
        } else if (main_file) {
            const char *slash = strrchr(main_file, '/');
            const char *base = slash ? slash + 1 : main_file;
            const char *dot = strrchr(base, '.');
            if (dot) {
                size_t len = dot - base;
                snprintf(default_target_buf, sizeof(default_target_buf), "%.*s.o", (int)len, base);
            } else {
                snprintf(default_target_buf, sizeof(default_target_buf), "%s.o", base);
            }
            final_dep_target = default_target_buf;
        }
    }

    const char *final_dep_file = opts->dep_file;
    char default_dep_file_buf[512];
    if ((!final_dep_file || !final_dep_file[0]) && opts->gen_deps) {
        const char *ref = opts->output_file;
        if (ref) {
            const char *dot = strrchr(ref, '.');
            if (dot) {
                size_t len = dot - ref;
                snprintf(default_dep_file_buf, sizeof(default_dep_file_buf), "%.*s.d", (int)len, ref);
            } else {
                snprintf(default_dep_file_buf, sizeof(default_dep_file_buf), "%s.d", ref);
            }
            final_dep_file = default_dep_file_buf;
        } else if (main_file) {
            const char *slash = strrchr(main_file, '/');
            const char *base = slash ? slash + 1 : main_file;
            const char *dot = strrchr(base, '.');
            if (dot) {
                size_t len = dot - base;
                snprintf(default_dep_file_buf, sizeof(default_dep_file_buf), "%.*s.d", (int)len, base);
            } else {
                snprintf(default_dep_file_buf, sizeof(default_dep_file_buf), "%s.d", base);
            }
            final_dep_file = default_dep_file_buf;
        }
    }

    /* Sprint 42: pass the main file path so (a) quoted includes in the
     * main file resolve relative to its own directory (C99 6.10.2p2,
     * not the process CWD), and (b) a missing include file becomes a
     * hard error with a diagnostic instead of a silent skip. */
    char include_err[PATH_MAX + 96];
    include_err[0] = '\0';
    /* __STDC_VERSION__ follows the -std= dialect */
    const char *std_version =
        opts->std_dialect == ZC_STD_C99 || opts->std_dialect == ZC_STD_GNU99 ? "199901L" :
        opts->std_dialect == ZC_STD_C23 || opts->std_dialect == ZC_STD_GNU23 ? "202311L" :
        /* ZC_STD_C11/ZC_STD_GNU11/ZC_STD_C17/ZC_STD_GNU17 */
        "201112L";
    char *out = zero_cc_preprocess_ext4(source, &inc_dirs, &defines,
                                        main_file, include_err, sizeof(include_err),
                                        final_dep_target, final_dep_file, opts->gen_deps,
                                        opts->emit_phony,
                                        opts->force_include_count > 0 ? (const char **)opts->force_includes : NULL,
                                        opts->force_include_count,
                                        std_version,
                                        opts->emit_preproc, opts->dump_macros);
    if (!out && include_err[0]) {
        fprintf(stderr, "%s\n", include_err);
    }

    /* The defines are fully consumed by the preprocessor call above; free
     * the strdup'd name/value strings (make asan: LeakSanitizer). */
    for (size_t d = 0; d < defines.count; d++) {
        free(defines.defs[d].name);
        free(defines.defs[d].value);
    }
    return out;
}

static uint8_t zc_compute_pic_mode(const CompileOptions *o) {
    if (o->is_pe) return ZC_PIC_NONE; if (o->is_macho) return (uint8_t)(o->is_shared ? ZC_PIC_SHLIB_NO_INTERPOSE : ZC_PIC_PIE); /* Darwin: always PIC (1595) */
    if (o->is_shared || (o->pic_flag && (o->pic_flag[4] == 'C' || o->pic_flag[4] == 'c')))
        return (uint8_t)(o->semantic_interposition > 0 ? ZC_PIC_SHLIB_INTERPOSE : ZC_PIC_SHLIB_NO_INTERPOSE);
    return (uint8_t)(o->pic_flag ? ZC_PIC_PIE : ZC_PIC_NONE);
}

/* Compile one translation unit for JIT execution. Returns the compiler on
 * success (caller owns it), NULL on failure (diagnostics already printed). */
ZeroCCCompiler *jit_compile_tu(CompileOptions *opts, const char *input, int tu_index) {
    char *source = read_file(input);
    if (!source) {
        return NULL;
    }

    if (opts->verbose) {
        const char *opt_name = "O0";
        switch (opts->opt_level) {
            case 0: opt_name = "O0"; break;
            case 1: opt_name = "O1"; break;
            case 2: opt_name = "O2"; break;
            case 3: opt_name = "O3"; break;
        }
        printf("Compiling %s with -O%s (target: %s)\n", input, opt_name,
               opts->target_arch ? opts->target_arch : "x86-64");
    }

    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    if (!comp) {
        perror("calloc");
        free(source);
        return NULL;
    }
    comp->tu_index = tu_index;
    ZeroCCISA target_isa = parse_target_arch(opts->target_arch);
    zero_cc_init_compiler_with_target(comp, target_isa);
    comp->tgt.is_thumb = (opts->is_thumb != 0); comp->tgt.is_v6m = (opts->v6m != 0); comp->tgt.no_fpu = opts->no_fpu; comp->tgt.soft_float_ok = opts->soft_float_ok != 0; comp->tgt.no_muldiv = opts->no_muldiv != 0; zc_rv32_softfp_select(comp);
    comp->is_win64_abi = opts->is_win64_abi || (opts->is_pe && (target_isa == ISA_X86_64));
    comp->tgt.is_windows = opts->is_pe && (target_isa == ISA_X86_64); comp->tgt.is_darwin = opts->is_macho;
    comp->emit_seh = (opts->emit_seh != 0);
    comp->zerocc_rt_linked = opts->zerocc_rt_linked != 0;
    comp->opts.opt_level = (OptLevel)opts->opt_level;
    comp->tgt.hosted_linux = !opts->baremetal && !opts->is_pe && !opts->is_macho;
    comp->opts.omit_frame_pointer = opts->omit_frame_pointer;
    comp->opts.disable_fib_loop = opts->is_shared || opts->is_macho || opts->disable_fib_loop;
    comp->opts.pic_mode = zc_compute_pic_mode(opts);
    comp->opts.tls_model = (uint8_t)opts->tls_model;
    comp->opts.default_visibility = (uint8_t)opts->default_visibility;
    comp->opts.no_builtin_all = opts->no_builtin_all != 0;
    comp->opts.no_builtin_count = opts->no_builtin_count;
    for (int nb = 0; nb < opts->no_builtin_count; nb++) {
        snprintf(comp->opts.no_builtin_names[nb], sizeof(comp->opts.no_builtin_names[nb]),
                 "%s", opts->no_builtin[nb]);
    }
    comp->opts.sanitize_overflow = opts->sanitize_overflow != 0;
    comp->opts.sanitize_report = opts->sanitize_report != 0;
    comp->opts.sanitize_address = opts->sanitize_address != 0;
    comp->opts.sanitize_null = opts->sanitize_null != 0;
    comp->opts.sanitize_vla_bound = opts->sanitize_vla_bound != 0;
    comp->opts.sanitize_ptr_overflow = opts->sanitize_ptr_overflow != 0;
    comp->opts.sanitize_bool = opts->sanitize_bool != 0;
    comp->opts.stack_protector = opts->stack_protector;
    comp->opts.std_dialect = opts->std_dialect;
    comp->dwarf.enabled = opts->debug_info;
    comp->dwarf.version = opts->dwarf_version ? opts->dwarf_version : 4;
    comp->opts.function_sections = opts->function_sections;
    comp->opts.data_sections = opts->data_sections;
    comp->tgt.has_avx = opts->has_avx != 0;
    comp->tgt.has_aes = opts->has_aes != 0;
    comp->tgt.has_pclmul = opts->has_pclmul != 0;
    comp->tgt.has_avx2 = opts->has_avx2 != 0;
    comp->tgt.has_avx512f = opts->has_avx512f != 0;
    comp->tgt.has_avx512bw = opts->has_avx512bw != 0;
    comp->tgt.has_avx512dq = opts->has_avx512dq != 0;
    comp->tgt.has_sve = zc_sve_enabled(opts, target_isa == ISA_AARCH64);
    comp->tgt.has_sve2 = opts->has_sve2 != 0;
    comp->tgt.has_rvv = opts->has_rvv != 0; comp->tgt.has_zvfhmin = opts->has_zvfhmin != 0;
    comp->opts.profile_generate = opts->profile_generate;
    comp->opts.profile_use = opts->profile_use;
    comp->opts.profile_file = opts->profile_generate ? opts->profile_generate_path : opts->profile_use_path;
    if (opts->profile_use && opts->profile_use_path && !comp->opts.pgo_profile) {
        comp->opts.pgo_profile = zc_pgo_load_profile(opts->profile_use_path);
    }
    comp->lex.source_filename = input;
    static char cwd_buf[1024];
    if (getcwd(cwd_buf, sizeof(cwd_buf))) {
        comp->lex.comp_dir = cwd_buf;
    }
    { int zr = zc_zir_try_jit_tu(comp, opts, input, source); if (zr) return zr > 0 ? comp : NULL; } /* Sprint 702 */
    char *prep = preprocess_with_options(source, opts, input, opts->dep_target);
    free(source);
    if (getenv("ZERO_CC_DUMP_CPP") && prep) {
        FILE *df = fopen(getenv("ZERO_CC_DUMP_CPP"), "w");
        if (df) { fputs(prep, df); fclose(df); }
    }
    if (!prep) {  /* include error already diagnosed by preprocess_with_options */
        zero_cc_compiler_free(comp);
        return NULL;
    }

    zero_cc_tokenize_c99(prep, comp);
    free(prep);

    if (opts->dump_ir) comp->opts.dump_ir = 1;
    if (opts->dump_cfg) comp->opts.dump_cfg = 1;
    if (opts->profile_opts) {
        opt_profile_enable(1);
        opt_profile_reset();
    }
    /* JIT mode (TLS in data section); Mach-O file output is AOT/PIC (1595). */
    comp->jit.mode = (opts->is_macho && !opts->run_mode) ? 0 : 1;

    zero_cc_compile_c99(comp);
    if (comp->diag.had_error) {
        fprintf(stderr, "Compile error: %s\n", comp->diag.error_msg);
        zero_cc_compiler_free(comp);
        return NULL;
    }
    return comp;
}

ZeroCCCompiler *lto_compile_tu_phase1(CompileOptions *opts, const char *source_name,
                                               const char *prep_source, int tu_index) {
    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    if (!comp) {
        perror("calloc");
        return NULL;
    }

    ZeroCCISA target_isa = parse_target_arch(opts->target_arch);
    zero_cc_init_compiler_with_target(comp, target_isa);
    comp->tgt.is_thumb = (opts->is_thumb != 0); comp->tgt.is_v6m = (opts->v6m != 0); comp->tgt.no_fpu = opts->no_fpu; comp->tgt.soft_float_ok = opts->soft_float_ok != 0; comp->tgt.no_muldiv = opts->no_muldiv != 0; zc_rv32_softfp_select(comp);
    comp->is_win64_abi = opts->is_win64_abi || (opts->is_pe && (target_isa == ISA_X86_64));
    comp->tgt.is_windows = opts->is_pe && (target_isa == ISA_X86_64); comp->tgt.is_darwin = opts->is_macho;
    comp->emit_seh = (opts->emit_seh != 0);
    comp->zerocc_rt_linked = opts->zerocc_rt_linked != 0;
    comp->opts.opt_level = (OptLevel)opts->opt_level;
    comp->tgt.hosted_linux = !opts->baremetal && !opts->is_pe && !opts->is_macho;
    comp->opts.omit_frame_pointer = opts->omit_frame_pointer;
    comp->opts.disable_fib_loop = opts->is_shared || opts->is_macho || opts->disable_fib_loop;
    comp->opts.pic_mode = zc_compute_pic_mode(opts);
    comp->opts.tls_model = (uint8_t)opts->tls_model;
    comp->opts.default_visibility = (uint8_t)opts->default_visibility;
    comp->opts.no_builtin_all = opts->no_builtin_all != 0;
    comp->opts.no_builtin_count = opts->no_builtin_count;
    for (int nb = 0; nb < opts->no_builtin_count; nb++) {
        snprintf(comp->opts.no_builtin_names[nb], sizeof(comp->opts.no_builtin_names[nb]),
                 "%s", opts->no_builtin[nb]);
    }
    comp->opts.sanitize_overflow = opts->sanitize_overflow != 0;
    comp->opts.sanitize_report = opts->sanitize_report != 0;
    comp->opts.sanitize_address = opts->sanitize_address != 0;
    comp->opts.bundled_asan = zc_bundled_asan(opts, target_isa);
    comp->opts.sanitize_null = opts->sanitize_null != 0;
    comp->opts.sanitize_vla_bound = opts->sanitize_vla_bound != 0;
    comp->opts.sanitize_ptr_overflow = opts->sanitize_ptr_overflow != 0;
    comp->opts.sanitize_bool = opts->sanitize_bool != 0;
    comp->opts.stack_protector = opts->stack_protector;
    comp->opts.std_dialect = opts->std_dialect;
    comp->dwarf.enabled = opts->debug_info;
    comp->dwarf.version = opts->dwarf_version ? opts->dwarf_version : 4;
    comp->opts.function_sections = opts->function_sections;
    comp->opts.data_sections = opts->data_sections;
    comp->tgt.has_avx = opts->has_avx != 0;
    comp->tgt.has_aes = opts->has_aes != 0;
    comp->tgt.has_pclmul = opts->has_pclmul != 0;
    comp->tgt.has_avx2 = opts->has_avx2 != 0;
    comp->tgt.has_avx512f = opts->has_avx512f != 0;
    comp->tgt.has_avx512bw = opts->has_avx512bw != 0;
    comp->tgt.has_avx512dq = opts->has_avx512dq != 0;
    comp->tgt.has_sve = zc_sve_enabled(opts, target_isa == ISA_AARCH64);
    comp->tgt.has_sve2 = opts->has_sve2 != 0;
    comp->tgt.has_rvv = opts->has_rvv != 0; comp->tgt.has_zvfhmin = opts->has_zvfhmin != 0;
    comp->opts.profile_generate = opts->profile_generate;
    comp->opts.profile_use = opts->profile_use;
    comp->opts.profile_file = opts->profile_generate ? opts->profile_generate_path : opts->profile_use_path;
    if (opts->profile_use && opts->profile_use_path && !comp->opts.pgo_profile) {
        comp->opts.pgo_profile = zc_pgo_load_profile(opts->profile_use_path);
    }
    comp->lex.source_filename = zero_cc_intern_string(comp, source_name ? source_name : "<lto>");
    static char cwd_buf[1024];
    if (getcwd(cwd_buf, sizeof(cwd_buf))) {
        comp->lex.comp_dir = cwd_buf;
    }

    bool is_jit = (opts->run_mode || (!opts->output_file && !opts->emit_object &&
                                      !opts->emit_asm && !opts->emit_preproc));
    comp->jit.mode = is_jit ? 1 : 0;
    comp->lto_mode = true;
    comp->lto_phase = 1;
    comp->tu_index = tu_index;

    zero_cc_tokenize_c99(prep_source, comp);
    if (opts->dump_ir) comp->opts.dump_ir = 1;
    if (opts->dump_cfg) comp->opts.dump_cfg = 1;
    if (opts->profile_opts) {
        opt_profile_enable(1);
        opt_profile_reset();
    }

    zero_cc_compile_c99(comp);
    if (comp->diag.had_error) {
        fprintf(stderr, "Compile error: %s\n", comp->diag.error_msg);
        zero_cc_compiler_free(comp);
        return NULL;
    }
    return comp;
}

static bool is_zir_input /* Sprint 636: .zir via loader+backend in compile_object_single */(const char *in) { size_t n = in ? strlen(in) : 0; return n >= 4 && !strcmp(in + n - 4, ".zir"); }
static int reject_zir(CompileOptions *o, const char *what) {
    for (int i = 0; i < o->input_count; i++) if (is_zir_input(o->input_files[i])) {
        fprintf(stderr, "zerocc: error: %s: textual IR input %s\n", o->input_files[i], what); return 1; } return 0; }

#include "zero_cc/driver/jit_pipeline.h"

ZeroCCISA parse_target_arch(const char *target) {
    if (!target) return ISA_X86_64;  // Default
    if (strcmp(target, "x86-64") == 0 || strcmp(target, "x86_64") == 0) return ISA_X86_64;
    if (strcmp(target, "aarch64") == 0 || strcmp(target, "arm64") == 0) return ISA_AARCH64;
    if (strcmp(target, "aarch32") == 0 || strcmp(target, "arm32") == 0 || strcmp(target, "armv7") == 0 || strcmp(target, "thumb") == 0) return ISA_AARCH32;
    if (strcmp(target, "riscv64") == 0 || strcmp(target, "riscv") == 0) return ISA_RISCV64;
    if (strcmp(target, "riscv32") == 0) return ISA_RISCV32;
    if (strstr(target, "aarch64") || strstr(target, "arm64")) return ISA_AARCH64;
    if (strstr(target, "arm") || strstr(target, "aarch32") || strstr(target, "cortex") || strstr(target, "thumb")) return ISA_AARCH32;
    if (strstr(target, "riscv32") || strstr(target, "rv32")) return ISA_RISCV32;
    if (strstr(target, "riscv64") || strstr(target, "rv64") || strstr(target, "riscv")) return ISA_RISCV64;
    if (strstr(target, "x86_64") || strstr(target, "x86-64")) return ISA_X86_64;
    fprintf(stderr, "Warning: Unknown target architecture '%s', defaulting to x86-64\n", target);
    return ISA_X86_64;
}

void zero_cc_init_compiler_with_target(ZeroCCCompiler *comp, ZeroCCISA target_isa) {
    const ZeroCCISABackend *backend = zero_cc_get_backend(target_isa);
    if (!backend) {
        fprintf(stderr, "Error: Target architecture not supported\n");
        return;
    }
    comp->tgt.isa = target_isa;
    comp->tgt.isa_backend = backend;
    int ptr_sz = zc_target_ptr_size(comp);
    type_set_target_metrics(ptr_sz, ptr_sz);
    comp->opts.omit_frame_pointer = -1; /* default: auto (omit at -O1+); CLI overrides */
    comp->loc.lookup_bound = -1; /* default: unbounded */
    comp->parse_struct_body = zero_cc_parse_struct_body;

    /* Initialize IR arenas */
    if (!ir_arena_init(&comp->ir.arena, 4096)) {
        fprintf(stderr, "Error: Failed to initialize IR arena\n");
        return;
    }
}

static int compile_preprocess(CompileOptions *opts) {
    if (opts->output_file && opts->input_count > 1) {
        fprintf(stderr, "zerocc: error: cannot specify -o with -E and multiple input files\n");
        return 1;
    }
    int rc = 0;
    for (int i = 0; i < opts->input_count; i++) {
        const char *input = opts->input_files[i];
        if (is_zir_input(input)) { fprintf(stderr, "zerocc: error: %s: textual IR input cannot be preprocessed\n", input); return 1; }
        char *source = read_file(input);
        if (!source) {
            perror(input);
            return 1;
        }
        /* gcc parity: for -E the default -MMD target/dep file are derived
         * from the input name (a.c -> a.d, target a.o), not from -o, so
         * clear output_file from the dependency defaults. */
        CompileOptions eopts = *opts;
        eopts.output_file = NULL;
        char *prep = preprocess_with_options(source, &eopts, input, NULL);
        free(source);
        if (!prep) {  /* include error already diagnosed by preprocess_with_options */
            return 1;
        }
        if (opts->output_file && i == 0) {
            FILE *f = fopen(opts->output_file, "w");
            if (!f) {
                perror(opts->output_file);
                free(prep);
                return 1;
            }
            fputs(prep, f);
            fclose(f);
        } else {
            fputs(prep, stdout);
        }
        free(prep);
    }
    return rc;
}

static inline ZeroCCFunction *find_fn_for_text_offset(ZeroCCCompiler *comp,
                                                      const size_t *order,
                                                      const size_t *extent_end,
                                                      size_t nreal,
                                                      size_t offset) {
    for (size_t i = 0; i < nreal; i++) {
        size_t fi = order[i];
        ZeroCCFunction *f = &comp->syms.functions[fi];
        if (offset >= f->text_offset && offset < extent_end[fi]) {
            return f;
        }
    }
    return NULL;
}

/* GNU ARM ld also reads the embedded imm16 as an implicit addend.
 * Clear it when a local symbol already names the exact target. */
static void clear_arm_mov_imm16(ElfWriterCtx *elf, uint16_t sec, uint64_t off) {
    if (sec == 0 || sec > elf->section_count) return;
    ElfWriterSection *section = &elf->sections[sec - 1];
    if (off > section->size || section->size - off < 4) return;
    uint8_t *site = section->data + off;
    site[0] = 0;
    site[1] &= 0xF0u;
    site[2] &= 0xF0u;
}

static inline void resolve_text_reloc_loc(ZeroCCCompiler *comp,
                                          ElfWriterCtx *elf_ctx,
                                          const size_t *order,
                                          const size_t *extent_end,
                                          size_t nreal,
                                          uint16_t text_idx,
                                          size_t patch_offset,
                                          uint16_t *out_sec_idx,
                                          uint64_t *out_sec_offset) {
    ZeroCCFunction *f = find_fn_for_text_offset(comp, order, extent_end, nreal, patch_offset);
    if (f && f->section[0]) {
        uint16_t sidx = elf_writer_section_index(elf_ctx, f->section);
        if (sidx != 0) {
            *out_sec_idx = sidx;
            *out_sec_offset = patch_offset - f->text_offset + f->named_text_sec_off;
            return;
        }
    }
    *out_sec_idx = text_idx;
    *out_sec_offset = patch_offset;
}

static inline void resolve_data_reloc_loc(ZeroCCCompiler *comp,
                                          ElfWriterCtx *elf_ctx,
                                          uint16_t data_section_idx,
                                          size_t patch_offset,
                                          uint16_t *out_sec_idx,
                                          uint64_t *out_sec_offset) {
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (!gv->name[0] || gv->alias_target[0] || gv->is_tls || gv->lto_eliminated) continue;
        size_t sz = gv->size ? gv->size : gv->type.size;
        if (patch_offset >= gv->data_offset && patch_offset < gv->data_offset + sz) {
            if (gv->section[0]) {
                uint16_t sidx = elf_writer_section_index(elf_ctx, gv->section);
                if (sidx != 0) {
                    *out_sec_idx = sidx;
                    *out_sec_offset = patch_offset - gv->data_offset + gv->named_sec_off;
                    return;
                }
            }
            break;
        }
    }
    *out_sec_idx = data_section_idx;
    *out_sec_offset = patch_offset;
}

static const char *derive_default_output(const char *input, const char *output,
                                         const char *ext, char *buf, size_t cap);

static int compile_object(CompileOptions *opts) {
    if (opts->output_file && opts->input_count > 1) {
        fprintf(stderr, "zerocc: error: cannot specify -o with -c/-S and multiple input files\n");
        return 1;
    }
    /* T1: one object/assembly output per input file. A failure in one
     * input does not stop the rest (matching gcc's batch behavior). */
    int rc = 0;
    for (int i = 0; i < opts->input_count; i++) {
        const char *input = opts->input_files[i];
        int r;
        if (opts->emit_object && zc_is_asm_cpp_input(input)) {
            char output_buf[512];
            const char *base = strrchr(input, '/');
            base = base ? base + 1 : input;
            const char *output = derive_default_output(base, opts->output_file, ".o",
                                                       output_buf, sizeof(output_buf));
            const char *dep_target = opts->dep_target;
            if (!dep_target && !opts->dep_source_target) {
                const char *slash = strrchr(output, '/');
                dep_target = slash && opts->gen_deps != ZC_DEPS_ALL ? slash + 1 : output;
            }
            r = zc_assemble_cpp_input(opts, input, output, dep_target);
        } else {
            r = compile_object_single(opts, input, opts->output_file);
        }
        if (r != 0) rc = r;
    }
    return rc;
}

/* Derive a default output name from an input path: replace the extension
 * with `ext` (append if the input has no extension).  Returns `output`
 * unchanged when non-NULL; otherwise writes the derived name into `buf`. */
static const char *derive_default_output(const char *input, const char *output,
                                         const char *ext, char *buf, size_t cap) {
    if (output) return output;
    const char *base = input;
    const char *dot = strrchr(base, '.');
    const char *slash = strrchr(base, '/');
    if (slash && (!dot || slash > dot)) base = slash + 1;
    size_t len = dot ? (size_t)(dot - base) : strlen(base);
    if (len > cap - 4) len = cap - 4;
    memcpy(buf, base, len);
    snprintf(buf + len, cap - len, "%s", ext);
    return buf;
}

int compile_object_single(CompileOptions *opts, const char *input,
                                 const char *output) {
    /* Read source file */
    char *source = read_file(input);
    if (!source) {
        return 1;
    }

    /* Determine output filename */
    static char output_buf[512];
    const char *output_path = derive_default_output(input, output, opts->is_pe ? ".obj" : ".o",
                                                    output_buf, sizeof(output_buf));

    if (opts->verbose) {
        printf("Compiling %s to object file (target: %s)\n", input,
               opts->target_arch ? opts->target_arch : "x86-64");
    }

    /* Preserve the output path for -MD; keep the historical basename for
     * the other dependency modes. Both use ".s" under -S. */
    const char *dep_target = opts->dep_target;
    if (!dep_target && !opts->dep_source_target) {
        static char dep_target_buf[512];
        const char *ref = derive_default_output(input, output,
                                                opts->emit_asm ? ".s" : ".o",
                                                dep_target_buf,
                                                sizeof(dep_target_buf));
        const char *slash = strrchr(ref, '/');
        dep_target = slash && opts->gen_deps != ZC_DEPS_ALL ? slash + 1 : ref;
    }

    /* Create compiler */
    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    if (!comp) {
        perror("calloc");
        free(source);
        return 1;
    }

    /* Initialize target ISA */
    ZeroCCISA target_isa = parse_target_arch(opts->target_arch);
    zero_cc_init_compiler_with_target(comp, target_isa);
    comp->tgt.is_thumb = (opts->is_thumb != 0); comp->tgt.is_v6m = (opts->v6m != 0); comp->tgt.no_fpu = opts->no_fpu; comp->tgt.soft_float_ok = opts->soft_float_ok != 0; comp->tgt.no_muldiv = opts->no_muldiv != 0; zc_rv32_softfp_select(comp);
    comp->is_win64_abi = opts->is_win64_abi || (opts->is_pe && (target_isa == ISA_X86_64));
    comp->tgt.is_windows = opts->is_pe && (target_isa == ISA_X86_64); comp->tgt.is_darwin = opts->is_macho;
    comp->emit_seh = (opts->emit_seh != 0);
    comp->zerocc_rt_linked = opts->zerocc_rt_linked != 0;
    comp->x86_tramp_pool_aot = zc_driver_mode_allows_wx_tramp_pool(
        opts, target_isa, comp->is_win64_abi, zc_x86_tramp_pool_requested());
    /* Store optimization level in compiler for use by AST lowering */
    comp->opts.opt_level = (OptLevel)opts->opt_level;
    comp->tgt.hosted_linux = !opts->baremetal && !opts->is_pe && !opts->is_macho;
    comp->opts.omit_frame_pointer = opts->omit_frame_pointer;
    comp->opts.disable_fib_loop = opts->is_shared || opts->is_macho || opts->disable_fib_loop;
    comp->opts.pic_mode = zc_compute_pic_mode(opts);
    comp->opts.tls_model = (uint8_t)opts->tls_model;
    comp->opts.default_visibility = (uint8_t)opts->default_visibility;
    comp->opts.no_builtin_all = opts->no_builtin_all != 0;
    comp->opts.no_builtin_count = opts->no_builtin_count;
    for (int nb = 0; nb < opts->no_builtin_count; nb++) {
        snprintf(comp->opts.no_builtin_names[nb], sizeof(comp->opts.no_builtin_names[nb]),
                 "%s", opts->no_builtin[nb]);
    }
    comp->opts.sanitize_overflow = opts->sanitize_overflow != 0;
    comp->opts.sanitize_report = opts->sanitize_report != 0;
    comp->opts.sanitize_address = opts->sanitize_address != 0;
    comp->opts.bundled_asan = zc_bundled_asan(opts, target_isa);
    comp->opts.sanitize_null = opts->sanitize_null != 0;
    comp->opts.sanitize_vla_bound = opts->sanitize_vla_bound != 0;
    comp->opts.sanitize_ptr_overflow = opts->sanitize_ptr_overflow != 0;
    comp->opts.sanitize_bool = opts->sanitize_bool != 0;
    comp->opts.stack_protector = opts->stack_protector;
    comp->opts.std_dialect = opts->std_dialect;
    comp->dwarf.enabled = opts->debug_info;
    comp->dwarf.version = opts->dwarf_version ? opts->dwarf_version : 4;
    comp->opts.function_sections = opts->function_sections;
    comp->opts.data_sections = opts->data_sections;
    comp->tgt.has_avx = opts->has_avx != 0;
    comp->tgt.has_aes = opts->has_aes != 0;
    comp->tgt.has_pclmul = opts->has_pclmul != 0;
    comp->tgt.has_avx2 = opts->has_avx2 != 0;
    comp->tgt.has_avx512f = opts->has_avx512f != 0;
    comp->tgt.has_avx512bw = opts->has_avx512bw != 0;
    comp->tgt.has_avx512dq = opts->has_avx512dq != 0;
    comp->tgt.has_sve = zc_sve_enabled(opts, target_isa == ISA_AARCH64);
    comp->tgt.has_sve2 = opts->has_sve2 != 0;
    comp->tgt.has_rvv = opts->has_rvv != 0; comp->tgt.has_zvfhmin = opts->has_zvfhmin != 0;
    comp->opts.profile_generate = opts->profile_generate;
    comp->opts.profile_use = opts->profile_use;
    comp->opts.profile_file = opts->profile_generate ? opts->profile_generate_path : opts->profile_use_path;
    if (opts->profile_use && opts->profile_use_path && !comp->opts.pgo_profile) {
        comp->opts.pgo_profile = zc_pgo_load_profile(opts->profile_use_path);
    }
    comp->lex.source_filename = input;
    static char cwd_buf[1024];
    if (getcwd(cwd_buf, sizeof(cwd_buf))) {
        comp->lex.comp_dir = cwd_buf;
    }

    if (is_zir_input(input)) { /* Sprint 636: load + backend entry, no C parsing */
        static char zir_buf[512];
        const char *asm_path = opts->emit_asm ? derive_default_output(input, output, ".s", zir_buf, sizeof(zir_buf)) : NULL;
        return zc_zir_compile_input(comp, opts, input, asm_path, output_path, source, write_compiled_object); }
    /* Preprocess (with -I include dirs, -D defines, and -MMD/-MF/-MT) */
    char *prep = preprocess_with_options(source, opts, input, dep_target);
    free(source);
    if (getenv("ZERO_CC_DUMP_CPP") && prep) {
        FILE *df = fopen(getenv("ZERO_CC_DUMP_CPP"), "w");
        if (df) { fputs(prep, df); fclose(df); }
    }
    if (!prep) {  /* include error already diagnosed by preprocess_with_options */
        zero_cc_compiler_free(comp);
        return 1;
    }

    comp->opts.lto_requested = opts->lto != 0;
    char *lto_prep_copy = (opts->lto && !opts->emit_asm) ? strdup(prep) : NULL;

    /* Tokenize */
    zero_cc_tokenize_c99(prep, comp);
    free(prep);

    /* Enable IR dump if requested */
    if (opts->dump_ir) {
        comp->opts.dump_ir = 1;
    }

    /* Enable CFG dump if requested (Sprint 35 Phase 2) */
    if (opts->dump_cfg) {
        comp->opts.dump_cfg = 1;
    }

    /* Enable optimization profiling if requested (Sprint 35 Phase 4: the
     * AOT path previously dumped a disabled profile). */
    if (opts->profile_opts) {
        opt_profile_enable(1);
        opt_profile_reset();
    }

    /* Enable assembly emission if requested */
    if (opts->emit_asm) {
        comp->asm_st.emit = 1;
        /* Open output file for assembly (source.c -> source.s) */
        static char out_buf[512];
        const char *out_path = derive_default_output(input, output, ".s",
                                                     out_buf, sizeof(out_buf));
        comp->asm_st.out = fopen(out_path, "w");
        if (!comp->asm_st.out) {
            perror("fopen");
            free(lto_prep_copy);
            zero_cc_compiler_free(comp);
            return 1;
        }
        if (opts->is_macho) fprintf(comp->asm_st.out, "\t.section\t__TEXT,__text\n"); if (comp->tgt.isa == ISA_AARCH32) {
            if (comp->tgt.is_thumb) {
                fprintf(comp->asm_st.out, "\t.syntax\tunified\n\t.thumb\n%s", zc_a32_softfp(comp) ? "\t.fpu\tsoftvfp\n" : "");
            } else {
                fprintf(comp->asm_st.out, "\t.arch\tarmv7ve\n\t.fpu\t%s\n", zc_a32_softfp(comp) ? "softvfp" : "vfpv3-d16");
            }
        }
        if (opts->verbose) {
            printf("Writing assembly to: %s\n", out_path);
        }
    }

    /* Compile */
    zero_cc_compile_c99(comp);
    if (comp->diag.had_error) {
        fprintf(stderr, "Compile error: %s\n", comp->diag.error_msg);
        free(lto_prep_copy);
        zero_cc_compiler_free(comp);
        return 1;
    }

    /* Dump optimization profile if requested */
    if (opts->profile_opts) {
        opt_profile_dump(stderr);
    }

    int write_rc = write_compiled_object(comp, opts, output_path, lto_prep_copy);
    free(lto_prep_copy);
    zero_cc_compiler_free(comp);
    return write_rc;
}

int write_compiled_object(ZeroCCCompiler *comp, CompileOptions *opts,
                                 const char *output_path, const char *lto_prep_source) {
    zc_note_helper_refs(comp, opts);
    if (opts->verbose) {
        printf("Writing object file: %s\n", output_path);
    }

    if (!opts->emit_asm && (opts->is_pe || opts->is_macho) && comp->out.text_alignment > 16) {
        fprintf(stderr, "zerocc: error: inline .p2align 5 requires ELF object output\n");
        return 1;
    }

    if (opts->emit_asm && opts->is_macho) { emit_asm_data_sections_darwin(comp); return 0; } if (opts->emit_asm && opts->is_pe) { emit_asm_data_sections(comp); return 0; }
    if (opts->is_pe) {
        if (!zero_cc_pe_write_coff_obj_from_comp(output_path, comp)) {
            fprintf(stderr, "zerocc: error writing COFF object file: %s\n", output_path);
            return 1;
        }
        return 0;
    }

    if (opts->is_macho) {
        if (!zero_cc_macho_write_obj_from_comp(output_path, comp)) {
            fprintf(stderr, "zerocc: error writing Mach-O object file: %s\n", output_path);
            return 1;
        }
        return 0;
    }

    /* Initialize ELF writer from target traits */
    const TargetTraits *traits = zc_target_traits(comp);
    ElfWriterCtx elf_ctx;
    elf_writer_init(&elf_ctx, (ElfMachineType)traits->elf_machine, traits->is_32bit);

    /* If -ffunction-sections is enabled, assign each function to its own section .text.<name> */
    if (comp->opts.function_sections) {
        for (size_t i = 0; i < comp->syms.function_count; i++) {
            ZeroCCFunction *f = &comp->syms.functions[i];
            if (f->name[0] && !f->is_prototype && !f->is_external && !f->is_object && !f->lto_eliminated) {
                if (!f->section[0]) {
                    const char *fn_sym = zero_cc_fn_emit_symbol(f);
                    snprintf(f->section, sizeof(f->section), ".text.%s", fn_sym);
                }
            }
        }
    }

    /* If -fdata-sections is enabled, assign each global variable to .bss.<name>, .rodata.<name>, or .data.<name> */
    if (comp->opts.data_sections) {
        for (size_t i = 0; i < comp->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (gv->name[0] && !gv->alias_target[0] && !gv->is_tls && !gv->is_rodata && !gv->lto_eliminated) {
                if (!gv->section[0]) {
                    if (gv->is_bss) {
                        snprintf(gv->section, sizeof(gv->section), ".bss.%.58s", gv->name);
                    } else if (gv->type.is_const) {
                        snprintf(gv->section, sizeof(gv->section), ".rodata.%.55s", gv->name);
                    } else {
                        snprintf(gv->section, sizeof(gv->section), ".data.%.57s", gv->name);
                    }
                }
            }
        }
    }

    /* Add .text section (if any functions remain in default .text) */
    bool has_default_text = false;
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *f = &comp->syms.functions[i];
        if (f->name[0] && !f->is_prototype && !f->is_external && !f->is_object && !f->lto_eliminated) {
            if (!f->section[0]) { has_default_text = true; break; }
        }
    }
    if (has_default_text && comp->out.text_section.length > 0) {
        size_t text_align = comp->out.text_alignment > 16 ? comp->out.text_alignment : 16;
        elf_writer_add_section(&elf_ctx, ".text",
                               (uint8_t*)comp->out.text_section.data,
                               comp->out.text_section.length,
                               ELF_SHT_PROGBITS,
                               ELF_SHF_ALLOC | ELF_SHF_EXECINSTR,
                               text_align);
    }

    /* Add .rodata section */
    if (comp->out.rodata_section.length > 0) {
        elf_writer_add_section(&elf_ctx, ".rodata",
                               (uint8_t*)comp->out.rodata_section.data,
                               comp->out.rodata_section.length,
                               ELF_SHT_PROGBITS,
                               ELF_SHF_ALLOC,
                               8);
    }

    /* Add .data section - the section alignment must be at least the
     * maximum alignment of any object it holds, or the linker places
     * the section (and its _Alignas(N) objects) too low (C11 6.7.5). */
    size_t data_align = 8;
    bool has_default_data = false;
    for (size_t gi = 0; gi < comp->syms.global_var_count; gi++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[gi];
        if (gv->is_bss || gv->is_tls || gv->is_rodata || gv->lto_eliminated) continue;
        if (!gv->section[0]) has_default_data = true;
        size_t ga = gv->type.align > 0 ? gv->type.align : 8;
        if (ga > data_align) data_align = ga;
    }
    if (has_default_data && comp->out.data_section.length > 0) {
        elf_writer_add_section(&elf_ctx, ".data",
                               (uint8_t*)comp->out.data_section.data,
                               comp->out.data_section.length,
                               ELF_SHT_PROGBITS,
                               ELF_SHF_ALLOC | ELF_SHF_WRITE,
                               data_align);
    }

    /* Add .bss section (zero-initialized globals above threshold) */
    size_t bss_total = 0;
    size_t bss_align = 8;
    bool has_default_bss = false;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        if (comp->syms.global_vars[i].is_bss && !comp->syms.global_vars[i].is_tls &&
            !comp->syms.global_vars[i].lto_eliminated) {
            if (!comp->syms.global_vars[i].section[0]) has_default_bss = true;
            size_t end = comp->syms.global_vars[i].data_offset + comp->syms.global_vars[i].size + (comp->opts.sanitize_address ? 32 : 0);
            if (end > bss_total) bss_total = end;
            size_t ga = comp->syms.global_vars[i].type.align > 0 ? comp->syms.global_vars[i].type.align : 8;
            if (ga > bss_align) bss_align = ga;
        }
    }
    if (has_default_bss && bss_total > 0) {
        /* NOBITS section - no file payload, just zero-filled at load */
        elf_writer_add_section(&elf_ctx, ".bss",
                               NULL, bss_total,
                               ELF_SHT_NOBITS,
                               ELF_SHF_ALLOC | ELF_SHF_WRITE,
                               bss_align);
    }

    /* Add .tdata (initialized TLS) and .tbss (uninitialized TLS) sections.
     * The TLS backend (tls_backend.c) packs the block; each _Thread_local
     * variable gets a symbol in its section, and OP_TLS_LEA accesses get
     * R_X86_64_TPOFF32 relocations (initial-exec static TLS). */
    size_t tls_align = comp->out.tls_block_align > 0 ? comp->out.tls_block_align : 8;
    if (comp->out.tls_data_section.length > 0) {
        elf_writer_add_section(&elf_ctx, ".tdata",
                               (uint8_t*)comp->out.tls_data_section.data,
                               comp->out.tls_data_section.length,
                               ELF_SHT_PROGBITS,
                               ELF_SHF_ALLOC | ELF_SHF_WRITE | 0x400 /* SHF_TLS */,
                               tls_align);
    }
    if (comp->out.tls_bss_size > 0) {
        uint8_t *tbss_zeros = (uint8_t *)calloc(comp->out.tls_bss_size, 1);
        if (tbss_zeros) {
            elf_writer_add_section(&elf_ctx, ".tbss",
                                   tbss_zeros, comp->out.tls_bss_size,
                                   ELF_SHT_NOBITS,
                                   ELF_SHF_ALLOC | ELF_SHF_WRITE | 0x400 /* SHF_TLS */,
                                   tls_align);
            free(tbss_zeros);
        }
    }

    zc_assign_data_rel_ro(comp); /* Joint 10.5b */
    /* ---- Named sections: GNU __attribute__((section("name"))) & -fdata-sections ----
     * Objects placed in a named ELF section.  Their bytes are copied out of
     * data_section into a dedicated PROGBITS section (NOBITS for BSS-like),
     * and each object's symbol is emitted in that named section (below).
     * Relocations target the symbol, so every reference resolves to the named
     * section. */
    {
        size_t gvn = comp->syms.global_var_count;
        size_t max_ns = gvn + 16;
        char (*ns_names)[64] = calloc(max_ns, 64);
        size_t *ns_size = calloc(max_ns, sizeof(size_t));
        size_t *ns_align = calloc(max_ns, sizeof(size_t));
        bool *ns_bss = calloc(max_ns, sizeof(bool));
        bool *ns_rodata = calloc(max_ns, sizeof(bool));
        int ns_count = 0;
        if (ns_names && ns_size && ns_align && ns_bss && ns_rodata) {
            for (size_t k = 0; k < max_ns; k++) { ns_size[k] = 0; ns_align[k] = 8; ns_bss[k] = false; ns_rodata[k] = false; }

            for (size_t i = 0; i < gvn; i++) {
                ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
                if (!gv->name[0] || !gv->section[0] || gv->alias_target[0] || gv->is_tls || gv->lto_eliminated) continue;
                int si = -1;
                for (int k = 0; k < ns_count; k++)
                    if (strcmp(ns_names[k], gv->section) == 0) { si = k; break; }
                if (si < 0) {
                    if (ns_count >= (int)max_ns) { gv->section[0] = '\0'; continue; } /* degrade to .data */
                    si = ns_count++;
                    strncpy(ns_names[si], gv->section, 63);
                    ns_names[si][63] = '\0';
                    ns_size[si] = 0; ns_align[si] = 8; ns_bss[si] = false; ns_rodata[si] = false;
                }
                size_t al = gv->type.align > 0 ? gv->type.align : 8;
                if (al > ns_align[si]) ns_align[si] = al;
                size_t cur = ns_size[si] + ((al - (ns_size[si] % al)) % al);
                gv->named_sec_off = cur;
                cur += gv->size;
                if (cur > ns_size[si]) ns_size[si] = cur;
                if (gv->is_bss) ns_bss[si] = true;
                if (strncmp(ns_names[si], ".rodata", 7) == 0) ns_rodata[si] = true;
            }

            for (int k = 0; k < ns_count; k++) {
                size_t total = ns_size[k];
                if (total == 0) continue;
                if (ns_bss[k]) {
                    elf_writer_add_section(&elf_ctx, ns_names[k], NULL, total,
                                           ELF_SHT_NOBITS, ELF_SHF_ALLOC | ELF_SHF_WRITE,
                                           ns_align[k]);
                } else {
                    uint8_t *buf = (uint8_t *)calloc(total, 1);
                    if (!buf) continue;
                    for (size_t i = 0; i < gvn; i++) {
                        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
                        if (gv->lto_eliminated || strcmp(gv->section, ns_names[k]) != 0) continue;
                        if (!gv->is_bss && gv->size > 0 &&
                            gv->data_offset + gv->size <= comp->out.data_section.length) {
                            memcpy(buf + gv->named_sec_off,
                                   comp->out.data_section.data + gv->data_offset, gv->size);
                        }
                    }
                    uint64_t sflags = ns_rodata[k] ? ELF_SHF_ALLOC : (ELF_SHF_ALLOC | ELF_SHF_WRITE);
                    elf_writer_add_section(&elf_ctx, ns_names[k], buf, total,
                                           ELF_SHT_PROGBITS, sflags,
                                           ns_align[k]);
                    free(buf); /* copied into the writer */
                }
            }
        }
        free(ns_names);
        free(ns_size);
        free(ns_align);
        free(ns_bss);
        free(ns_rodata);
    }

    /* ---- Named text sections: GNU __attribute__((section("name"))) & -ffunction-sections ----
     * A function's code is emitted into text_section as usual (JIT-safe).  At -c
     * emission, each function with a section is copied out of text_section into a
     * dedicated PROGBITS|EXECINSTR section and its symbol is emitted there (below).
     * The function's extent in text_section is [text_offset, next-function-text_offset)
     * (or to the end of the section for the last one); a contiguous copy preserves
     * the function's internal relative offsets. */
    size_t fcn = comp->syms.function_count;
    size_t max_nts = fcn + 16;
    char (*nts_names)[64] = calloc(max_nts, 64);
    size_t *nts_size = calloc(max_nts, sizeof(size_t));
    size_t *nts_align = calloc(max_nts, sizeof(size_t));
    int nts_count = 0;

    size_t *extent_end = (size_t *)calloc(fcn ? fcn : 1, sizeof(size_t));
    size_t *order = (size_t *)calloc(fcn ? fcn : 1, sizeof(size_t));
    size_t nreal = 0;
    for (size_t i = 0; i < fcn; i++) {
        ZeroCCFunction *f = &comp->syms.functions[i];
        if (f->name[0] && !f->is_prototype && !f->is_external && !f->is_object && !f->lto_eliminated) {
            order[nreal++] = i;
        }
    }
    /* insertion sort by text_offset (n is small) */
    for (size_t i = 1; i < nreal; i++) {
        size_t key = order[i]; size_t j = i;
        while (j > 0 && comp->syms.functions[order[j - 1]].text_offset > comp->syms.functions[key].text_offset) {
            order[j] = order[j - 1]; j--;
        }
        order[j] = key;
    }
    for (size_t i = 0; i < nreal; i++) {
        size_t fi = order[i];
        size_t end = (i + 1 < nreal) ? comp->syms.functions[order[i + 1]].text_offset
                                     : comp->out.text_section.length;
        extent_end[fi] = end;
    }

    if (nts_names && nts_size && nts_align) {
        /* lay out sectioned functions in named sections (in text_offset order) */
        for (size_t i = 0; i < nreal; i++) {
            size_t fi = order[i];
            ZeroCCFunction *f = &comp->syms.functions[fi];
            if (!f->section[0]) continue;
            int si = -1;
            for (int k = 0; k < nts_count; k++)
                if (strcmp(nts_names[k], f->section) == 0) { si = k; break; }
            if (si < 0) {
                if (nts_count >= (int)max_nts) { f->section[0] = '\0'; continue; } /* degrade to .text */
                si = nts_count++;
                strncpy(nts_names[si], f->section, 63);
                nts_names[si][63] = '\0';
                nts_size[si] = 0;
                nts_align[si] = 16;
            }
            if (f->text_alignment > 16) {
                /* Preserve the start's residue so padding inside the copied
                 * function still aligns the requested instruction address. */
                nts_size[si] += (f->text_offset - nts_size[si]) & (f->text_alignment - 1);
                if (f->text_alignment > nts_align[si]) nts_align[si] = f->text_alignment;
            }
            f->named_text_sec_off = nts_size[si];
            nts_size[si] += extent_end[fi] - f->text_offset;
        }

        /* emit the named text sections (copy the code bytes out of text_section) */
        for (int k = 0; k < nts_count; k++) {
            size_t total = nts_size[k];
            if (total == 0) continue;
            uint8_t *buf = (uint8_t *)calloc(total, 1);
            if (!buf) continue;
            if (nts_align[k] > 16) memset(buf, 0x90, total); /* x86 placement padding */
            for (size_t i = 0; i < nreal; i++) {
                size_t fi = order[i];
                ZeroCCFunction *f = &comp->syms.functions[fi];
                if (strcmp(f->section, nts_names[k]) != 0) continue;
                size_t sz = extent_end[fi] - f->text_offset;
                if (f->text_offset + sz <= comp->out.text_section.length)
                    memcpy(buf + f->named_text_sec_off,
                           comp->out.text_section.data + f->text_offset, sz);
            }
            elf_writer_add_section(&elf_ctx, nts_names[k], buf, total,
                                   ELF_SHT_PROGBITS, ELF_SHF_ALLOC | ELF_SHF_EXECINSTR, nts_align[k]);
            free(buf); /* copied into the writer */
        }
    }
    free(nts_names);
    free(nts_size);
    free(nts_align);

    /* Resolve real section indices: empty sections are not emitted, so the
     * positions of later sections shift (a no-.text object has .data at 1). */
    uint16_t text_idx = elf_writer_section_index(&elf_ctx, ".text");
    uint16_t rodata_idx = elf_writer_section_index(&elf_ctx, ".rodata");
    uint16_t data_idx = elf_writer_section_index(&elf_ctx, ".data");
    uint16_t tdata_idx = elf_writer_section_index(&elf_ctx, ".tdata");
    uint16_t tbss_idx = elf_writer_section_index(&elf_ctx, ".tbss");
    uint16_t bss_idx = elf_writer_section_index(&elf_ctx, ".bss");

    /* Add .rodata section symbol first (needed for string literal relocations) */
    /* Section symbols must come before global symbols for correct sh_info calculation */
    int rodata_symbol_idx = 0;
    if (comp->out.rodata_section.length > 0 && rodata_idx != 0) {
        elf_writer_add_symbol(&elf_ctx, ".rodata",
                              ELF_STB_LOCAL, ELF_STT_SECTION,
                              rodata_idx,  /* .rodata section index */
                              0, 0);
        rodata_symbol_idx = elf_ctx.symbol_count;
    }
    if (comp->out.data_section.length > 0 && data_idx != 0) {
        elf_writer_add_symbol(&elf_ctx, ".data",
                              ELF_STB_LOCAL, ELF_STT_SECTION,
                              data_idx,  /* .data section index */
                              0, 0);
    }
    if (comp->out.text_section.length > 0 && text_idx != 0) {
        elf_writer_add_symbol(&elf_ctx, ".text",
                              ELF_STB_LOCAL, ELF_STT_SECTION,
                              text_idx,  /* .text section index */
                              0, 0);
    }

    /* Add symbols for functions */
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *fn = &comp->syms.functions[i];
        if (fn->lto_eliminated) continue;
        /* Nested functions may share source names across enclosing
         * functions; they are emitted (and referenced by call relocs) under
         * their unique mangled name. `__asm`-labeled functions are renamed
         * the same way (zero_cc_fn_emit_symbol covers both). */
        const char *fn_sym = zero_cc_fn_emit_symbol(fn);
        /* Sprint 975: an extern _Thread_local object entry duplicates the
         * is_tls global's STT_TLS symbol; emitting both (NOTYPE + TLS)
         * makes GNU ld reject the TPOFF32 reference as mismatched. */
        if (fn->is_object) {
            bool tls_gv = false;
            for (size_t k = 0; k < comp->syms.global_var_count; k++) {
                if (comp->syms.global_vars[k].is_tls &&
                    strcmp(comp->syms.global_vars[k].name, fn->name) == 0) { tls_gv = true; break; }
            }
            if (tls_gv) continue;
        }
        if (fn->name[0]) {
            if (fn->is_prototype) {
                /* Skip forward prototype if a real definition exists in this TU */
                bool has_def = false;
                for (size_t k = 0; k < comp->syms.function_count; k++) {
                    if (k != i && !comp->syms.functions[k].is_prototype && !comp->syms.functions[k].is_external &&
                        !comp->syms.functions[k].lto_eliminated &&
                        strcmp(comp->syms.functions[k].name, fn->name) == 0) {
                        has_def = true;
                        break;
                    }
                }
                if (has_def) continue;
                /* Prototypes for functions that are declared but never CALLED
                 * in this TU must not become undefined global symbols in the
                 * object: GNU ld pulls archive members to resolve them, so a
                 * mere <stdio.h> include would drag in musl's vfprintf/vfscanf
                 * objects (whose soft-float 128-bit helpers are absent from
                 * the riscv32 musl cross shim) and break the link. */
                bool prot_ref = false;
                for (size_t r = 0; r < comp->out.reloc_count; r++) {
                    if (strcmp(comp->out.relocs[r].target_symbol, fn_sym) == 0) {
                        prot_ref = true;
                        break;
                    }
                }
                if (!prot_ref && !fn->alias_target[0]) continue;
            }
            if (fn->is_external) {
                bool referenced = false;
                for (size_t r = 0; r < comp->out.reloc_count; r++) {
                    if (strcmp(comp->out.relocs[r].target_symbol, fn_sym) == 0) {
                        referenced = true;
                        break;
                    }
                }
                if (!referenced) continue;
            }

            /* Estimate function size (simplified - in reality would need more analysis) */
            size_t fn_size = 0;  /* Could be computed from next function's offset */
            int binding = fn->is_static ? ELF_STB_LOCAL : (fn->is_weak ? ELF_STB_WEAK : ELF_STB_GLOBAL);
            int sym_type = (fn->is_external || fn->is_prototype) ? ELF_STT_NOTYPE : ELF_STT_FUNC;
            if (fn->section[0]) {
                /* Sprint 108: function in a named section - symbol lives in the
                 * named text section at its placed offset.  If the section was not
                 * emitted (zero size), fall through to .text where the code is. */
                uint16_t nti = elf_writer_section_index(&elf_ctx, fn->section);
                if (nti != 0) {
                    uint64_t fn_val = fn->named_text_sec_off;
                    if (comp->tgt.isa == ISA_AARCH32 && (comp->tgt.is_thumb || comp->tgt.is_v6m) && !fn->is_prototype && !fn->is_external) {
                        fn_val |= 1;
                    }
                    elf_writer_add_symbol_vis(&elf_ctx, fn_sym, binding, sym_type,
                                              nti, fn_val, fn_size, (ElfSymbolVisibility)fn->visibility);
                    continue;
                }
            }
            int section_idx = SHN_UNDEF;  // Default to undefined
            if (!fn->is_prototype && !fn->is_external) {
                section_idx = text_idx;  // Compiled functions go in .text
            }
            uint64_t fn_val = fn->text_offset;
            if (fn->alias_target[0]) {
                /* Sprint 1486: alias symbol synonyms the target in .text. */
                for (size_t k = 0; k < comp->syms.function_count; k++) {
                    ZeroCCFunction *tf = &comp->syms.functions[k];
                    if (!tf->is_prototype && !tf->is_external &&
                        strcmp(tf->name, fn->alias_target) == 0) {
                        section_idx = text_idx; fn_val = tf->text_offset;
                        sym_type = ELF_STT_FUNC; break;
                    }
                }
            }
            if (comp->tgt.isa == ISA_AARCH32 && (comp->tgt.is_thumb || comp->tgt.is_v6m) && !fn->is_prototype && !fn->is_external) {
                fn_val |= 1;
            }
            elf_writer_add_symbol_vis(&elf_ctx, fn_sym, binding, sym_type,
                                      section_idx, fn_val, fn_size, (ElfSymbolVisibility)fn->visibility);
        }
    }

    /* Add symbols for global variables (.data / .bss sections) */
    int data_section_idx = data_idx;
    int bss_section_idx = bss_idx;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->lto_eliminated) continue;
        if (gv->name[0]) {
            /* GNU alias entry: no storage, no ELF symbol (uses resolve to
             * the target's symbol at lowering time). */
            if (gv->alias_target[0]) continue;
            int binding = gv->is_static ? ELF_STB_LOCAL : (gv->is_weak ? ELF_STB_WEAK : ELF_STB_GLOBAL);
            ElfSymbolVisibility gvis = (ElfSymbolVisibility)gv->visibility;
            if (gv->is_tls && gv->is_extern) {
                /* Sprint 975: extern TLS declaration: undefined STT_TLS
                 * symbol; TPOFF32 relocs resolve against the defining TU. */
                elf_writer_add_symbol_vis(&elf_ctx, gv->name, binding, ELF_STT_TLS, SHN_UNDEF, 0, 0, gvis);
                continue;
            }
            if (gv->is_tls) {
                /* TLS variable: symbol lives in .tdata or .tbss at its
                 * in-block offset (data_offset was patched by finalize). */
                size_t tdata_len = comp->out.tls_data_section.length;
                if (gv->data_offset < tdata_len) {
                    elf_writer_add_symbol_vis(&elf_ctx, gv->name, binding, ELF_STT_TLS,
                                              tdata_idx, gv->data_offset, gv->size, gvis);
                } else {
                    elf_writer_add_symbol_vis(&elf_ctx, gv->name, binding, ELF_STT_TLS,
                                              tbss_idx, gv->data_offset - tdata_len, gv->size, gvis);
                }
                continue;
            }
            if (gv->is_rodata) {
                /* Sprint 636: zir rodata blob; data_offset is the
                 * .rodata offset of the blob. */
                elf_writer_add_symbol_vis(&elf_ctx, gv->name, binding, ELF_STT_OBJECT,
                                          rodata_idx, gv->data_offset, gv->size, gvis);
                continue;
            }
            if (gv->section[0]) {
                /* Named-section object: symbol lives in the named section at
                 * its placed offset.  If the section was not emitted (zero
                 * total size), fall through to .data/.bss where the bytes are. */
                uint16_t nsi = elf_writer_section_index(&elf_ctx, gv->section);
                if (nsi != 0) {
                    elf_writer_add_symbol_vis(&elf_ctx, gv->name, binding, ELF_STT_OBJECT,
                                              nsi, gv->named_sec_off, gv->size, gvis);
                    continue;
                }
            }
            elf_writer_add_symbol_vis(&elf_ctx, gv->name, binding, ELF_STT_OBJECT,
                                      gv->is_bss ? bss_section_idx : data_section_idx,
                                      gv->data_offset, gv->size, gvis);
        }
    }

    /* Architecture-specific relocation types */
    int reloc_type_call, reloc_type_rodata;
    int addend_call, addend_rodata;

    switch (comp->tgt.isa) {
        case ISA_X86_64:
            reloc_type_call = 4;   /* R_X86_64_PLT32 */
            reloc_type_rodata = 2; /* R_X86_64_PC32 */
            addend_call = -4;
            addend_rodata = -4;
            break;
        case ISA_AARCH64:
            reloc_type_call = 283;  /* R_AARCH64_CALL26 */
            reloc_type_rodata = 274; /* R_AARCH64_ADR_PREL_LO21 */
            addend_call = 0;
            addend_rodata = 0;
            break;
        case ISA_AARCH32:
            if (comp->tgt.is_thumb || comp->tgt.is_v6m) {
                reloc_type_call = 10;   /* R_ARM_THM_CALL */
                reloc_type_rodata = comp->tgt.is_v6m ? 2 : 47; /* ABS32 : THM_MOVW */
            } else {
                reloc_type_call = 28;   /* R_ARM_CALL */
                reloc_type_rodata = 43; /* R_ARM_MOVW_ABS_NC */
            }
            addend_call = 0;
            addend_rodata = 0;
            break;
        case ISA_RISCV64:
        case ISA_RISCV32:
            reloc_type_call = 19;   /* R_RISCV_CALL_PLT (auipc+jalr) */
            reloc_type_rodata = 24; /* R_RISCV_PCREL_LO12_I */
            addend_call = 0;
            addend_rodata = 0;
            break;
        default:
            reloc_type_call = 4;
            reloc_type_rodata = 2;
            addend_call = -4;
            addend_rodata = -4;
            break;
    }

    /* Add relocation entries for external function calls and symbol address loads */
    int reloc_type_hi20 = 23;  /* R_RISCV_PCREL_HI20 (auipc half of a global load) */
    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        int symbol_idx = 0;
        for (int j = 0; j < elf_ctx.symbol_count; j++) {
            if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset, r->target_symbol) == 0) {
                symbol_idx = j + 1;
                break;
            }
        }
        /* GCC __builtin_X -> X call alias: at lowering time the alias target
         * may not have been visible yet (cross-TU: X is defined in another
         * input file, or is a libc symbol - the FORTIFY __X_chk family).
         * Without this the call keeps the __builtin_X name, matches no
         * object symbol, and the binary carries a `call +0` stub that
         * segfaults if executed (c-torture execute/builtins *chk.c). The
         * dlsym probe keeps unknown __builtin_X names on the legacy stub
         * path rather than inventing phantom undefined symbols that could
         * break static cross links. */
        if (symbol_idx == 0 && r->is_call &&
            strncmp(r->target_symbol, "__builtin_", 10) == 0) {
            const char *alias = r->target_symbol + 10;
            for (int j = 0; j < elf_ctx.symbol_count; j++) {
                if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset, alias) == 0) {
                    symbol_idx = j + 1;
                    break;
                }
            }
            bool is_chk_alias = (strncmp(alias, "__", 2) == 0 && strstr(alias, "_chk") != NULL);
            if (symbol_idx == 0 && (dlsym(RTLD_DEFAULT, alias) || is_chk_alias)) {
                elf_writer_add_symbol(&elf_ctx, alias, ELF_STB_GLOBAL,
                                      ELF_STT_NOTYPE, SHN_UNDEF, 0, 0);
                symbol_idx = (int)elf_ctx.symbol_count;
            }
        }
        if (symbol_idx == 0 && r->target_symbol[0]) {
            /* Undefined references must be STT_NOTYPE (as gcc emits). An
             * STT_FUNC UND makes GNU ld bind to libc's non-IFUNC alias of
             * memcpy/memset/..., skipping the IRELATIVE slot and crashing
             * static glibc startup (__libc_setup_tls memcpy). */
            elf_writer_add_symbol(&elf_ctx, r->target_symbol, ELF_STB_GLOBAL,
                                  ELF_STT_NOTYPE, SHN_UNDEF, 0, 0);
            symbol_idx = (int)elf_ctx.symbol_count;
        }
        uint16_t cur_sec = text_idx;
        uint64_t cur_off = r->text_patch_offset;
        resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, r->text_patch_offset, &cur_sec, &cur_off);

        if (r->is_call) {
            elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx, reloc_type_call, addend_call);
        } else if (r->is_tls) {
            int tls_rt = 0; int64_t tls_add = 0;
            zc_x86_tls_elf_reloc(r->addr_mat_kind, &tls_rt, &tls_add);
            elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx, tls_rt, tls_add);
        } else if (symbol_idx > 0) {
            if ((comp->tgt.isa == ISA_RISCV64 || comp->tgt.isa == ISA_RISCV32) &&
                r->text_patch_offset >= 4) {
                uint16_t hi_sec = text_idx; uint64_t hi_off = r->text_patch_offset - 4;
                resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, r->text_patch_offset - 4, &hi_sec, &hi_off);
                /* RISC-V psABI: The auipc instruction at (patch_offset - 4) gets
                 * R_RISCV_PCREL_HI20 targeting symbol_idx (with addend 0).
                 * The following instruction at patch_offset gets R_RISCV_PCREL_LO12_I
                 * targeting a local label placed at the auipc's address (with addend 0). */
                char lbl[64];
                snprintf(lbl, sizeof(lbl), ".Lpcrel_sym_%zu", i);
                elf_writer_add_symbol(&elf_ctx, lbl,
                                      ELF_STB_LOCAL, ELF_STT_NOTYPE,
                                      hi_sec,
                                      hi_off,
                                      0);
                int label_sym_idx = elf_ctx.symbol_count;

                int rv_hi_rt = (r->addr_mat_kind == ZC_ADDR_GOT_PCREL) ? 20 /* R_RISCV_GOT_HI20 */ : reloc_type_hi20;
                elf_writer_add_relocation(&elf_ctx, hi_sec, hi_off, symbol_idx, rv_hi_rt, 0);
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, label_sym_idx, reloc_type_rodata, 0);
            } else if (comp->tgt.isa == ISA_AARCH64 && r->text_patch_offset >= 4) {
                uint16_t hi_sec = text_idx; uint64_t hi_off = r->text_patch_offset - 4;
                resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, r->text_patch_offset - 4, &hi_sec, &hi_off);
                bool a64_got = (r->addr_mat_kind == ZC_ADDR_GOT_PCREL);
                elf_writer_add_relocation(&elf_ctx, hi_sec, hi_off, symbol_idx,
                                          a64_got ? 311 /* R_AARCH64_ADR_GOT_PAGE */ : 275 /* R_AARCH64_ADR_PREL_PG_HI21 */, 0);
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx,
                                          a64_got ? 312 /* R_AARCH64_LD64_GOT_LO12_NC */ : 277 /* R_AARCH64_ADD_ABS_LO12_NC */, 0);
            } else if (comp->tgt.isa == ISA_AARCH32 && (comp->tgt.is_v6m || r->addr_mat_kind >= ZC_ADDR_RIP_REL)) {
                /* Pool word carries the implicit addend; r_addend stays 0
                 * or GNU ld double-counts it (Joint 10.5c). */
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx,
                    comp->tgt.is_v6m ? 2 : r->addr_mat_kind == ZC_ADDR_GOT_PCREL ? 96 : 3, 0);
            } else if (comp->tgt.isa == ISA_AARCH32 && r->text_patch_offset >= 4) {
                uint16_t hi_sec = text_idx; uint64_t hi_off = r->text_patch_offset - 4;
                resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, r->text_patch_offset - 4, &hi_sec, &hi_off);
                elf_writer_add_relocation(&elf_ctx, hi_sec, hi_off, symbol_idx,
                                          comp->tgt.is_thumb ? 47 : 43, 0);
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx,
                                          comp->tgt.is_thumb ? 48 : 44, 0);
            } else if (comp->tgt.isa == ISA_X86_64 && r->addr_mat_kind == ZC_ADDR_RIP_REL) {
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx, 2 /* R_X86_64_PC32 */, -4);
            } else if (comp->tgt.isa == ISA_X86_64 && r->addr_mat_kind == ZC_ADDR_GOT_PCREL) {
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx, 42 /* R_X86_64_REX_GOTPCRELX */, -4);
            } else {
                int reloc_type_abs64 = (comp->tgt.isa == ISA_X86_64) ? 1 /* R_X86_64_64 */ : reloc_type_rodata;
                elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, symbol_idx, reloc_type_abs64, 0);
            }
        }
    }

    /* Add relocation entries for string literals (.rodata references) */
    if (rodata_symbol_idx == 0) rodata_symbol_idx = 1;

    for (size_t i = 0; i < comp->out.str_reloc_count; i++) {
        ZeroCCStringReloc *sr = &comp->out.str_relocs[i];
        uint16_t cur_sec = text_idx;
        uint64_t cur_off = sr->text_patch_offset;
        resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, sr->text_patch_offset, &cur_sec, &cur_off);

        if ((comp->tgt.isa == ISA_RISCV64 || comp->tgt.isa == ISA_RISCV32) &&
            sr->text_patch_offset >= 4) {
            uint16_t hi_sec = text_idx; uint64_t hi_off = sr->text_patch_offset - 4;
            resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, sr->text_patch_offset - 4, &hi_sec, &hi_off);
            /* RISC-V psABI: The auipc instruction at (patch_offset - 4) gets
             * R_RISCV_PCREL_HI20 targeting .rodata section symbol with rodata_offset.
             * The following instruction (addi/fld) at patch_offset gets
             * R_RISCV_PCREL_LO12_I targeting a local label at the auipc with addend 0. */
            char lbl[64];
            snprintf(lbl, sizeof(lbl), ".Lpcrel_str_%zu", i);
            elf_writer_add_symbol(&elf_ctx, lbl,
                                  ELF_STB_LOCAL, ELF_STT_NOTYPE,
                                  hi_sec,
                                  hi_off,
                                  0);
            int label_sym_idx = elf_ctx.symbol_count;

            elf_writer_add_relocation(&elf_ctx, hi_sec,
                                      hi_off,
                                      rodata_symbol_idx,
                                      reloc_type_hi20,
                                      (int64_t)sr->rodata_offset + addend_rodata);
            elf_writer_add_relocation(&elf_ctx, cur_sec,
                                      cur_off,
                                      label_sym_idx,
                                      reloc_type_rodata, /* R_RISCV_PCREL_LO12_I (24) */
                                      0);
        } else if (comp->tgt.isa == ISA_AARCH64 && sr->text_patch_offset >= 4) {
            uint16_t hi_sec = text_idx; uint64_t hi_off = sr->text_patch_offset - 4;
            resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, sr->text_patch_offset - 4, &hi_sec, &hi_off);
            /* AArch64: adrp at (patch_offset - 4) gets R_AARCH64_ADR_PREL_PG_HI21 (275),
             * add at patch_offset gets R_AARCH64_ADD_ABS_LO12_NC (277). */
            elf_writer_add_relocation(&elf_ctx, hi_sec,
                                      hi_off,
                                      rodata_symbol_idx,
                                      275 /* R_AARCH64_ADR_PREL_PG_HI21 */,
                                      (int64_t)sr->rodata_offset);
            elf_writer_add_relocation(&elf_ctx, cur_sec,
                                      cur_off,
                                      rodata_symbol_idx,
                                      277 /* R_AARCH64_ADD_ABS_LO12_NC */,
                                      (int64_t)sr->rodata_offset);
        } else if (comp->tgt.isa == ISA_AARCH32 && (comp->tgt.is_v6m || sr->addr_mat_kind == ZC_ADDR_RIP_REL)) {
            elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, rodata_symbol_idx, comp->tgt.is_v6m ? 2 : 3, comp->tgt.is_v6m ? (int64_t)sr->rodata_offset : 0);
        } else if (comp->tgt.isa == ISA_AARCH32 && sr->text_patch_offset >= 4) {
            uint16_t hi_sec = text_idx; uint64_t hi_off = sr->text_patch_offset - 4;
            resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, sr->text_patch_offset - 4, &hi_sec, &hi_off);
            int literal_sym_idx = rodata_symbol_idx;
            int64_t addend = (int64_t)sr->rodata_offset;
            if (!comp->tgt.is_thumb && addend != 0) {
                /* Give both halves the exact address, rather than relying
                 * on the linker to carry a section addend into MOVT. */
                char lbl[64];
                snprintf(lbl, sizeof(lbl), ".Larm_rodata_%zu", i);
                elf_writer_add_symbol(&elf_ctx, lbl, ELF_STB_LOCAL, ELF_STT_NOTYPE,
                                      rodata_idx, sr->rodata_offset, 0);
                literal_sym_idx = elf_ctx.symbol_count;
                addend = 0;
                clear_arm_mov_imm16(&elf_ctx, hi_sec, hi_off);
                clear_arm_mov_imm16(&elf_ctx, cur_sec, cur_off);
            }
            elf_writer_add_relocation(&elf_ctx, hi_sec, hi_off, literal_sym_idx,
                                      comp->tgt.is_thumb ? 47 : 43, addend);
            elf_writer_add_relocation(&elf_ctx, cur_sec, cur_off, literal_sym_idx,
                                      comp->tgt.is_thumb ? 48 : 44, addend);
        } else {
            elf_writer_add_relocation(&elf_ctx, cur_sec,
                                      cur_off,
                                      rodata_symbol_idx,
                                      reloc_type_rodata,
                                      (int64_t)sr->rodata_offset + addend_rodata);
        }
    }

    /* Sprint 99: nonlocal goto absolute jumps (adrp/auipc + add/jalr pairs
     * targeting an ancestor function's label). Each jump gets a local
     * label symbol at the target offset in .text; the ISA pair relocations
     * carry addend 0 (the label symbol IS the exact target). */
    for (size_t i = 0; i < comp->nl_goto_reloc_count; i++) {
        uint16_t tgt_sec = text_idx; uint64_t tgt_off = comp->nl_goto_relocs[i].text_target_offset;
        resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, comp->nl_goto_relocs[i].text_target_offset, &tgt_sec, &tgt_off);

        char lbl[64];
        snprintf(lbl, sizeof(lbl), ".Lnl_goto_%zu", i);
        elf_writer_add_symbol(&elf_ctx, lbl,
                              ELF_STB_LOCAL, ELF_STT_NOTYPE,
                              tgt_sec,
                              tgt_off,
                              0);
        int label_sym_idx = elf_ctx.symbol_count;

        uint16_t cur_sec = text_idx; uint64_t cur_off = comp->nl_goto_relocs[i].text_patch_offset;
        resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, comp->nl_goto_relocs[i].text_patch_offset, &cur_sec, &cur_off);

        if (comp->tgt.isa == ISA_RISCV64 || comp->tgt.isa == ISA_RISCV32) {
            uint16_t hi_sec = text_idx; uint64_t hi_off = comp->nl_goto_relocs[i].text_patch_offset - 4;
            resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, comp->nl_goto_relocs[i].text_patch_offset - 4, &hi_sec, &hi_off);

            char auipc_lbl[64];
            snprintf(auipc_lbl, sizeof(auipc_lbl), ".Lnl_goto_auipc_%zu", i);
            elf_writer_add_symbol(&elf_ctx, auipc_lbl,
                                  ELF_STB_LOCAL, ELF_STT_NOTYPE,
                                  hi_sec,
                                  hi_off,
                                  0);
            int auipc_sym_idx = elf_ctx.symbol_count;
            elf_writer_add_relocation(&elf_ctx, hi_sec,
                                      hi_off,
                                      label_sym_idx,
                                      reloc_type_hi20, /* R_RISCV_PCREL_HI20 (23) */
                                      0);
            elf_writer_add_relocation(&elf_ctx, cur_sec,
                                      cur_off,
                                      auipc_sym_idx,
                                      reloc_type_rodata, /* R_RISCV_PCREL_LO12_I (24) */
                                      0);
        } else if (comp->tgt.isa == ISA_AARCH64) {
            uint16_t hi_sec = text_idx; uint64_t hi_off = comp->nl_goto_relocs[i].text_patch_offset - 4;
            resolve_text_reloc_loc(comp, &elf_ctx, order, extent_end, nreal, text_idx, comp->nl_goto_relocs[i].text_patch_offset - 4, &hi_sec, &hi_off);
            elf_writer_add_relocation(&elf_ctx, hi_sec,
                                      hi_off,
                                      label_sym_idx,
                                      275 /* R_AARCH64_ADR_PREL_PG_HI21 */,
                                      0);
            elf_writer_add_relocation(&elf_ctx, cur_sec,
                                      cur_off,
                                      label_sym_idx,
                                      277 /* R_AARCH64_ADD_ABS_LO12_NC */,
                                      0);
        }
    }

    /* Relocations for .data pointer initializers (string literals -> .rodata,
     * &global -> another global's address). */
    int reloc_type_data_abs = 1; /* R_X86_64_64 */
    switch (comp->tgt.isa) {
        case ISA_X86_64:  reloc_type_data_abs = 1;   /* R_X86_64_64 */ break;
        case ISA_AARCH64: reloc_type_data_abs = 257; /* R_AARCH64_ABS64 */ break;
        case ISA_AARCH32: reloc_type_data_abs = 2;   /* R_ARM_ABS32 */ break;
        case ISA_RISCV64: reloc_type_data_abs = 2;   /* R_RISCV_64 */ break;
        case ISA_RISCV32: reloc_type_data_abs = 1;   /* R_RISCV_32 */ break;
        default: break;
    } elf_ctx.soft_float = comp->out.soft_fp_used || zc_rv32_softfp(comp) || zc_a32_softfp(comp);
    if (!opts->emit_asm && !zc_elf_add_constructors(comp, &elf_ctx, reloc_type_data_abs)) {
        fprintf(stderr, "zerocc: error writing ELF startup array\n");
        elf_writer_cleanup(&elf_ctx);
        free(extent_end);
        free(order);
        return 1;
    }
    if (comp->out.data_section.length > 0) {
        for (size_t i = 0; i < comp->out.data_reloc_count; i++) {
            ZeroCCDataReloc *dr = &comp->out.data_relocs[i];
            bool in_elim_gv = false;
            for (size_t gi = 0; gi < comp->syms.global_var_count; gi++) {
                const ZeroCCGlobalVar *egv = &comp->syms.global_vars[gi];
                if (!egv->lto_eliminated || egv->is_bss || egv->is_tls || egv->alias_target[0]) continue;
                size_t esz = egv->size ? egv->size : egv->type.size;
                if (dr->data_patch_offset >= egv->data_offset &&
                    dr->data_patch_offset < egv->data_offset + esz) {
                    in_elim_gv = true;
                    break;
                }
            }
            if (in_elim_gv) continue;

            uint16_t d_sec = data_section_idx;
            uint64_t d_off = dr->data_patch_offset;
            resolve_data_reloc_loc(comp, &elf_ctx, data_section_idx, dr->data_patch_offset, &d_sec, &d_off);

            if (dr->target_kind == 0) {
                /* .rodata + rodata_offset + target_data_offset: target the .rodata section symbol (idx 1) */
                if (comp->out.rodata_section.length > 0) {
                    elf_writer_add_relocation(&elf_ctx, d_sec, d_off,
                                              rodata_symbol_idx, reloc_type_data_abs,
                                              (int64_t)dr->rodata_offset + (int64_t)dr->target_data_offset);
                }
            } else if (dr->target_kind == 1 && dr->target_global_idx >= 0 &&
                       dr->target_global_idx < (int)comp->syms.global_var_count) {
                /* &global: target the global variable's own symbol (value = data_offset).
                 * target_data_offset may carry a member/element extra offset
                 * (`&((arr + N)->member)`) - emitted as the reloc addend. */
                const char *tname = comp->syms.global_vars[dr->target_global_idx].name;
                int sym_idx = 0;
                for (int j = 0; j < elf_ctx.symbol_count; j++) {
                    if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset, tname) == 0) { sym_idx = j + 1; break; }
                }
                if (sym_idx > 0) {
                    int64_t extra = (dr->target_data_offset == (size_t)-1) ? 0 :
                                    (int64_t)dr->target_data_offset -
                                    (int64_t)comp->syms.global_vars[dr->target_global_idx].data_offset;
                    elf_writer_add_relocation(&elf_ctx, d_sec, d_off,
                                              sym_idx, reloc_type_data_abs, extra);
                }
            } else if (dr->target_kind == 2 && dr->target_extern_name[0]) {
                /* &extern-global (defined in another TU): target the UND symbol
                 * by name. A definition visible in this object (e.g. a forward
                 * reference) is preferred; otherwise register the UND. */
                int sym_idx = 0;
                for (int j = 0; j < elf_ctx.symbol_count; j++) {
                    if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset,
                               dr->target_extern_name) == 0) { sym_idx = j + 1; break; }
                }
                if (sym_idx == 0) {
                    elf_writer_add_symbol(&elf_ctx, dr->target_extern_name,
                                          ELF_STB_GLOBAL, ELF_STT_NOTYPE,
                                          SHN_UNDEF, 0, 0);
                    sym_idx = elf_ctx.symbol_count;
                }
                elf_writer_add_relocation(&elf_ctx, d_sec, d_off,
                                          sym_idx, reloc_type_data_abs, (int64_t)dr->target_data_offset);
            } else if (dr->target_kind == 3 && dr->target_extern_name[0]) {
                /* Function pointer initializer: reloc against the function
                 * symbol (defined in this TU or UND). */
                int sym_idx = 0;
                for (int j = 0; j < elf_ctx.symbol_count; j++) {
                    if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset,
                               dr->target_extern_name) == 0) { sym_idx = j + 1; break; }
                }
                if (sym_idx == 0) {
                    elf_writer_add_symbol(&elf_ctx, dr->target_extern_name,
                                          ELF_STB_GLOBAL, ELF_STT_NOTYPE,
                                          SHN_UNDEF, 0, 0);
                    sym_idx = elf_ctx.symbol_count;
                }
                elf_writer_add_relocation(&elf_ctx, d_sec, d_off,
                                          sym_idx, reloc_type_data_abs, (int64_t)dr->target_data_offset);
            } else if (dr->target_kind == 4) {
                /* Absolute .data offset: address of an in-TU static local.
                 * Reloc against the .data section symbol (added above, before
                 * global symbols, for correct sh_info). */
                int dsym = 0;
                for (int j = 0; j < elf_ctx.symbol_count; j++) {
                    if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset, ".data") == 0) { dsym = j + 1; break; }
                }
                if (dsym == 0) {
                    elf_writer_add_symbol(&elf_ctx, ".data",
                                          ELF_STB_LOCAL, ELF_STT_SECTION,
                                          data_section_idx, 0, 0);
                    dsym = elf_ctx.symbol_count;
                }
                elf_writer_add_relocation(&elf_ctx, d_sec, d_off,
                                          dsym, reloc_type_data_abs,
                                          (int64_t)dr->target_data_offset);
            } else if (dr->target_kind == 5) {
                /* Code label target: address in .text section */
                int tsym = 0;
                for (int j = 0; j < elf_ctx.symbol_count; j++) {
                    if (strcmp(elf_ctx.strtab + elf_ctx.symbols[j].name_offset, ".text") == 0) { tsym = j + 1; break; }
                }
                if (tsym == 0) {
                    elf_writer_add_symbol(&elf_ctx, ".text",
                                          ELF_STB_LOCAL, ELF_STT_SECTION,
                                          text_idx, 0, 0);
                    tsym = elf_ctx.symbol_count;
                }
                elf_writer_add_relocation(&elf_ctx, d_sec, d_off,
                                          tsym, reloc_type_data_abs,
                                          (int64_t)dr->target_data_offset);
            }
        }
    }

    free(extent_end);
    free(order);

    /* Fat-LTO payload (.zc.lto, non-allocatable preprocessed C source) */
    if (lto_prep_source && lto_prep_source[0] && !opts->emit_asm) {
        elf_writer_add_section(&elf_ctx, ".zc.lto",
                               (const uint8_t *)lto_prep_source,
                               strlen(lto_prep_source) + 1,
                               ELF_SHT_PROGBITS, 0, 1);
    }

    /* Emit DWARF debug info (.debug_line, .debug_info, .debug_abbrev, .debug_str) */
    if (comp->dwarf.enabled && !opts->emit_asm) {
        zero_cc_dwarf_emit(comp, &elf_ctx);
    }

    /* Write ELF file or emit assembly */
    if (opts->emit_asm) {
        /* Assembly emission is handled in lowering/core.c; emit .rodata and .data */
        emit_asm_data_sections(comp);
        if (opts->verbose) {
            printf("Assembly emission complete\n");
        }
    } else if (!elf_writer_write(&elf_ctx, output_path)) {
        fprintf(stderr, "ELF writer error: %s\n", elf_writer_get_error(&elf_ctx));
        elf_writer_cleanup(&elf_ctx);
        return 1;
    } else if (opts->verbose) {
        printf("Object file written successfully\n");
    }

    /* Cleanup */
    elf_writer_cleanup(&elf_ctx);

    return 0;
}

/* Text AOT escape hatch for -c (relocatable object): when ZC_TEXT_AOT=1 is set,
 * emit TEXT assembly and let the system cross-assembler produce the .o. */
static int compile_object_cross(CompileOptions *opts) {
    char tmp_s[512];
    snprintf(tmp_s, sizeof(tmp_s), "/tmp/zerocc_%d.s", getpid());

    CompileOptions s_opts = *opts;
    s_opts.emit_asm = 1;
    s_opts.emit_object = 0;
    s_opts.output_file = tmp_s;
    s_opts.verbose = 0;

    int ret = compile_object(&s_opts);
    if (ret != 0) {
        unlink(tmp_s);
        return ret;
    }

    ZeroCCISA tisa = parse_target_arch(opts->target_arch);
    const char *as = (tisa == ISA_AARCH64) ? "aarch64-linux-gnu-as" :
                     (tisa == ISA_AARCH32) ? "arm-linux-gnueabihf-as" :
                                             "riscv64-linux-gnu-as";
    const char *output = opts->output_file ? opts->output_file : "a.out";
    char cmd[2048];
    snprintf(cmd, sizeof(cmd), "%s %s%s -o %s 2>&1", as, (opts->is_thumb ? "-mthumb " : ""), tmp_s, output);

    ret = system(cmd);
    unlink(tmp_s);
    if (ret != 0) {
        fprintf(stderr, "Error: cross-target object assembly failed\n");
        return 1;
    }
    if (opts->verbose) {
        printf("Object file written: %s\n", output);
    }
    return 0;
}

#include "zero_cc/driver/rv32_prefix.h"

int main(int argc, char **argv) {
    /* Check for `zerocc --ar` or `zerocc -ar` or `zerocc-ar` tool invocation */
    if (argc >= 2 && (strcmp(argv[1], "--ar") == 0 || strcmp(argv[1], "-ar") == 0)) {
        return zc_ar_main(argc - 1, argv + 1);
    }
    if (strstr(argv[0], "zerocc-ar") != NULL) {
        return zc_ar_main(argc, argv);
    }

    /* Stale-build guard: catch object files compiled against an older
     * ZeroCCASTNode layout before they corrupt the AST at runtime. */
    if (zero_cc_ast_node_size() != sizeof(ZeroCCASTNode)) {
        fprintf(stderr,
                "zerocc: AST node layout mismatch (stale build objects).\n"
                "Run: make clean && make build/bin/zerocc\n");
        return 1;
    }
#if defined(__unix__) || defined(__linux__) || defined(__APPLE__)
    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK, &rl) == 0) {
        rlim_t target = 64 * 1024 * 1024;
        if (rl.rlim_cur < target) {
            rl.rlim_cur = (rl.rlim_max != RLIM_INFINITY && target > rl.rlim_max) ? rl.rlim_max : target;
            setrlimit(RLIMIT_STACK, &rl);
        }
    }
#endif
    CompileOptions opts;

    ZcResponseArgs response = {0};
    if (!zc_response_args_expand(&response, argc, argv)) {
        zc_response_args_free(&response);
        fprintf(stderr, "zerocc: out of memory expanding arguments\n");
        return 1;
    }
    int ret = parse_args(response.argc, response.argv, &opts);
    int rc = ret == 0 ? 0 : 1;
    if (ret <= 0) goto cleanup;
    if (ret == ZC_ARGS_PARTIAL_LINK) {
        rc = zc_partial_link_main(response.argc, response.argv);
        goto cleanup;
    }
    if (zc_resolve_float_request(&opts, parse_target_arch(opts.target_arch)) != 0) { rc = 1; goto cleanup; }
    zc_setup_rv32_soft_link(&opts, parse_target_arch(opts.target_arch));

    /* Task 7.4: toolchain probing & default selection.
     * - `-static` / `--static` forces the own linker (+ bundled sysroot if available).
     * - When linking an ELF executable with no system linker on PATH, automatically
     *   fall back to the own linker + bundled sysroot (or error clearly for -shared). */
    if (!opts.use_sysroot && !opts.baremetal && !opts.is_pe && !opts.is_macho &&
        !opts.emit_object && !opts.emit_asm && !opts.emit_preproc && !opts.run_mode &&
        opts.output_file) {
        ZeroCCISA probe_isa = parse_target_arch(opts.target_arch);
        const char *sys_ld = (probe_isa == ISA_RISCV32 && opts.is_shared) ? "riscv64-linux-gnu-gcc" : zc_sys_linker_name(probe_isa);
        char probed_sr[1024];
        if (opts.force_static) {
            opts.zerocc_link = 1;
            if (zc_sysroot_resolve(probe_isa, opts.sysroot_dir, false,
                                   probed_sr, sizeof probed_sr)) {
                opts.use_sysroot = 1;
                if (opts.verbose)
                    fprintf(stderr, "zerocc: -static: using built-in linker + bundled sysroot (%s)\n", probed_sr);
            } else if (use_rv32_musl_prefix(&opts, probe_isa)) {
            } else if (opts.verbose) {
                fprintf(stderr, "zerocc: -static: using built-in linker (no bundled sysroot)\n");
            }
        } else if (!opts.zerocc_link && !zc_find_in_path(sys_ld)) {
            if (opts.is_shared && probe_isa != ISA_X86_64 && probe_isa != ISA_AARCH64 && probe_isa != ISA_RISCV64) {
                fprintf(stderr, "zerocc: error: -shared requires a system linker (%s not found on PATH); install gcc/binutils or link statically\n", sys_ld);
                goto cleanup;
            }
            if (zc_sysroot_resolve(probe_isa, opts.sysroot_dir, false,
                                   probed_sr, sizeof probed_sr)) {
                opts.use_sysroot = 1;
                opts.zerocc_link = 1;
                if (opts.verbose)
                    fprintf(stderr, "zerocc: %s not found on PATH; using built-in linker + bundled sysroot (%s)\n", sys_ld, probed_sr);
            } else if (use_rv32_musl_prefix(&opts, probe_isa)) {
                opts.zerocc_link = 1;
            } else {
                opts.zerocc_link = 1;
                if (opts.verbose)
                    fprintf(stderr, "zerocc: %s not found on PATH and no bundled sysroot; using built-in linker\n", sys_ld);
            }
        } else if (opts.verbose && !opts.zerocc_link) {
            fprintf(stderr, "zerocc: using system linker (%s)\n", sys_ld);
        }
    }

    /* Task 7.3: bundled sysroot.  Resolve it for the target ISA, take headers
     * from <sysroot>/include only (no host /usr/include), and link through
     * the own linker with the sysroot's crt/libc/libm. */
    if (opts.use_sysroot) {
        const char *non_linux = zc_non_linux_target_name(&opts);
        if (opts.bundled_sysroot && zc_reject_linux_sysroot(non_linux)) goto cleanup;
        ZeroCCISA sr_isa = parse_target_arch(opts.target_arch);
        if (!zc_sysroot_resolve(sr_isa, opts.sysroot_dir, false,
                                opts.sysroot_path, sizeof opts.sysroot_path)) {
            char root[PATH_MAX + 16];
            fprintf(stderr,
                    "zerocc: error: no usable sysroot for %s (looked in %s, "
                    "$ZC_SYSROOT and %s).  Build one with `make sysroot` or pass "
                    "--sysroot=<dir> (needs include/stdio.h and lib/libc.a).\n",
                    zc_sysroot_arch_name(sr_isa),
                    opts.sysroot_dir ? opts.sysroot_dir : "(no --sysroot)",
                    zc_bundled_sysroot_root(root, sizeof root) ? root : "<exe>/../sysroot");
            goto cleanup;
        }
        if (non_linux && zc_sysroot_is_linux_musl(opts.sysroot_path) &&
            zc_reject_linux_sysroot(non_linux)) goto cleanup;
        char inc[1100];
        snprintf(inc, sizeof inc, "%s/include", opts.sysroot_path);
        add_include_dir_opt(&opts, inc, true);
        zero_cc_cpp_set_no_host_includes(1);
        if (!opts.emit_object && !opts.emit_asm && !opts.emit_preproc && !opts.run_mode)
            opts.zerocc_link = 1;
        if (opts.verbose)
            fprintf(stderr, "zerocc: using sysroot %s\n", opts.sysroot_path);
    }

    /* gcc parity (Sprint 712): a link with no -o defaults to a.out, so
     * autotools-style configure probes produce an executable instead of
     * entering JIT mode.  Link mode only: -c/-S derive one output name per
     * input, -E/--emit-zir write to stdout, and --run/--run-pe/--run-macho
     * execute in-process; giving those modes a synthetic -o broke the
     * driver c-multi/s-multi/dep-mmd-default cases (Sprint 762). */
    if (!opts.output_file && !opts.run_mode && !opts.emit_object &&
        !opts.emit_asm && !opts.emit_preproc && !opts.emit_zir &&
        !opts.run_pe && !opts.run_macho)
        opts.output_file = "a.out";

    if (!zc_driver_mode_validate(&opts)) { rc = 1; goto cleanup; }

    /* Joint 5 slice 2 (Sprint 1475): mode selection is the declarative
     * table in driver/driver_mode_table.h, read here for dispatch and
     * in link_pipeline.c for runtime/diagnostic decisions. */
    const ZcDriverModeRow *mode_row = zc_driver_mode_select(&opts);
    if (opts.verbose)
        fprintf(stderr, "zerocc: driver mode %s (%s)\n",
                mode_row->name, mode_row->spelling);
    if (opts.sanitize_leak && mode_row->runtime != ZC_RUNTIME_OWN_LINK &&
        mode_row->mode != ZC_MODE_OBJECT && mode_row->mode != ZC_MODE_TEXT &&
        mode_row->mode != ZC_MODE_PREPROC) {
        fprintf(stderr,
                "zerocc: note: -fsanitize=leak is freestanding-only "
                "(--zerocc-link): the host allocator cannot be inspected, "
                "so the atexit leak report is disabled for this build\n");
    }
    if (mode_row->mode == ZC_MODE_ZIR) rc = zc_zir_emit_canonical(&opts);
    else if (mode_row->mode == ZC_MODE_PREPROC) {
        rc = compile_preprocess(&opts);
    } else if (mode_row->mode == ZC_MODE_OBJECT || mode_row->mode == ZC_MODE_TEXT) {
        /* When ZC_TEXT_AOT=1 is set for cross targets, route -c through the text
         * assembler escape hatch. Default is direct raw binary object generation. */
        if (opts.emit_object && getenv("ZC_TEXT_AOT") && parse_target_arch(opts.target_arch) != ISA_X86_64) {
            rc = compile_object_cross(&opts);
        } else {
            rc = compile_object(&opts);
        }
    } else if (opts.run_pe || opts.run_macho) {
        if (opts.input_count == 0) {
            fprintf(stderr, "zerocc: error: no input file specified\n");
            rc = 1;
        } else if (opts.run_pe) {
            rc = zero_cc_run_pe_file(opts.input_files[0], opts.jit_argc, opts.jit_argv);
        } else {
            rc = zero_cc_run_macho_file(opts.input_files[0], opts.jit_argc, opts.jit_argv);
        }
    } else if (opts.run_mode && (opts.is_pe || opts.is_macho)) {
        char tmp_exe[512];
        const char *target_exe = opts.output_file;
        bool is_temp = false;
        if (!target_exe) {
            snprintf(tmp_exe, sizeof(tmp_exe), "/tmp/zerocc_run_%d_%s",
                     getpid(), opts.is_pe ? "bin.exe" : "bin.macho");
            target_exe = tmp_exe;
            opts.output_file = target_exe;
            is_temp = true;
        }
        rc = compile_and_link(&opts);
        if (rc == 0) {
            if (opts.is_pe) {
                rc = zero_cc_run_pe_file(target_exe, opts.jit_argc, opts.jit_argv);
            } else {
                rc = zero_cc_run_macho_file(target_exe, opts.jit_argc, opts.jit_argv);
            }
        }
        if (is_temp) {
            unlink(tmp_exe);
        }
    } else if (opts.run_mode && opts.input_count == 1 &&
               zero_cc_is_foreign_binary(opts.input_files[0])) {
        rc = zero_cc_run_foreign_file(opts.input_files[0], opts.jit_argc, opts.jit_argv);
    } else if (mode_row->links_executable || opts.output_file) {
        /* Generate executable via system linker or PE/Mach-O writer */
        rc = compile_and_link(&opts);
    } else {
        rc = compile_jit(&opts);
    }
cleanup:
    /* strdup'd -I directories (driver_opts.h) */
    for (int d = 0; d < opts.include_count; d++) free(opts.include_dirs[d]);
    zc_response_args_free(&response);
    return rc;
}
