/* Joint 5 slice 2 (Sprint 1475): one declarative row per driver mode.
 * Mode selection and per-mode feature support used to be re-derived in
 * src/main.c dispatch, toolchain probing, and driver/link_pipeline.c;
 * a feature supported in one mode was silent in another unless every
 * site remembered it.  Consumers read this table instead: dispatch in
 * main.c, runtime-archive and unsupported-feature diagnostics in
 * link_pipeline.c.  An unsupported feature is a diagnostic naming the
 * mode from the table, never silence.  Inventory and probe:
 * docs/joint-5-driver-inventory.md, tools/verify/driver_mode_matrix.py.
 * Include after driver_opts.h (CompileOptions). */
#ifndef ZERO_CC_DRIVER_MODE_TABLE_H
#define ZERO_CC_DRIVER_MODE_TABLE_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    ZC_MODE_JIT,
    ZC_MODE_AOT,
    ZC_MODE_RAW_AOT,
    ZC_MODE_TEXT,
    ZC_MODE_OBJECT,
    ZC_MODE_OWN_LINK,
    ZC_MODE_OWN_PIE,
    ZC_MODE_STATIC,
    ZC_MODE_PIE,
    ZC_MODE_LTO,
    ZC_MODE_SHARED,
    ZC_MODE_PE,
    ZC_MODE_MACHO,
    ZC_MODE_BAREMETAL,
    ZC_MODE_PREPROC,
    ZC_MODE_ZIR,
    ZC_MODE_COUNT
} ZcDriverMode;

typedef enum {
    ZC_RUNTIME_IN_PROCESS, /* zero_rt helpers linked into zerocc (JIT) */
    ZC_RUNTIME_ZERO_RT,    /* zero_rt.a auto-linked / fallback archive */
    ZC_RUNTIME_OWN_LINK,   /* zero_rt.a, or sysroot libzerort.a slim */
    ZC_RUNTIME_USER_LINK,  /* helpers left for the user's link (diag) */
    ZC_RUNTIME_NONE        /* no link step */
} ZcDriverRuntime;

typedef struct {
    ZcDriverMode mode;
    const char *name;     /* matrix column name */
    const char *spelling; /* how the user asks for it */
    ZcDriverRuntime runtime;
    bool init_fini;       /* ctor/dtor startup arrays run (Sprint 1474) */
    bool tls;             /* _Thread_local objects link and run */
    bool custom_sections; /* section("...") objects link and run */
    bool links_executable;
} ZcDriverModeRow;

static const ZcDriverModeRow zc_driver_modes[ZC_MODE_COUNT] = {
    {ZC_MODE_JIT, "jit", "--run", ZC_RUNTIME_IN_PROCESS, true, true, true, false},
    {ZC_MODE_AOT, "aot", "-o", ZC_RUNTIME_ZERO_RT, true, true, true, true},
    {ZC_MODE_RAW_AOT, "raw_aot", "ZC_RAW_AOT=1 -o", ZC_RUNTIME_ZERO_RT, true, true, true, true},
    {ZC_MODE_TEXT, "text", "-S", ZC_RUNTIME_USER_LINK, true, true, true, false},
    {ZC_MODE_OBJECT, "object", "-c", ZC_RUNTIME_USER_LINK, true, true, true, false},
    {ZC_MODE_OWN_LINK, "zerocc_link", "--zerocc-link", ZC_RUNTIME_OWN_LINK, true, true, true, true},
    {ZC_MODE_OWN_PIE, "zerocc_pie", "--zerocc-link-pie", ZC_RUNTIME_OWN_LINK, true, false, true, true},
    {ZC_MODE_STATIC, "static", "-static", ZC_RUNTIME_OWN_LINK, true, false, true, true},
    {ZC_MODE_PIE, "pie", "-fPIE -pie", ZC_RUNTIME_ZERO_RT, true, true, true, true},
    {ZC_MODE_LTO, "lto", "-flto", ZC_RUNTIME_ZERO_RT, true, true, true, true},
    {ZC_MODE_SHARED, "shared", "-shared", ZC_RUNTIME_ZERO_RT, true, true, true, false},
    {ZC_MODE_PE, "pe", "--pe", ZC_RUNTIME_ZERO_RT, true, false, false, true},
    {ZC_MODE_MACHO, "macho", "--macho", ZC_RUNTIME_ZERO_RT, false, false, false, true},
    {ZC_MODE_BAREMETAL, "baremetal", "--baremetal/-T", ZC_RUNTIME_OWN_LINK, true, false, true, true},
    {ZC_MODE_PREPROC, "preproc", "-E", ZC_RUNTIME_NONE, false, false, false, false},
    {ZC_MODE_ZIR, "zir", "--emit-zir", ZC_RUNTIME_NONE, false, false, false, false},
};

/* The one mode-selection decision, in dispatch order.  Toolchain
 * probing in main.c may still upgrade AOT to OWN_LINK/STATIC (no
 * system linker, -static) before dispatch; callers that run after
 * probing see the upgraded row. */
static inline const ZcDriverModeRow *zc_driver_mode_select(const CompileOptions *opts) {
    ZcDriverMode mode;
    if (opts->emit_zir) mode = ZC_MODE_ZIR;
    else if (opts->emit_preproc) mode = ZC_MODE_PREPROC;
    else if (opts->emit_asm) mode = ZC_MODE_TEXT;
    else if (opts->emit_object) mode = ZC_MODE_OBJECT;
    else if (opts->is_pe) mode = ZC_MODE_PE;
    else if (opts->is_macho) mode = ZC_MODE_MACHO;
    else if (opts->run_mode) mode = ZC_MODE_JIT;
    else if (opts->is_shared) mode = ZC_MODE_SHARED;
    else if (opts->baremetal) mode = ZC_MODE_BAREMETAL;
    else if (opts->zerocc_link_pie) mode = ZC_MODE_OWN_PIE;
    else if (opts->force_static) mode = ZC_MODE_STATIC;
    else if (opts->zerocc_link) mode = ZC_MODE_OWN_LINK;
    else if (opts->lto) mode = ZC_MODE_LTO;
    else if (opts->pic_flag) mode = ZC_MODE_PIE;
    else if (getenv("ZC_RAW_AOT")) mode = ZC_MODE_RAW_AOT;
    else mode = ZC_MODE_AOT;
    return &zc_driver_modes[mode];
}

/* Validate mutually exclusive driver mode flags before dispatch.
 * Contradictory mode combinations diagnose loudly instead of silently
 * letting one flag win. */
static inline bool zc_driver_mode_validate(const CompileOptions *opts) {
    const char *msg = NULL;
    if (opts->is_pe && opts->is_macho)
        msg = "cannot combine --pe and --macho";
    else if (opts->baremetal && opts->is_shared)
        msg = "-shared is not supported in baremetal mode (--baremetal/-T)";
    else if (opts->baremetal && opts->run_mode)
        msg = "--run is not supported in baremetal mode (--baremetal/-T)";
    else if (opts->run_mode && opts->emit_zir)
        msg = "cannot combine --run with --emit-zir";
    else if (opts->run_mode && opts->emit_preproc)
        msg = "cannot combine --run with -E";
    else if (opts->run_mode && opts->emit_asm)
        msg = "cannot combine --run with -S";
    else if (opts->run_mode && opts->emit_object)
        msg = "cannot combine --run with -c";
    else if (opts->run_mode && opts->is_shared)
        msg = "cannot combine --run with -shared";
    else if (opts->emit_zir && opts->emit_preproc)
        msg = "cannot combine --emit-zir with -E";
    else if (opts->emit_zir && opts->emit_asm)
        msg = "cannot combine --emit-zir with -S";
    else if (opts->emit_zir && opts->emit_object)
        msg = "cannot combine --emit-zir with -c";
    else if (opts->emit_zir && opts->is_shared)
        msg = "cannot combine --emit-zir with -shared";
    else if (opts->emit_zir && opts->lto)
        msg = "cannot combine --emit-zir with -flto";
    else if (!opts->emit_preproc && opts->emit_object && opts->emit_asm)
        msg = "cannot combine -c and -S";
    else if (opts->force_static && opts->link_pie)
        msg = "cannot combine -static and -pie (use --zerocc-link-pie for static PIE)";
    if (msg) {
        fprintf(stderr, "zerocc: error: %s\n", msg);
        return false;
    }
    return true;
}

/* Whether the selected driver mode supports the opt-in x86-64 W^X callback pool. */
static inline bool zc_driver_mode_allows_wx_tramp_pool(const CompileOptions *opts,
                                                       ZeroCCISA isa,
                                                       bool is_win64_abi,
                                                       bool pool_requested) {
    return pool_requested && isa == ISA_X86_64 && !is_win64_abi &&
           !opts->is_pe && !opts->is_macho && !opts->baremetal &&
           !opts->lto && !opts->run_mode;
}

/* Unsupported feature in this mode: loud, naming the mode. */
static inline void zc_driver_mode_unsupported(const ZcDriverModeRow *row,
                                              const char *feature) {
    fprintf(stderr, "zerocc: error: %s is not supported in %s mode (%s)\n",
            feature, row->name, row->spelling);
}
/* Sprint 1485 (Joint 5): text/object output referencing zc_* runtime
 * helpers (__int128, overflow, soft-float) leaves them undefined for
 * the user's link; name them and the remedy at compile time instead
 * of a bare undefined-reference at link time. Sprint 1498: match the
 * exact helper names lowering emits, not every user zc_* prototype
 * (a declared-but-uncalled zc_header_stop broke header coverage). */
static inline bool zc_is_runtime_helper(const char *name) {
    static const char *const helpers[] = {
        "zc_a32_extend_f16_bits", "zc_a32_trunc_f16_bits",
        "zc_checked_overflow128", "zc_divmod128_w32",
        "zc_ext80_complex_product", "zc_fp_bits_to_i128",
        "zc_i128_to_fp_bits", "zc_sar128_v", "zc_sar64", "zc_sdiv128",
        "zc_sdiv64", "zc_shl128_v", "zc_shl64", "zc_shr128_v", "zc_shr64",
        "zc_smod128", "zc_smod64", "zc_udiv128", "zc_udiv64",
        "zc_umod128", "zc_umod64",
    };
    for (size_t i = 0; i < sizeof(helpers) / sizeof(helpers[0]); i++)
        if (strcmp(name, helpers[i]) == 0) return true;
    return false;
}
static inline void zc_note_helper_refs(ZeroCCCompiler *comp, CompileOptions *opts) {
    if (!opts->emit_asm && !opts->emit_object) return;
    bool any = false;
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *f = &comp->syms.functions[i];
        if (!zc_is_runtime_helper(f->name)) continue;
        if (!f->is_prototype && !f->is_external) continue;
        if (!any) {
            fprintf(stderr, "zerocc: note: %s output references ZeroCC "
                            "runtime helper(s):",
                    opts->emit_asm ? "text" : "object");
            any = true;
        }
        fprintf(stderr, " %s", f->name);
    }
    if (any)
        fprintf(stderr, "\nzerocc: note: link the helper archive "
                        "(libzerort.a from the sysroot, or zero_rt.a) "
                        "with your link, or use a driver mode that "
                        "links it (--zerocc-link, -o)\n");
}

#endif
