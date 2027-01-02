#ifndef ZERO_CC_DRIVER_DRIVER_OPTS_H
#define ZERO_CC_DRIVER_DRIVER_OPTS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "zero_cc/types/types.h"
#include "zero_cc/core/compiler_state.h"
#include "zero_cc/core/preprocessor.h"

#define VERSION "0.1.0-dev"
#define ZERO_CC_MAX_INPUTS 512
#define ZC_ARGS_PARTIAL_LINK 2

typedef struct {
    const char *input_files[ZERO_CC_MAX_INPUTS];  /* T1: multiple inputs */
    int input_count;
    const char *output_file;
    int emit_object;      /* -c */
    int emit_asm;         /* -S */
    int emit_preproc;     /* -E */
    bool dump_macros;    /* -E -dM: final macro definitions, not C text */
    int emit_zir;         /* --emit-zir: canonicalize .zir input */
    int run_mode;         /* --run */
    int verbose;          /* -v */
    int debug_info;       /* -g */
    int dwarf_version;    /* 4 (default) or 5 (-gdwarf-5) */
    int opt_level;        /* 0-3 for -O0 to -O3 */
    int omit_frame_pointer; /* -1 = default (omit at -O1+), 0 = keep, 1 = omit */
    char *include_dirs[32]; /* -I/-isystem and sysroot search paths */
    bool include_is_system[32];
    int include_count;
    char *macro_opts[128];   /* -D/-U macro arguments, in command-line order */
    char macro_opt_kind[128];/* 'D' or 'U' per macro_opts entry */
    int macro_opt_count;
    char *force_includes[8]; /* -include <file> */
    int force_include_count;
    int dump_ir;          /* -dump-ir */
    int dump_cfg;         /* -dump-cfg */
    char *no_builtin[16]; /* -fno-builtin-<name> function names */
    int no_builtin_count;
    int no_builtin_all;   /* -fno-builtin (all) */
    int profile_opts;     /* --profile-opts */
    int sanitize_overflow; /* -fsanitize=undefined */
    int sanitize_report;   /* -fsanitize-trap: print a UBSan-style message before each trap */
    int sanitize_leak;     /* -fsanitize=leak: freestanding atexit leak report (--zerocc-link) */
    int sanitize_address;  /* -fsanitize=address: target AddressSanitizer (shadow memory & redzones) */
    int sanitize_null;     /* -fsanitize=null */
    int sanitize_vla_bound; /* -fsanitize=vla-bound */
    int sanitize_ptr_overflow; /* -fsanitize=pointer-overflow */
    int sanitize_bool;     /* -fsanitize=bool */
    ZeroCCStdDialect std_dialect;   /* -std= dialect (default ZC_STD_GNU11) */
    int link_mode;        /* Link with system linker (default when -o specified) */
    int zerocc_link;      /* --zerocc-link: link with ZeroCC's own linker (T2) */
    int zerocc_link_pie;  /* --zerocc-link-pie: static-PIE variant (x86-64) */
    int no_zerocc_rt;     /* --no-zerocc-rt: don't auto-link zero_rt.a */
    int use_sysroot;      /* --sysroot[=dir] / --bundled-sysroot (task 7.3) */
    bool bundled_sysroot; /* Explicit --bundled-sysroot request */
    int force_static;     /* -static / --static: force own linker + bundled sysroot (task 7.4) */
    const char *sysroot_dir; /* explicit --sysroot=<dir> (NULL: bundled/$ZC_SYSROOT) */
    bool rv32_musl_prefix; /* the RV32 musl prefix stands in for a sysroot */
    char sysroot_path[1024]; /* Internal: resolved per-ISA sysroot ('' = inactive) */
    int zerocc_rt_linked; /* Internal: compiling TU for a link that includes zero_rt */
    const char *libs[32]; /* -l<lib> */
    int lib_count;
    const char *lib_paths[32]; /* -L<dir> */
    int lib_path_count;
    const char *target_arch; /* --target */
    ZCDependencyMode gen_deps; /* -MD or -MMD dependency file */
    bool dep_source_target; /* -Wp,-MD without a driver dependency mode: source basename */
    int emit_phony;         /* -MP: emit phony targets for each dependency */
    const char *dep_file;   /* -MF: dependency output file */
    const char *dep_target; /* -MT: target name in dependency file */
    int stack_protector;    /* -fstack-protector[-all|-strong]: 0=off, 1=basic, 2=all, 3=strong */
    int baremetal;          /* Existing freestanding codegen and runtime flags */
    bool board_target;      /* Explicit board target, not -ffreestanding alone */
    int semihosting;        /* --semihosting */
    const char *linker_script; /* -T <file> */
    int gc_sections;        /* --gc-sections / -Wl,--gc-sections */
    int gc_sections_explicit; /* --gc-sections or --no-gc-sections explicitly passed */
    int print_gc_sections;  /* --print-gc-sections / -Wl,--print-gc-sections */
    int function_sections;  /* -ffunction-sections */
    int data_sections;      /* -fdata-sections */
    const char *entry_symbol; /* -e <sym> / --entry <sym> */
    const char *undefined_syms[32]; /* -u <sym> / --undefined <sym> */
    int undefined_sym_count;
    int lto;                /* -flto: whole-program link-time optimization */
    int profile_generate;   /* -fprofile-generate[=path] */
    const char *profile_generate_path;
    int profile_use;        /* -fprofile-use[=path] */
    const char *profile_use_path;
    int has_avx;            /* -mavx: enable 256-bit AVX vectors */
    int has_aes;            /* -maes: define __AES__ (Sprint 1591) */
    int has_pclmul;         /* -mpclmul: define __PCLMUL__ (Sprint 1591) */
    int has_avx2;           /* -mavx2: enable AVX2 instructions */
    int has_avx512f;        /* -mavx512f: enable 512-bit AVX-512 foundation */
    int has_avx512bw;       /* -mavx512bw: enable AVX-512 byte and word instructions */
    int has_avx512dq;       /* -mavx512dq: enable AVX-512 doubleword and quadword instructions */
    int avx512_ext;         /* bitmask of ZC_AVX512_EXT_* (-mavx512vnni, -mavx512vpopcntdq, ...) */
    int has_sve;            /* -msve: enable ARM Scalable Vector Extension */
    int has_sve2;           /* -msve2: enable ARM SVE2 */
    int no_sve_fallback_warn; /* -Wno-sve-fallback: silence the fixed-width SVE fallback warning */
    int has_rvv;            /* -mrvv: enable RISC-V Vector Extension (RVV 1.0) */
    int has_zvfhmin;        /* -mzvfhmin: Zvfhmin FP widen/narrow converts (Sprint 693; alone = fixed-width, with -mrvv = scalable) */
    int is_pe;              /* --pe / -mpe / Windows PE32+ output */
    int is_macho;           /* --macho / -mmacho / macOS Mach-O 64-bit output */
    int is_fat;             /* --fat / --macho-fat / --universal: package Mach-O slices into universal binary (Sprint 270) */
    int macos_version_min;  /* -mmacosx-version-min=X.Y[.Z], Availability encoding (13.0 -> 130000); 0 = unset */
    int is_shared;          /* -shared: emit dynamic library (.so / .dll / .dylib) */
    const char *soname;     /* -Wl,-soname,<name> (Joint 10.4c) */
    int link_pie;           /* -pie: link position-independent executable */
    int tls_model;          /* -ftls-model=: 0=auto, 1=local-exec, 2=initial-exec */
    int default_visibility; /* -fvisibility=: ZcSymVisibility (0=default..3=internal) */
    int semantic_interposition; /* 0=default (off/PIC-lite), 1=-fsemantic-interposition, -1=-fno-... */
    bool disable_fib_loop;   /* -fPIC/-fPIE or -fno-optimize-sibling-calls */
    const char *pic_flag;    /* the last -fPIC/-fPIE spelling in effect */
    bool inhibit_warnings;   /* -w */
    int v6m;                /* ARMv6-M object output (zc_resolve_float_request) */
    int is_thumb;           /* -mthumb: generate ARM Thumb / Thumb-2 code (Sprint 275) */
    const char *march_arg, *mcpu_arg, *mabi_arg, *mfloat_arg, *mfpu_arg, *mode_arg; /* Joint 15 */
    const char *no_fpu;     /* the flag that asks for a target without an FPU, or NULL */
    int soft_float_ok;      /* asked for -c or -S: soft float may be expanded */
    int no_muldiv; /* RV32 without M */
    int is_windows_gui;     /* -mwindows: Windows GUI subsystem (subsystem = 2) */
    int is_win64_abi;       /* -mabi=ms / -mabi=win64: Microsoft x64 Calling Convention */
    int emit_seh;           /* -fseh / -funwind-tables / -fexceptions: Windows x64 SEH unwind tables (.pdata / .xdata) */
    int run_pe;             /* --run-pe: execute PE32+ in-process (Sprint 261) */
    int run_macho;          /* --run-macho: execute Mach-O 64-bit in-process (Sprint 261) */
    int jit_argc;           /* JIT main argc */
    char **jit_argv;        /* JIT main argv */
} CompileOptions;

/* Joint 10.5a: __pic__/__PIC__ (and __pie__/__PIE__) levels follow the
 * -f flag spelling: -fpic/-fpie = 1, -fPIC/-fPIE = 2. A bare -pie or
 * -shared link implies level 2 (gcc parity). Call before command-line
 * -D/-U so those still win. */
static inline void zc_add_pic_defines(const CompileOptions *opts,
                                      ZeroCCDefines *defines) {
    if (opts->is_pe || opts->is_macho ||
        (!opts->pic_flag && !opts->link_pie && !opts->is_shared)) return;
    int pic_level = 2;
    bool pie_macros = opts->link_pie || opts->is_shared;
    if (opts->pic_flag) {
        pic_level = (opts->pic_flag[2] == 'P') ? 2 : 1;
        pie_macros = opts->pic_flag[4] == 'e' || opts->pic_flag[4] == 'E';
    }
    const char *pic_names[4] = {"__pic__", "__PIC__", "__pie__", "__PIE__"};
    for (int k = 0; k < (pie_macros ? 4 : 2); k++) {
        defines->defs[defines->count].name = strdup(pic_names[k]);
        defines->defs[defines->count].value = strdup(pic_level == 2 ? "2" : "1");
        defines->undef[defines->count++] = 0;
    }
}

static inline bool zc_bundled_asan(const CompileOptions *opts, ZeroCCISA isa) {
    return opts->sanitize_address && isa == ISA_X86_64 && opts->sysroot_path[0] &&
           !opts->run_mode && !opts->baremetal && !opts->is_pe && !opts->is_macho &&
           !opts->is_shared && !opts->no_zerocc_rt;
}

/* -msve selects the fixed-width SVE fallback: zerocc does not emit scalable
 * predicate-register (P-register) code, so the result does not adapt to the
 * hardware vector length. Returns whether SVE is on; for AArch64 targets it
 * also says so once per process. -Wno-sve-fallback silences the warning. */
static inline int zc_sve_enabled(const CompileOptions *opts, int target_is_aarch64) {
    static int warned = 0;
    if (!opts->has_sve) return 0;
    if (!warned && target_is_aarch64 && !opts->no_sve_fallback_warn) {
        warned = 1;
        fprintf(stderr, "zerocc: warning: -msve uses a fixed-width fallback; no scalable "
                        "(P-register) SVE code is generated, so code does not adapt to the "
                        "hardware vector length [-Wsve-fallback, silence with -Wno-sve-fallback]\n");
    }
    return 1;
}

/* Optional AVX-512 extensions: -mavx512<name> enables F + AVX and defines __AVX512<NAME>__. */
typedef struct { const char *name; const char *macro; int bit; } ZcAvx512Ext;
static const ZcAvx512Ext zc_avx512_exts[] = {
    {"vnni", "__AVX512VNNI__", 1}, {"vpopcntdq", "__AVX512VPOPCNTDQ__", 2},
    {"vbmi", "__AVX512VBMI__", 4}, {"vbmi2", "__AVX512VBMI2__", 8},
    {"bf16", "__AVX512BF16__", 16}, {"fp16", "__AVX512FP16__", 32},
    {"ifma", "__AVX512IFMA__", 64},
};

static int zc_parse_avx512_ext_flag(const char *arg, CompileOptions *opts) {
    int neg = 0;
    if (strncmp(arg, "-mno-avx512", 11) == 0) { neg = 1; arg += 11; }
    else if (strncmp(arg, "-mavx512", 8) == 0) { arg += 8; }
    else return 0;
    for (size_t i = 0; i < sizeof(zc_avx512_exts) / sizeof(zc_avx512_exts[0]); i++) {
        if (strcmp(arg, zc_avx512_exts[i].name) != 0) continue;
        if (neg) { opts->avx512_ext &= ~zc_avx512_exts[i].bit; return 1; }
        opts->has_avx = 1; opts->has_avx2 = 1; opts->has_avx512f = 1;
        opts->avx512_ext |= zc_avx512_exts[i].bit;
        return 1;
    }
    return 0;
}

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s [options] <source.c> [more.c ...]\n", prog);
    fprintf(stderr, "\n");
    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -o <file>       Output file (executable or object with -c)\n");
    fprintf(stderr, "  -c              Compile to object file (.o) only\n");
    fprintf(stderr, "  -r              Partially link x86-64 ELF .o inputs with ZeroCC\n");
    fprintf(stderr, "  -S              Emit assembly\n");
    fprintf(stderr, "  -E              Preprocess only, to stdout (or -o file)\n");
    fprintf(stderr, "  -P              Suppress preprocessor line markers (the default)\n");
    fprintf(stderr, "  -dM             With -E, list final macro definitions\n");
    fprintf(stderr, "  -O0             No optimization\n");
    fprintf(stderr, "  -O1             Basic optimization (default)\n");
    fprintf(stderr, "  -O2             Standard optimization\n");
    fprintf(stderr, "  -O3             Aggressive optimization\n");
    fprintf(stderr, "  -O / -Os / -Oz / -Ofast  Aliases: 1 / 2 / 3 / 3\n");
    fprintf(stderr, "  -flto           Enable cross-TU link-time optimization (Fat-LTO in .o/.a)\n");
    fprintf(stderr, "  -fno-lto        Disable link-time optimization\n");
    fprintf(stderr, "  -fomit-frame-pointer    Omit frame pointers for fixed-frame functions (default at -O1+)\n");
    fprintf(stderr, "  -fno-omit-frame-pointer Keep frame pointers (%%rbp/x29/s0) in every non-leaf function\n");
    fprintf(stderr, "  -fstack-protector       Emit stack canaries for functions with >=8B arrays or VLAs\n");
    fprintf(stderr, "  -fstack-protector-all   Emit stack canaries for all functions\n");
    fprintf(stderr, "  -fstack-protector-strong Emit stack canaries for arrays, VLAs, or address-taken locals\n");
    fprintf(stderr, "  -fno-stack-protector    Disable stack canaries (default)\n");
    fprintf(stderr, "  -fsanitize=undefined    zero_san: trap on signed overflow, div/rem by zero, bad shift count\n");
    fprintf(stderr, "  -fsanitize-trap         zero_san: same checks + a UBSan-style message before the trap\n");
    fprintf(stderr, "  -fsanitize=leak         zero_san: freestanding atexit leak report (--zerocc-link only; exit 23 on leak)\n");
    fprintf(stderr, "  -fsanitize=address      zero_san: AddressSanitizer shadow memory & stack redzones\n");
    fprintf(stderr, "  -I<dir>         Add include directory\n");
    fprintf(stderr, "  -isystem <dir>  Add system include directory\n");
    fprintf(stderr, "  -D<macro>       Define macro\n");
    fprintf(stderr, "  -U<macro>       Undefine macro\n");
    fprintf(stderr, "  -include <file> Force-include a file before the main source\n");
    fprintf(stderr, "  -run, --run     Run in JIT mode (default)\n");
    fprintf(stderr, "  -dump-ir        Dump IR before optimization\n");
    fprintf(stderr, "  --emit-zir      Print canonical zir for a .zir input\n");
    fprintf(stderr, "  -v, --verbose   Verbose output\n");
    fprintf(stderr, "  --version       Print version\n");
    fprintf(stderr, "  -h, --help      Show this help\n");
    fprintf(stderr, "  --target <arch> Target architecture (x86-64, aarch64, aarch32, riscv64, riscv32)\n");
    fprintf(stderr, "  -mthumb         Generate ARM Thumb / Thumb-2 code (Sprint 275)\n");
    fprintf(stderr, "  -marm           Generate ARM 32-bit code (default for AArch32)\n");
    fprintf(stderr, "  --baremetal     Baremetal / embedded CPU target mode\n");
    fprintf(stderr, "  -ffreestanding  Freestanding execution environment (__STDC_HOSTED__=0)\n");
    fprintf(stderr, "  -T <file>       Use specified linker script for section layout and regions\n");
    fprintf(stderr, "  --zerocc-link  With -o: link with ZeroCC's own linker (T2; all 4 target ISAs)\n");
    fprintf(stderr, "  --bundled-sysroot  Use the sysroot next to the binary (../sysroot/<arch>): musl headers\n"
                    "                  only (no host /usr/include), own linker, no host toolchain\n");
    fprintf(stderr, "  --sysroot=<dir> Same with an explicit sysroot (<dir>/<arch> or <dir>); also $ZC_SYSROOT\n");
    fprintf(stderr, "  --ar [options]  Archive tool (create/update static archive, e.g. --ar rcs lib.a obj...)\n");
    fprintf(stderr, "  --zerocc-link-pie  Static-PIE (ET_DYN, self-relocating _start) variant of --zerocc-link (x86-64)\n");
    fprintf(stderr, "  -MD             Generate dependency file, including system headers\n");
    fprintf(stderr, "  -Wp,-MD,FILE    Send dependency output to FILE via the preprocessor\n");
    fprintf(stderr, "  -MMD            Generate dependency file, excluding system headers\n");
    fprintf(stderr, "  -MP             Emit phony targets for each dependency\n");
    fprintf(stderr, "  -MF <file>      Write dependency output to <file>\n");
    fprintf(stderr, "  -MT <target>    Set target name in dependency file\n");
    fprintf(stderr, "  (common gcc flags such as -g, -Wall, -fPIC, -pthread, -static,\n");
    fprintf(stderr, "   -std=... are accepted and ignored - see verbose notes)\n");
}

static void print_version(void) {
    printf("ZeroCC C Compiler version %s\n", VERSION);
    printf("Multi-ISA JIT compiler with optimization pipeline\n");
}

static void add_macro_opt(CompileOptions *opts, char kind, const char *name) {
    if (opts->macro_opt_count < 128) {
        opts->macro_opts[opts->macro_opt_count] = strdup(name);
        opts->macro_opt_kind[opts->macro_opt_count] = kind;
        opts->macro_opt_count++;
    } else {
        fprintf(stderr, "zerocc: warning: more than 128 -D/-U options; ignoring '-%c%s'\n",
                kind, name);
    }
}

static void add_include_dir_opt(CompileOptions *opts, const char *dir, bool system) {
    if (opts->include_count < 32) {
        opts->include_is_system[opts->include_count] = system;
        opts->include_dirs[opts->include_count++] = strdup(dir);
    } else {
        fprintf(stderr, "zerocc: warning: more than 32 -I options; ignoring '%s'\n", dir);
    }
}

#include "zero_cc/driver/float_request.h"

static int parse_args(int argc, char **argv, CompileOptions *opts) {
    memset(opts, 0, sizeof(*opts));
    opts->emit_seh = -1; /* resolved once the target and mode are known */
    opts->opt_level = 1; /* Default -O1 */
    opts->omit_frame_pointer = -1; /* Default: omit for fixed frames at -O1+ */
    opts->std_dialect = ZC_STD_GNU11; /* Default: gnu11 (C11 + GNU extensions) */
    const char *wp_dep_file = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        bool float_flag = zc_note_float_flag(opts, arg);

        if (strcmp(arg, "-o") == 0 && i + 1 < argc) {
            opts->output_file = argv[++i];
        }
        else if (strcmp(arg, "-c") == 0) {
            opts->emit_object = 1;
        }
        else if (strcmp(arg, "-r") == 0) {
            return ZC_ARGS_PARTIAL_LINK;
        }
        else if (strcmp(arg, "-S") == 0) {
            opts->emit_asm = 1;
        }
        else if (strcmp(arg, "-E") == 0) {
            opts->emit_preproc = 1;
        }
        else if (strcmp(arg, "-P") == 0) {
            /* GCC compatibility: the preprocessor emits no line markers. */
        }
        else if (strcmp(arg, "-dM") == 0) {
            opts->dump_macros = true;
        }
        else if (strcmp(arg, "-run") == 0 || strcmp(arg, "--run") == 0) {
            opts->run_mode = 1;
        }
        else if (strcmp(arg, "--run-pe") == 0) {
            opts->run_pe = 1;
            opts->run_mode = 1;
        }
        else if (strcmp(arg, "--run-macho") == 0) {
            opts->run_macho = 1;
            opts->run_mode = 1;
        }
        else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0) {
            opts->verbose = 1;
        }
        else if (strcmp(arg, "--version") == 0) {
            print_version();
            return 0;
        }
        else if (strcmp(arg, "--") == 0) {
            i++;
            int extra = argc - i;
            opts->jit_argc = 1 + extra;
            opts->jit_argv = (char **)malloc((opts->jit_argc + 1) * sizeof(char *));
            opts->jit_argv[0] = (opts->input_count > 0) ? (char *)opts->input_files[0] : (char *)argv[0];
            for (int k = 0; k < extra; k++) {
                opts->jit_argv[k + 1] = (char *)argv[i + k];
            }
            opts->jit_argv[opts->jit_argc] = NULL;
            break;
        }
        else if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        else if (strcmp(arg, "-O0") == 0) {
            opts->opt_level = 0;
        }
        else if (strcmp(arg, "-O1") == 0) {
            opts->opt_level = 1;
        }
        else if (strcmp(arg, "-O2") == 0) {
            opts->opt_level = 2;
        }
        else if (strcmp(arg, "-O3") == 0) {
            opts->opt_level = 3;
        }
        else if (strcmp(arg, "-O") == 0) {
            opts->opt_level = 1;
        }
        else if (strcmp(arg, "-Os") == 0) {
            opts->opt_level = 2;
        }
        else if (strcmp(arg, "-Oz") == 0) {
            opts->opt_level = 3;
        }
        else if (strcmp(arg, "-Ofast") == 0) {
            opts->opt_level = 3;
        }
        else if (strcmp(arg, "-fomit-frame-pointer") == 0) {
            opts->omit_frame_pointer = 1;
        }
        else if (strcmp(arg, "-fno-omit-frame-pointer") == 0) {
            opts->omit_frame_pointer = 0;
        }
        else if (strcmp(arg, "-fstack-protector-all") == 0) {
            opts->stack_protector = 2;
        }
        else if (strcmp(arg, "-fstack-protector-strong") == 0) {
            opts->stack_protector = 3;
        }
        else if (strcmp(arg, "-fstack-protector") == 0) {
            opts->stack_protector = 1;
        }
        else if (strcmp(arg, "-fno-stack-protector") == 0) {
            opts->stack_protector = 0;
        }
        else if (strcmp(arg, "-fno-builtin") == 0) {
            /* GCC: disable all builtin function recognition - the
             * abs/labs lowering (c-torture execute/builtins) consults it. */
            opts->no_builtin_all = 1;
        }
        else if (strcmp(arg, "-fsanitize=undefined") == 0) {
            opts->sanitize_overflow = 1;
            opts->sanitize_null = 1;
            opts->sanitize_vla_bound = 1;
            opts->sanitize_ptr_overflow = 1;
            opts->sanitize_bool = 1;
        }
        else if (strcmp(arg, "-fsanitize=null") == 0) {
            opts->sanitize_overflow = 1;
            opts->sanitize_null = 1;
        }
        else if (strcmp(arg, "-fno-sanitize=null") == 0) {
            opts->sanitize_null = 0;
        }
        else if (strcmp(arg, "-fsanitize=vla-bound") == 0) {
            opts->sanitize_overflow = 1;
            opts->sanitize_vla_bound = 1;
        }
        else if (strcmp(arg, "-fno-sanitize=vla-bound") == 0) {
            opts->sanitize_vla_bound = 0;
        }
        else if (strcmp(arg, "-fsanitize=pointer-overflow") == 0) {
            opts->sanitize_overflow = 1;
            opts->sanitize_ptr_overflow = 1;
        }
        else if (strcmp(arg, "-fno-sanitize=pointer-overflow") == 0) {
            opts->sanitize_ptr_overflow = 0;
        }
        else if (strcmp(arg, "-fsanitize=bool") == 0) {
            opts->sanitize_overflow = 1;
            opts->sanitize_bool = 1;
        }
        else if (strcmp(arg, "-fno-sanitize=bool") == 0) {
            opts->sanitize_bool = 0;
        }
        else if (strcmp(arg, "-fsanitize-trap") == 0) {
            /* GCC/Clang-compatible: enable the zero_san checks in trap mode
             * with a UBSan-style report before the trap (Sprint 167). */
            opts->sanitize_overflow = 1;
            opts->sanitize_report = 1;
            opts->sanitize_null = 1;
            opts->sanitize_vla_bound = 1;
            opts->sanitize_ptr_overflow = 1;
            opts->sanitize_bool = 1;
        }
        else if (strcmp(arg, "-fno-sanitize-trap") == 0) {
            opts->sanitize_report = 0;
        }
        else if (strcmp(arg, "-fsanitize=leak") == 0) {
            /* Sprint 169: freestanding atexit leak report. The zero_rt heap's
             * own bookkeeping is the detector; --zerocc-link routes the stub
             * through zeroc_leak_main_wrapper, which enables it. */
            opts->sanitize_leak = 1;
        }
        else if (strcmp(arg, "-fno-sanitize=leak") == 0) {
            opts->sanitize_leak = 0;
        }
        else if (strcmp(arg, "-fsanitize=address") == 0) {
            opts->sanitize_address = 1;
        }
        else if (strcmp(arg, "-fno-sanitize=address") == 0) {
            opts->sanitize_address = 0;
        }
        else if (strncmp(arg, "-fno-builtin-", 13) == 0 && arg[13]) {
            if (opts->no_builtin_count < 16) {
                opts->no_builtin[opts->no_builtin_count++] = strdup(arg + 13);
            }
        }
        else if (strcmp(arg, "-ffunction-sections") == 0) {
            opts->function_sections = 1;
        }
        else if (strcmp(arg, "-fno-function-sections") == 0) {
            opts->function_sections = 0;
        }
        else if (strcmp(arg, "-fdata-sections") == 0) {
            opts->data_sections = 1;
        }
        else if (strcmp(arg, "-fno-data-sections") == 0) {
            opts->data_sections = 0;
        }
        else if (strcmp(arg, "-flto") == 0 || strncmp(arg, "-flto=", 6) == 0) {
            opts->lto = 1;
        }
        else if (strcmp(arg, "-fno-lto") == 0) {
            opts->lto = 0;
        }
        else if (strcmp(arg, "-fprofile-generate") == 0) {
            opts->profile_generate = 1;
            opts->profile_generate_path = "default.zcprof";
        }
        else if (strncmp(arg, "-fprofile-generate=", 19) == 0) {
            opts->profile_generate = 1;
            opts->profile_generate_path = arg + 19;
        }
        else if (strcmp(arg, "-fno-profile-generate") == 0) {
            opts->profile_generate = 0;
        }
        else if (strcmp(arg, "-fprofile-use") == 0) {
            opts->profile_use = 1;
            opts->profile_use_path = "default.zcprof";
        }
        else if (strncmp(arg, "-fprofile-use=", 14) == 0) {
            opts->profile_use = 1;
            opts->profile_use_path = arg + 14;
        }
        else if (strcmp(arg, "-fno-profile-use") == 0) {
            opts->profile_use = 0;
        }
        else if (strcmp(arg, "-maes") == 0) {
            opts->has_aes = 1;
        }
        else if (strcmp(arg, "-mno-aes") == 0) {
            opts->has_aes = 0;
        }
        else if (strcmp(arg, "-mpclmul") == 0 || strcmp(arg, "-mpclmulqdq") == 0) {
            opts->has_pclmul = 1;
        }
        else if (strcmp(arg, "-mno-pclmul") == 0 || strcmp(arg, "-mno-pclmulqdq") == 0) {
            opts->has_pclmul = 0;
        }
        else if (strcmp(arg, "-mavx") == 0) {
            opts->has_avx = 1;
        }
        else if (strcmp(arg, "-mno-avx") == 0) {
            opts->has_avx = 0;
            opts->has_avx2 = 0;
        }
        else if (strcmp(arg, "-mavx2") == 0) {
            opts->has_avx = 1;
            opts->has_avx2 = 1;
        }
        else if (strcmp(arg, "-mno-avx2") == 0) {
            opts->has_avx2 = 0;
        }
        else if (strcmp(arg, "-mavx512f") == 0) {
            opts->has_avx = 1;
            opts->has_avx2 = 1;
            opts->has_avx512f = 1;
        }
        else if (strcmp(arg, "-mno-avx512f") == 0) {
            opts->has_avx512f = 0;
            opts->has_avx512bw = 0;
            opts->has_avx512dq = 0;
        }
        else if (strcmp(arg, "-mavx512bw") == 0) {
            opts->has_avx = 1;
            opts->has_avx2 = 1;
            opts->has_avx512f = 1;
            opts->has_avx512bw = 1;
        }
        else if (strcmp(arg, "-mno-avx512bw") == 0) {
            opts->has_avx512bw = 0;
        }
        else if (strcmp(arg, "-mavx512dq") == 0) {
            opts->has_avx = 1;
            opts->has_avx2 = 1;
            opts->has_avx512f = 1;
            opts->has_avx512dq = 1;
        }
        else if (strcmp(arg, "-mno-avx512dq") == 0) {
            opts->has_avx512dq = 0;
        }
        else if (zc_parse_avx512_ext_flag(arg, opts)) {
            /* -m[no-]avx512{vnni,vpopcntdq,vbmi,vbmi2,bf16,fp16} handled */
        }
        else if (strcmp(arg, "-msve") == 0) {
            opts->has_sve = 1;
        }
        else if (strcmp(arg, "-mno-sve") == 0) {
            opts->has_sve = 0;
            opts->has_sve2 = 0;
        }
        else if (strcmp(arg, "-msve2") == 0) {
            opts->has_sve = 1;
            opts->has_sve2 = 1;
        }
        else if (strcmp(arg, "-mno-sve2") == 0) {
            opts->has_sve2 = 0;
        }
        else if (strcmp(arg, "-mrvv") == 0) {
            opts->has_rvv = 1;
        }
        else if (strcmp(arg, "-mno-rvv") == 0) {
            opts->has_rvv = 0;
            opts->has_zvfhmin = 0;
        }
        else if (strcmp(arg, "-mzvfhmin") == 0) {
            /* Sprint 693: like GCC, Zvfhmin does not imply V
             * (__riscv_vector stays undefined for rv64gc_zvfhmin).
             * Alone it enables the fixed-width convert twins; with
             * -mrvv the scalable path. Plain V alone never enables
             * the converts. */
            opts->has_zvfhmin = 1;
        }
        else if (strcmp(arg, "-mno-zvfhmin") == 0) {
            opts->has_zvfhmin = 0;
        }
        else if (strncmp(arg, "-march=", 7) == 0) {
            if (strstr(arg, "+sve2")) {
                opts->has_sve = 1;
                opts->has_sve2 = 1;
            } else if (strstr(arg, "+sve")) {
                opts->has_sve = 1;
            }
            /* Sprint 693: token-wise RISC-V extension parsing. The old
             * strstr(arg, "v") matched the 'v' in "rv64gc" itself (and
             * would match "zvfhmin"), enabling RVV for plain marches.
             * Base token: single-letter extensions after rv32/rv64,
             * up to '_' or a version digit; then '+'-separated
             * multi-letter tokens matched whole. */
            {
                const char *m = arg + 7;
                const char *plus = strchr(m, '+');
                size_t blen = plus ? (size_t)(plus - m) : strlen(m);
                if (blen > 4 && m[0] == 'r' && m[1] == 'v' &&
                    m[2] >= '0' && m[2] <= '9' && m[3] >= '0' && m[3] <= '9') {
                    for (size_t i = 4; i < blen; i++) {
                        if (m[i] == '_' || (m[i] >= '0' && m[i] <= '9')) break;
                        if (m[i] == 'v') opts->has_rvv = 1;
                    }
                }
                /* Multi-letter tokens follow '_' in the base
                 * (rv64gcv_zvfhmin) or '+' (rv64gcv+zvfhmin). */
                for (const char *tok = m; *tok; tok++) {
                    if (*tok != '_' && *tok != '+') continue;
                    const char *s = tok + 1;
                    size_t tlen = 0;
                    while (s[tlen] && s[tlen] != '_' && s[tlen] != '+') tlen++;
                    if (tlen == 1 && s[0] == 'v') {
                        opts->has_rvv = 1;
                    } else if (tlen == 7 && strncmp(s, "zvfhmin", 7) == 0) {
                        opts->has_zvfhmin = 1;
                    }
                }
            }
        }
        else if (strcmp(arg, "--pe") == 0 || strcmp(arg, "-mpe") == 0) {
            opts->is_pe = 1;
        }
        else if (strcmp(arg, "--macho") == 0 || strcmp(arg, "-mmacho") == 0) {
            opts->is_macho = 1;
        }
        else if (strcmp(arg, "-arch") == 0 && i + 1 < argc) {
            /* Darwin spelling: -arch x86_64|arm64 selects the Mach-O
             * slice architecture (Sprint 1594). One slice per compile;
             * universal binaries are packaged with --fat. */
            const char *arch = argv[++i];
            if (strcmp(arch, "x86_64") == 0) {
                opts->target_arch = "x86_64-apple-darwin";
            } else if (strcmp(arch, "arm64") == 0 || strcmp(arch, "aarch64") == 0) {
                opts->target_arch = "aarch64-apple-darwin";
            } else {
                fprintf(stderr, "zerocc: error: unsupported -arch '%s' "
                                "(supported: x86_64, arm64)\n", arch);
                return -1;
            }
            opts->is_macho = 1;
        }
        else if (strncmp(arg, "-mmacosx-version-min=", 21) == 0) {
            int major = 0, minor = 0, patch = 0;
            if (sscanf(arg + 21, "%d.%d.%d", &major, &minor, &patch) < 1 ||
                major <= 0 || minor < 0 || patch < 0) {
                fprintf(stderr, "zerocc: error: invalid -mmacosx-version-min "
                                "'%s' (expected X.Y[.Z])\n", arg + 21);
                return -1;
            }
            opts->macos_version_min = major * 10000 + minor * 100 + patch;
            opts->is_macho = 1;
        }
        else if (strcmp(arg, "--fat") == 0 || strcmp(arg, "--macho-fat") == 0 || strcmp(arg, "--universal") == 0) {
            opts->is_fat = 1;
            opts->is_macho = 1;
        }
        else if (strcmp(arg, "-mwindows") == 0) {
            opts->is_pe = 1;
            opts->is_windows_gui = 1;
        }
        else if (strcmp(arg, "-mconsole") == 0) {
            opts->is_windows_gui = 0;
        }
        else if (strcmp(arg, "-mabi=ms") == 0 || strcmp(arg, "-mabi=win64") == 0) {
            opts->is_win64_abi = 1;
        }
        else if (strcmp(arg, "-mabi=sysv") == 0) {
            opts->is_win64_abi = 0;
        }
        else if (strcmp(arg, "-mthumb") == 0) {
            opts->is_thumb = 1;
        }
        else if (strcmp(arg, "-marm") == 0) {
            opts->is_thumb = 0;
        }
        else if (strcmp(arg, "-fseh") == 0 || strcmp(arg, "-funwind-tables") == 0 || strcmp(arg, "-fexceptions") == 0) {
            opts->emit_seh = 1;
        }
        else if (strcmp(arg, "-fno-seh") == 0 || strcmp(arg, "-fno-unwind-tables") == 0) {
            opts->emit_seh = 0;
        }
        else if ((strcmp(arg, "--target") == 0 && i + 1 < argc) || strncmp(arg, "--target=", 9) == 0) {
            if (strncmp(arg, "--target=", 9) == 0) {
                opts->target_arch = arg + 9;
            } else {
                opts->target_arch = argv[++i];
            }
            if (strstr(opts->target_arch, "pe") ||
                strstr(opts->target_arch, "mingw") ||
                strstr(opts->target_arch, "windows")) {
                opts->is_pe = 1;
            }
            if (strstr(opts->target_arch, "macho") ||
                strstr(opts->target_arch, "darwin") ||
                strstr(opts->target_arch, "macos") ||
                strstr(opts->target_arch, "apple")) {
                opts->is_macho = 1;
            }
            /* A board triple means what --baremetal means: bare-metal
             * runtime and startup through the built-in linker. It used to
             * drop the runtime (no startup; a Thumb image never reached
             * main) and, without --baremetal, to link a Linux program.
             * -nostdlib still leaves the runtime out. */
            if (!strstr(opts->target_arch, "linux") &&
                (strstr(opts->target_arch, "-none-") ||
                 strstr(opts->target_arch, "-elf") ||
                 strstr(opts->target_arch, "-baremetal"))) {
                opts->board_target = true;
                opts->baremetal = 1;
                opts->zerocc_link = 1;
            }
            if (strstr(opts->target_arch, "thumb") ||
                strstr(opts->target_arch, "cortex-m") ||
                strstr(opts->target_arch, "armv7-m") ||
                strstr(opts->target_arch, "armv6-m") ||
                strstr(opts->target_arch, "armv7e-m")) {
                opts->is_thumb = 1;
            }
        }
        else if (strcmp(arg, "--baremetal") == 0) {
            opts->board_target = true;
            opts->baremetal = 1;
            opts->zerocc_link = 1;
        }
        else if (strcmp(arg, "--semihosting") == 0) {
            opts->semihosting = 1;
            opts->board_target = true;
            opts->baremetal = 1;
            opts->zerocc_link = 1;
            add_macro_opt(opts, 'D', "__SEMIHOSTING__=1");
        }
        else if (strcmp(arg, "-ffreestanding") == 0) {
            opts->baremetal = 1;
        }
        else if (strcmp(arg, "-nostdlib") == 0 || strcmp(arg, "-nodefaultlibs") == 0) {
            opts->no_zerocc_rt = 1;
        }
        else if (strcmp(arg, "-T") == 0 && i + 1 < argc) {
            /* Sprint 1003: -T alone does not imply baremetal; a
             * hosted canonical SECTIONS script must keep the hosted
             * runtime/stub. Baremetal scripts (MEMORY regions or a
             * non-hosted ENTRY) are detected after parsing below. */
            opts->linker_script = argv[++i];
            opts->zerocc_link = 1;
        }
        else if (strncmp(arg, "-T", 2) == 0 && arg[2]) {
            opts->linker_script = arg + 2;
            opts->zerocc_link = 1;
        }
        else if (strcmp(arg, "--zerocc-link") == 0) {
            opts->zerocc_link = 1;
        }
        else if (strcmp(arg, "--bundled-sysroot") == 0) {
            opts->use_sysroot = 1;
            opts->bundled_sysroot = true;
        }
        else if (strncmp(arg, "--sysroot=", 10) == 0 && arg[10]) {
            opts->use_sysroot = 1;
            opts->sysroot_dir = arg + 10;
        }
        else if (strcmp(arg, "--sysroot") == 0 && i + 1 < argc) {
            opts->use_sysroot = 1;
            opts->sysroot_dir = argv[++i];
        }
        else if (strcmp(arg, "--zerocc-link-pie") == 0) {
            opts->zerocc_link = 1;
            opts->zerocc_link_pie = 1;
        }
        else if (strcmp(arg, "--gc-sections") == 0 || strcmp(arg, "-gc-sections") == 0 ||
                 strcmp(arg, "-Wl,--gc-sections") == 0) {
            opts->gc_sections = 1;
            opts->gc_sections_explicit = 1;
        }
        else if (strcmp(arg, "--no-gc-sections") == 0 || strcmp(arg, "-no-gc-sections") == 0 ||
                 strcmp(arg, "-Wl,--no-gc-sections") == 0) {
            opts->gc_sections = 0;
            opts->gc_sections_explicit = 1;
        }
        else if (strcmp(arg, "--print-gc-sections") == 0 || strcmp(arg, "-print-gc-sections") == 0 ||
                 strcmp(arg, "-Wl,--print-gc-sections") == 0 || strcmp(arg, "-Wl,-print-gc-sections") == 0) {
            opts->print_gc_sections = 1;
        }
        else if (strcmp(arg, "-e") == 0 && i + 1 < argc) {
            opts->entry_symbol = argv[++i];
        }
        else if (strncmp(arg, "--entry=", 8) == 0) {
            opts->entry_symbol = arg + 8;
        }
        else if (strcmp(arg, "--entry") == 0 && i + 1 < argc) {
            opts->entry_symbol = argv[++i];
        }
        else if (strncmp(arg, "-Wl,-e,", 7) == 0) {
            opts->entry_symbol = arg + 7;
        }
        else if (strncmp(arg, "-Wl,--entry=", 12) == 0) {
            opts->entry_symbol = arg + 12;
        }
        else if (strcmp(arg, "-u") == 0 && i + 1 < argc) {
            if (opts->undefined_sym_count < 32)
                opts->undefined_syms[opts->undefined_sym_count++] = argv[++i];
        }
        else if (strncmp(arg, "--undefined=", 12) == 0) {
            if (opts->undefined_sym_count < 32)
                opts->undefined_syms[opts->undefined_sym_count++] = arg + 12;
        }
        else if (strcmp(arg, "--undefined") == 0 && i + 1 < argc) {
            if (opts->undefined_sym_count < 32)
                opts->undefined_syms[opts->undefined_sym_count++] = argv[++i];
        }
        else if (strncmp(arg, "-Wl,-u,", 7) == 0) {
            if (opts->undefined_sym_count < 32)
                opts->undefined_syms[opts->undefined_sym_count++] = arg + 7;
        }
        else if (strncmp(arg, "-Wp,-MD,", 8) == 0) {
            if (!arg[8] || strchr(arg + 8, ',')) {
                fprintf(stderr, "zerocc: error: -Wp,-MD requires one dependency file name\n");
                return -1;
            }
            wp_dep_file = arg + 8;
        }
        else if (strcmp(arg, "-MD") == 0) {
            /* GCC chooses user-only when both switches are present. */
            if (opts->gen_deps != ZC_DEPS_USER) opts->gen_deps = ZC_DEPS_ALL;
        }
        else if (strcmp(arg, "-MMD") == 0) {
            opts->gen_deps = ZC_DEPS_USER;
        }
        else if (strcmp(arg, "-MP") == 0) {
            opts->emit_phony = 1;
        }
        else if (strcmp(arg, "-MF") == 0 && i + 1 < argc) {
            opts->dep_file = argv[++i];
        }
        else if (strncmp(arg, "-MF", 3) == 0) {
            opts->dep_file = arg + 3;
        }
        else if (strcmp(arg, "-MT") == 0 && i + 1 < argc) {
            opts->dep_target = argv[++i];
        }
        else if (strncmp(arg, "-MT", 3) == 0) {
            opts->dep_target = arg + 3;
        }
        else if (strcmp(arg, "-I") == 0 && i + 1 < argc) {
            add_include_dir_opt(opts, argv[++i], false);
        }
        else if (strncmp(arg, "-I", 2) == 0 && arg[2]) {
            add_include_dir_opt(opts, arg + 2, false);
        }
        else if (strcmp(arg, "-I") == 0) {
            fprintf(stderr, "zerocc: error: '-I' requires a directory argument\n");
            return 1;
        }
        else if (strcmp(arg, "-isystem") == 0 && i + 1 < argc) {
            /* Preserve search order and diagnostics; mark dependency kind. */
            add_include_dir_opt(opts, argv[++i], true);
        }
        else if (strncmp(arg, "-isystem", 8) == 0 && arg[8]) {
            add_include_dir_opt(opts, arg + 8, true);
        }
        else if (strcmp(arg, "-D") == 0 && i + 1 < argc) {
            add_macro_opt(opts, 'D', argv[++i]);
        }
        else if (strncmp(arg, "-D", 2) == 0 && arg[2]) {
            add_macro_opt(opts, 'D', arg + 2);
        }
        else if (strcmp(arg, "-D") == 0) {
            fprintf(stderr, "zerocc: error: '-D' requires a macro argument\n");
            return 1;
        }
        else if (strcmp(arg, "-U") == 0 && i + 1 < argc) {
            add_macro_opt(opts, 'U', argv[++i]);
        }
        else if (strncmp(arg, "-U", 2) == 0 && arg[2]) {
            add_macro_opt(opts, 'U', arg + 2);
        }
        else if (strcmp(arg, "-U") == 0) {
            fprintf(stderr, "zerocc: error: '-U' requires a macro argument\n");
            return 1;
        }
        else if (strcmp(arg, "-include") == 0 && i + 1 < argc) {
            if (opts->force_include_count < 8) {
                opts->force_includes[opts->force_include_count++] = strdup(argv[++i]);
            }
        }
        else if (strncmp(arg, "-include", 8) == 0 && arg[8]) {
            if (opts->force_include_count < 8) {
                opts->force_includes[opts->force_include_count++] = strdup(arg + 8);
            }
        }
        else if (strncmp(arg, "-L", 2) == 0 && arg[2] != '\0') {
            if (opts->lib_path_count < 32) {
                opts->lib_paths[opts->lib_path_count++] = arg + 2;
            }
        }
        else if (strcmp(arg, "-L") == 0 && i + 1 < argc) {
            if (opts->lib_path_count < 32) {
                opts->lib_paths[opts->lib_path_count++] = argv[++i];
            }
        }
        else if (strcmp(arg, "-l") == 0 && i + 1 < argc) {
            if (opts->lib_count < 32) {
                const char *nm = argv[++i];
                char *buf = malloc(strlen(nm) + 3);
                if (buf) {
                    sprintf(buf, "-l%s", nm);
                    opts->libs[opts->lib_count++] = buf;
                }
            }
        }
        else if (strncmp(arg, "-l", 2) == 0) {
            if (opts->lib_count < 32) {
                opts->libs[opts->lib_count++] = arg;
            }
        }
        else if (strcmp(arg, "--no-zerocc-rt") == 0) {
            opts->no_zerocc_rt = 1;
        }
        else if (strcmp(arg, "-dump-ir") == 0) {
            opts->dump_ir = 1;
        }
        else if (strcmp(arg, "--emit-zir") == 0) {
            opts->emit_zir = 1;
        }
        else if (strcmp(arg, "-dump-cfg") == 0) {
            opts->dump_cfg = 1;
        }
        else if (strcmp(arg, "-fverify-ir") == 0) {
            setenv("ZC_VERIFY_IR", "1", 1);
        }
        else if (strcmp(arg, "--profile-opts") == 0) {
            opts->profile_opts = 1;
        }
        else if (strcmp(arg, "-x") == 0 && i + 1 < argc) {
            const char *lang = argv[++i];
            if (strcmp(lang, "c") != 0 && strcmp(lang, "assembly") != 0 && strcmp(lang, "none") != 0) {
                fprintf(stderr, "zerocc: warning: ignoring unsupported language '%s'\n", lang);
            }
        }
        /* Build-system compatibility (Sprint 52): accept-and-ignore the
         * ubiquitous gcc flags so stock Makefile/CMake invocations work.
         * -v notes each ignored flag. NOTE: every branch below is guarded
         * by arg[0] == '-' - otherwise an input file whose second letter
         * is g/W/f/m (e.g. "hm.c") would be swallowed as a flag. */
        else if (arg[0] == '-' && arg[1] == 'g') {
            if (strcmp(arg, "-g0") == 0) {
                opts->debug_info = 0;
            } else if (strcmp(arg, "-gdwarf-5") == 0 || strcmp(arg, "-gdwarf5") == 0) {
                opts->debug_info = 1;
                opts->dwarf_version = 5;
            } else if (strcmp(arg, "-gdwarf-4") == 0 || strcmp(arg, "-gdwarf4") == 0) {
                opts->debug_info = 1;
                opts->dwarf_version = 4;
            } else if (strcmp(arg, "-gdwarf-3") == 0 || strcmp(arg, "-gdwarf-2") == 0) {
                opts->debug_info = 1;
                opts->dwarf_version = 4;
            } else {
                opts->debug_info = 1;
                if (!opts->dwarf_version) opts->dwarf_version = 4;
            }
        }
        else if (strcmp(arg, "-Wno-sve-fallback") == 0) {
            opts->no_sve_fallback_warn = 1;
        }
        else if (strncmp(arg, "-Wl,-soname,", 12) == 0 || strncmp(arg, "-Wl,-soname=", 12) == 0) {
            opts->soname = arg + 12;
        }
        else if (strncmp(arg, "-Wl,--soname=", 13) == 0 || strncmp(arg, "-Wl,--soname,", 13) == 0) {
            opts->soname = arg + 13;
        }
        else if (arg[0] == '-' && arg[1] == 'W' && arg[2]) {
            if (opts->verbose) fprintf(stderr, "zerocc: note: ignoring '%s' (warning controls not implemented yet)\n", arg);
        }
        else if (strcmp(arg, "-fPIC") == 0 || strcmp(arg, "-fpic") == 0 ||
                 strcmp(arg, "-fPIE") == 0 || strcmp(arg, "-fpie") == 0 ||
                 strcmp(arg, "-fsemantic-interposition") == 0 ||
                 strcmp(arg, "-fno-optimize-sibling-calls") == 0) {
            opts->disable_fib_loop = true;
            if (arg[2] == 'P' || arg[2] == 'p') opts->pic_flag = arg;
            else if (strcmp(arg, "-fsemantic-interposition") == 0) opts->semantic_interposition = 1;
        }
        else if (strcmp(arg, "-fno-semantic-interposition") == 0) {
            opts->semantic_interposition = -1;
        }
        else if (strncmp(arg, "-ftls-model=", 12) == 0) {
            const char *m = arg + 12;
            if (strcmp(m, "local-exec") == 0) {
                opts->tls_model = 1;
            } else if (strcmp(m, "initial-exec") == 0) {
                opts->tls_model = 2;
            } else if (strcmp(m, "global-dynamic") == 0) {
                opts->tls_model = 3;
            } else if (strcmp(m, "local-dynamic") == 0) {
                fprintf(stderr, "zerocc: error: -ftls-model=%s is not supported yet "
                                "(use global-dynamic, initial-exec, or local-exec)\n", m);
                return -1;
            } else {
                fprintf(stderr, "zerocc: error: unknown TLS model '%s' in %s\n", m, arg);
                return -1;
            }
        }
        else if (strncmp(arg, "-fvisibility=", 13) == 0) {
            const char *v = arg + 13;
            if (strcmp(v, "default") == 0) opts->default_visibility = ZC_SYM_VIS_DEFAULT;
            else if (strcmp(v, "hidden") == 0) opts->default_visibility = ZC_SYM_VIS_HIDDEN;
            else if (strcmp(v, "protected") == 0) opts->default_visibility = ZC_SYM_VIS_PROTECTED;
            else if (strcmp(v, "internal") == 0) opts->default_visibility = ZC_SYM_VIS_INTERNAL;
            else {
                fprintf(stderr, "zerocc: error: unknown visibility '%s' in %s "
                                "(expected default, hidden, protected, or internal)\n", v, arg);
                return -1;
            }
        }
        else if (strcmp(arg, "-fno-PIC") == 0 || strcmp(arg, "-fno-pic") == 0 ||
                 strcmp(arg, "-fno-PIE") == 0 || strcmp(arg, "-fno-pie") == 0) {
            opts->pic_flag = NULL;
        }
        else if (strcmp(arg, "-m32") == 0) {
            /* Sprint 1498 (Joint 5 probe): -m32 was silently ignored,
             * producing a 64-bit binary for a 32-bit request. */
            fprintf(stderr, "zerocc: error: -m32 is not supported; "
                            "use --target aarch32/riscv32 for 32-bit targets\n");
            return -1;
        }
        else if (arg[0] == '-' && arg[1] == 'f' && arg[2]) {
            /* Joint 5: unimplemented -f flags warn, never silently
             * ignore (compat: still compile, like the -fPIC warning). */
            fprintf(stderr, "zerocc: warning: ignoring '%s' "
                            "(flag not implemented yet)\n", arg);
        }
        else if (float_flag) {
            /* acted on by zc_resolve_float_request */
        }
        else if (arg[0] == '-' && arg[1] == 'm' && arg[2]) {
            fprintf(stderr, "zerocc: warning: ignoring '%s' "
                            "(machine tuning not implemented yet)\n", arg);
        }
        else if (strncmp(arg, "-std=", 5) == 0 || strncmp(arg, "--std=", 6) == 0) {
            const char *v = strncmp(arg, "--std=", 6) == 0 ? arg + 6 : arg + 5;
            if (strcmp(v, "c99") == 0) {
                opts->std_dialect = ZC_STD_C99;
            } else if (strcmp(v, "gnu99") == 0) {
                opts->std_dialect = ZC_STD_GNU99;
            } else if (strcmp(v, "c11") == 0 || strcmp(v, "c17") == 0) {
                opts->std_dialect = ZC_STD_C11;
            } else if (strcmp(v, "gnu11") == 0 || strcmp(v, "gnu17") == 0) {
                opts->std_dialect = ZC_STD_GNU11;
            } else if (strcmp(v, "c23") == 0 || strcmp(v, "c2y") == 0) {
                opts->std_dialect = ZC_STD_C23;
            } else if (strcmp(v, "gnu23") == 0 || strcmp(v, "gnu2y") == 0) {
                opts->std_dialect = ZC_STD_GNU23;
            } else if (strcmp(v, "c89") == 0) {
                opts->std_dialect = ZC_STD_C99; /* C89 leniency on top of C99 */
            } else if (strcmp(v, "gnu89") == 0) {
                opts->std_dialect = ZC_STD_GNU99;
            } else {
                fprintf(stderr, "zerocc: warning: unknown standard '%s' (targeting C99/C11)\n", v);
            }
        }
        else if (strcmp(arg, "-shared") == 0) {
            opts->is_shared = 1;
        }
        else if (strcmp(arg, "-static") == 0 || strcmp(arg, "--static") == 0) {
            opts->force_static = 1;
        }
        else if (strcmp(arg, "-dumpmachine") == 0) {
            const char *t = opts->target_arch ? opts->target_arch : "x86_64";
            if (strcmp(t, "aarch64") == 0 || strcmp(t, "arm64") == 0) printf("aarch64-linux-musl\n");
            else if (strcmp(t, "aarch32") == 0 || strcmp(t, "arm") == 0) printf("arm-linux-musleabihf\n");
            else if (strcmp(t, "riscv64") == 0) printf("riscv64-linux-musl\n");
            else if (strcmp(t, "riscv32") == 0) printf("riscv32-linux-musl\n");
            else printf("x86_64-linux-musl\n");
            return 0;
        }
        else if (strcmp(arg, "-dumpversion") == 0) {
            printf("11.0.0\n");
            return 0;
        }
        else if (strcmp(arg, "-pie") == 0) {
            opts->link_pie = 1;
        }
        else if (strcmp(arg, "-no-pie") == 0 || strcmp(arg, "-nopie") == 0) {
            opts->link_pie = 0;
        }
        else if (strcmp(arg, "-pthread") == 0 || strcmp(arg, "-pipe") == 0 ||
                 strcmp(arg, "-rdynamic") == 0 ||
                 strncmp(arg, "-Wl,", 4) == 0 ||
                 strncmp(arg, "--specs=", 8) == 0 || strncmp(arg, "-specs=", 7) == 0) {
            if (opts->verbose) fprintf(stderr, "zerocc: note: ignoring '%s' (not applicable to zerocc's static output)\n", arg);
        }
        else if (strcmp(arg, "-w") == 0 || strcmp(arg, "-Wno-pragma-float") == 0) {
            /* Warning controls (Sprint 70): -w suppresses all warnings -
             * zerocc's diagnostics are error-shaped and not gated on a
             * warning level, so accepting it is a no-op. */
            if (strcmp(arg, "-w") == 0) opts->inhibit_warnings = true;
            if (opts->verbose) fprintf(stderr, "zerocc: note: ignoring '%s' (warning control)\n", arg);
        }
        else if (strncmp(arg, "--param", 7) == 0) {
            /* Tuning knobs (Sprint 70): --param=NAME=VALUE or
             * --param NAME VALUE - both forms ignored. */
            if (arg[7] == '=') {
                if (opts->verbose) fprintf(stderr, "zerocc: note: ignoring '%s' (tuning knob)\n", arg);
            } else {
                /* Consume the value argument too. */
                if (i + 1 < argc) i++;
                if (opts->verbose) fprintf(stderr, "zerocc: note: ignoring '--param' (tuning knob)\n");
            }
        }
        else if (arg[0] != '-') {
            if (opts->input_count < ZERO_CC_MAX_INPUTS) {
                opts->input_files[opts->input_count++] = arg;
            } else {
                fprintf(stderr, "zerocc: error: too many input files (max %d)\n", ZERO_CC_MAX_INPUTS);
                print_usage(argv[0]);
                return -1;
            }
        }
        else {
            fprintf(stderr, "Unknown option: %s\n", arg);
            return -1;
        }
    }

    if (opts->dump_macros && !opts->emit_preproc) {
        fprintf(stderr, "zerocc: error: -dM requires -E\n");
        return -1;
    }

    if (wp_dep_file) {
        /* GCC forwards these preprocessor options after its own dependency
         * options. In the absence of -MD/-MMD, cpp derives the target from
         * the source, regardless of the driver's -o. Explicit -MT wins. */
        opts->dep_source_target = opts->gen_deps == ZC_DEPS_NONE;
        opts->gen_deps = ZC_DEPS_ALL;
        opts->dep_file = wp_dep_file;
    }

    if (opts->output_file) {
        size_t olen = strlen(opts->output_file);
        if (olen >= 4 && (strcmp(opts->output_file + olen - 4, ".exe") == 0 ||
                          strcmp(opts->output_file + olen - 4, ".EXE") == 0 ||
                          strcmp(opts->output_file + olen - 4, ".obj") == 0 ||
                          strcmp(opts->output_file + olen - 4, ".OBJ") == 0 ||
                          strcmp(opts->output_file + olen - 4, ".dll") == 0 ||
                          strcmp(opts->output_file + olen - 4, ".DLL") == 0)) {
            opts->is_pe = 1;
            if (strcmp(opts->output_file + olen - 4, ".dll") == 0 ||
                strcmp(opts->output_file + olen - 4, ".DLL") == 0) {
                opts->is_shared = 1;
            }
        }
        if (olen >= 6 && (strcmp(opts->output_file + olen - 6, ".dylib") == 0 ||
                          strcmp(opts->output_file + olen - 6, ".DYLIB") == 0 ||
                          strcmp(opts->output_file + olen - 6, ".macho") == 0)) {
            opts->is_macho = 1;
            if (strcmp(opts->output_file + olen - 6, ".dylib") == 0 ||
                strcmp(opts->output_file + olen - 6, ".DYLIB") == 0) {
                opts->is_shared = 1;
            }
        }
    }

    /* Sprint 1003: baremetal script detection. A script with MEMORY
     * regions or ENTRY(<non-hosted>) selects the baremetal runtime
     * and defines; a plain hosted SECTIONS script does not. Explicit
     * --baremetal/-ffreestanding/target already set the flag. */
    if (opts->linker_script && !opts->board_target) {
        FILE *sf = fopen(opts->linker_script, "rb");
        if (sf) {
            static char sbuf[65536];
            size_t sn = fread(sbuf, 1, sizeof(sbuf) - 1, sf);
            fclose(sf);
            sbuf[sn] = '\0';
            const char *p = sbuf;
            while (*p) {
                if (strncmp(p, "MEMORY", 6) == 0 &&
                    !(p[6] >= 'A' && p[6] <= 'Z') && !(p[6] >= 'a' && p[6] <= 'z') &&
                    !(p[6] >= '0' && p[6] <= '9') && p[6] != '_') {
                    opts->board_target = true;
                    opts->baremetal = 1;
                    break;
                }
                if (strncmp(p, "ENTRY", 5) == 0) {
                    const char *q = p + 5;
                    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
                    if (*q == '(') {
                        q++;
                        while (*q == ' ' || *q == '\t') q++;
                        if (strncmp(q, "main", 4) != 0 &&
                            strncmp(q, "_start", 6) != 0) {
                            opts->board_target = true;
                            opts->baremetal = 1;
                            break;
                        }
                    }
                }
                p++;
            }
        }
    }

    if (opts->input_count == 0) {
        fprintf(stderr, "Error: No input file specified\n");
        print_usage(argv[0]);
        return -1;
    }

    /* Joint 10 Stage 1/3c/3d + 10.5: x86-64, AArch64, RISC-V 64/32, and
     * AArch32 ELF support PIC-lite (-fPIC/-fPIE/-shared). */
    bool x86_64_elf = !opts->is_pe && !opts->is_macho &&
                      (!opts->target_arch || strcmp(opts->target_arch, "x86_64") == 0 ||
                       strcmp(opts->target_arch, "x86-64") == 0 ||
                       strcmp(opts->target_arch, "amd64") == 0);
    bool pic_elf_supported = x86_64_elf || (!opts->is_pe && !opts->is_macho && opts->target_arch &&
                      (strcmp(opts->target_arch, "aarch64") == 0 ||
                       strcmp(opts->target_arch, "arm64") == 0 ||
                       strcmp(opts->target_arch, "riscv64") == 0 ||
                       strcmp(opts->target_arch, "riscv32") == 0 ||
                       strcmp(opts->target_arch, "aarch32") == 0 ||
                       strcmp(opts->target_arch, "arm32") == 0 ||
                       strcmp(opts->target_arch, "armv7") == 0 ||
                       strcmp(opts->target_arch, "thumb") == 0));
    if (opts->is_shared && !opts->is_pe && !opts->is_macho &&
        !opts->emit_object && !opts->emit_asm && !opts->emit_preproc) {
        if (!pic_elf_supported) {
            fprintf(stderr, "zerocc: error: -shared is not supported for %s ELF targets yet "
                            "(no position-independent code); build a static library instead\n",
                    opts->target_arch ? opts->target_arch : "this");
            return -1;
        }
        if (opts->force_static) {
            fprintf(stderr, "zerocc: error: -shared and -static cannot be used together\n");
            return -1;
        }
        if (opts->zerocc_link && !x86_64_elf && (!opts->target_arch || (
            strcmp(opts->target_arch, "aarch64") != 0 && strcmp(opts->target_arch, "arm64") != 0 &&
            strcmp(opts->target_arch, "riscv64") != 0 && strcmp(opts->target_arch, "rv64") != 0))) {
            fprintf(stderr, "zerocc: error: -shared with --zerocc-link currently supports "
                            "x86-64, aarch64, and riscv64 ELF64 only (use the system linker)\n");
            return -1;
        }
        if (!opts->pic_flag) opts->pic_flag = "-fPIC";
    }
    if (opts->pic_flag && !opts->inhibit_warnings && !opts->is_pe && !opts->is_macho &&
        !opts->emit_preproc && !pic_elf_supported) {
        fprintf(stderr, "zerocc: warning: %s has no effect: ELF output is not "
                        "position-independent yet\n", opts->pic_flag);
    }
    /* Win64 expects unwind tables, so PE output gets them unless refused:
     * single-unit images, COFF objects (-c, as .pdata/.xdata sections with
     * ADDR32NB relocations), and multi-file links (merged from the input
     * objects).  Text assembly (-S) has no .seh directive emission yet. */
    if (opts->emit_seh < 0) {
        opts->emit_seh = opts->is_pe && !opts->emit_asm;
    }
    return 1; /* Continue with compilation */
}


/* Keep the object-format order in sync with compile_and_link. */
static const char *zc_non_linux_target_name(const CompileOptions *opts) {
    if (opts->is_pe) return "Windows PE/COFF";
    if (opts->is_macho) return "Darwin Mach-O";
    if (opts->board_target) return "bare-metal board";
    return NULL;
}

#endif /* ZERO_CC_DRIVER_DRIVER_OPTS_H */
