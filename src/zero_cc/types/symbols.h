#ifndef ZERO_CC_TYPES_SYMBOLS_H
#define ZERO_CC_TYPES_SYMBOLS_H

#include <stddef.h>

#include <stdint.h>
#include <stdio.h>
#include "zero_cc/isa/ilp32_vararg.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/target_traits.h"
#include "zero_cc/isa/riscv/riscv64_vararg.h"
#include "zero_cc/core/compiler_state.h"
#include "zero_cc/core/buffers.h"
#include "zero_cc/types/token.h"
#include "zero_cc/types/type_system.h"
#include "zero_cc/semantic/expr.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/lowering_state.h"
#include "zero_cc/ir/label_patcher.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/cfg.h"

/* Compiler & Emitter Context */
typedef struct ZeroCCStrChunk ZeroCCStrChunk;
typedef struct ZeroCCGlobalVar ZeroCCGlobalVar;
typedef struct ZeroCCAsmStmt ZeroCCAsmStmt;

/* Static TLS variable descriptor (declaration order). The TLS backend's
 * finalize() lays these out into the .tdata/.tbss block. */
typedef struct {
    char name[128];
    size_t size;
    size_t align;
    bool has_init;
    int64_t init;
} ZeroCCTLSVar;

/* Sprint 382: JIT run settings, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCJitState {
    int mode;                             /* 1 when compiling for --run JIT */
    int argc;                             /* JIT main argc (if >0) */
    char **argv;                          /* JIT main argv */
} ZeroCCJitState;

/* Sprint 386: pending declaration attributes, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCPendingAttrs {
    /* GNU __attribute__((section("name"))): set by the file-scope loop when a
     * `__zc_section__("name")` marker is found on the current declaration.  Consumed
     * by add_global_var (objects) and by the function registration (Sprint 108,
     * functions) to place the entity in the named ELF section (AOT -c). */
    char section[64];

    /* GNU __attribute__((weak)): set by the file-scope loop when a
     * `__zc_weak__` marker (preprocessor-emitted for `__attribute__((weak))`)
     * is found on the current declaration.  Consumed by add_global_var
     * (objects) and the function registration to mark the entity a weak
     * ELF symbol (AOT -c), so a later strong definition in another TU wins
     * at link time (Unity test-framework setup stubs). */
    int weak;
    /* GNU __attribute__((visibility("default"|"hidden"|"protected"|"internal")))
     * (Joint 6.1, Sprint 1505). */
    uint8_t visibility;
    bool visibility_set;

    /* C23 constexpr: set by the file-scope loop when a `constexpr` keyword
     * is found on a function declaration.  Consumed by zero_cc_compile_function
     * to set ZeroCCFunction.is_constexpr, enabling compile-time evaluation
     * of calls to this function in constant-expression contexts. */
    int constexpr_fn;

    /* Embedded ISR: set by file-scope loop when __zc_interrupt__ marker is found */
    int interrupt;
    char interrupt_mode[32];
    bool constructor;
    int constructor_priority; /* -1 = unprioritized (Sprint 1474) */
    bool destructor;
    int destructor_priority;
    bool startup_bad; /* malformed ctor/dtor priority: diagnose */

    /* Microsoft x64 Calling Convention: 0 = default, 1 = ms_abi, 2 = sysv_abi */
    int ms_abi;
    /* AArch32 pcs attribute: 0 = default, 1 = aapcs, 2 = aapcs-vfp */
    int a32_pcs;
    /* Windows PE/COFF declspec attributes */
    int dllimport;
    int dllexport;
    /* Pending GNU __attribute__((packed)) (preprocessor marker
     * __zc_packed__) seen between the struct/union keyword and the tag:
     * consumed by the specifier parsers, applied and cleared by the next
     * zero_cc_parse_struct_body call. */
    bool struct_packed;
    char alias_target[128]; /* GNU alias("tgt") on this declaration (1486) */
} ZeroCCPendingAttrs;

/* Sprint 385: diagnostics state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCDiagState {
    int had_error;
    /* Legacy display buffer. Sized to hold a formatted message plus the
     * "(near '<token>')" suffix that diag_report_error_at_token appends
     * (see full_buf in diagnostics.c, 320B). */
    char error_msg[512];
    /* Rich diagnostics system */
    DiagBuf buf;
    Arena *arena;
    /* GCC diagnostic pragma state (from preprocessor) */
    struct {
        bool warning_as_error;
        char *disabled_warnings[64];
        int disabled_warning_count;
    } pragma;
} ZeroCCDiagState;

/* Sprint 384: assembly output and inline-asm state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCAsmState {
    bool emit;                             /* Emit assembly (-S flag) */
    FILE *out;                             /* Assembly output file (NULL = stdout) */
    bool debug_file_emitted;               /* .file 1 registered for this text output */
    /* Current OP_CALL metadata (IRCallMeta *) during -S emission. */
    const void *cur_call_meta;
    uint32_t san_check_seq;
    uint32_t pic_pool_seq; /* Joint 10.5: unique .Lpic_* text pool labels */
    /* GNU __asm__ statement payloads (Sprint 135): the parser appends one
     * ZeroCCAsmStmt per non-empty template; NODE_ASM.int_val indexes this
     * array. Freed with the compiler. */
    ZeroCCAsmStmt *stmts;
    size_t stmt_count;
    size_t stmt_cap;
    /* File-scope inline asm templates (Sprint 138, Phase 4) */
    char **file_scope;
    size_t file_scope_count;
    size_t file_scope_cap;
    /* Inline-asm operand temps for the function being lowered (Sprint 135).
     * Parallel lists, reset per function: operand temps are marked no_spill
     * in LRA (the template references them at the OP_ASM site), and a fixed
     * constraint (a/b/c/d/S/D) pre-colors them to the pool index. */
    int *operand_temps;
    int *fixed_regs;
    size_t operand_count;
    size_t operand_cap;
} ZeroCCAsmState;

/* Sprint 389: IR state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCIrState {
    int next_temp_id;                     /* Next temporary variable ID */
    uint16_t next_label;               /* Next IR label index (resets per function) */
    uint32_t ovf_label;                /* Monotonic text-asm overflow-trap label seed
                                             (never reset per function, so .Lovf_%u labels
                                             stay unique across functions in one .s file) */
    /* Sprint 118 (type-system hardening #1): per-temp value-type tag table,
     * indexed by temp id (0..65534); lazily allocated, reset in ir_reset.
     * Stamped at lowering from the AST node's semantic TypeInfo (the
     * frontend's verdict) and cross-checked against the backend width marks
     * by tools/type_tag_verifier.py + the per-expression flag check in
     * lower_expr. Slice 1: emitted, NOT consumed by codegen. */
    uint8_t *type_tags;
    uint32_t type_tags_hi;           /* High-water mark of tagged ids */
    size_t type_tag_mismatches;           /* flag/tag disagreement count (Sprint 118) */

    /* CFG layer cache (Sprint 35 Phase 2): lazily built view over the IR,
     * invalidated whenever cfg_version is bumped (ir_reset, optimizer
     * passes, callee-save append). */
    ZeroCCCFG cfg;
    uint64_t cfg_version;

    /* IR arena - dynamic instruction buffer */
    IRArena arena;              /* IR instruction arena */
} ZeroCCIrState;

/* Sprint 388: local symbol table and frame state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCLocalsState {
    ZeroCCSym *syms;
    size_t count;
    size_t capacity;
    int32_t *hash_buckets;
    size_t   hash_bucket_count;
    int32_t *hash_next;
    /* Block scope (C11 6.2.1): when lowering a NODE_BLOCK, local lookup is
     * capped at this many local symbols (visible indices 0..bound-1).
     * Symbols at index >= bound were declared in a LATER sibling block and
     * must not shadow references in the current block. -1 = unbounded.
     * Set from NODE_BLOCK->aux.step (parse-time loc.count + 1). */
    int32_t lookup_bound;
    /* Where the next block parsed puts the type of its last expression. */
    struct ZeroCCType *block_value;
    /* GNU `__label__`: block-scoped names, innermost last (decl_label.c). */
    ZeroCCLocalLabel local_labels[128];
    int local_label_count;
    unsigned local_label_serial;
    int32_t stack_frame;
    int32_t canary_offset;          /* Dedicated frame slot offset for stack protector canary */
    size_t static_seq;              /* Sprint 37: unique mangle counter for static locals */
} ZeroCCLocalsState;

/* Sprint 387: expression lowering and parsing state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCExprState {
    int is_float;
    /* _Float16 double model: the most recent zc_emit_cvth2d widening
     * (bits temp -> double temp). A consumer that needs to narrow the
     * SAME value back (the _Float16 return path) can reuse the bits
     * temp directly - narrowing a just-widened half is the identity,
     * and routing it through the cvtd2h helper makes the helper's own
     * definition (zero_rt __truncdfhf2) call itself. TEMP_NONE when no
     * widening is live; the return path clears it before evaluating
     * the return expression so a stale record cannot match. */
    int half_bits_temp;
    int half_value_temp;
    /* `a ?: b`: lowering of node `ref` happens once; later requests for it
     * return the same temp and value-model flags. ref 0 = inactive. */
    struct ZcSavedOperand {
        uint32_t ref;
        int done, temp, is_float, is_128, is_64, cx_valid, cx_rr, cx_ri, cx_esz,
            half_bits_temp, half_value_temp;
    } saved;
    /* Complex numbers (Sprint 227): temps holding the real and imaginary parts
     * of the most recent lower_expr if it produced a complex value in registers. */
    int cx_valid;
    int cx_rr;
    int cx_ri;
    int cx_esz;
    /* GNU __int128 (Sprint 109): 1 if the most recent lower_expr produced a
     * 128-bit (lo,hi) GPR128 value (a 128-bit local/global load, a 128-bit
     * arithmetic binop/unop, or a 128-bit cast); 0 if it produced a plain
     * 64-bit temp (a constant, a narrow value, a boolean, ...). Consumers
     * (assignment, binop) use it to decide whether to widen to GPR128. */
    int is_128;
    /* Sprint 170 (rv32 i64): 1 if the most recent lower_expr produced a
     * 64-bit (lo,hi) GPR64 value (a 64-bit local/global load, a 64-bit
     * arithmetic binop/unop, or a 64-bit cast) on --target riscv32; 0
     * otherwise (a 32-bit temp, a constant, a pointer, ...). Mirrors
     * is_128 but for the 64-bit pair ops. Consumers (assignment,
     * binop) use it to decide whether to emit *64 pair ops. Always 0 on
     * non-rv32 targets. */
    int is_64;
    /* Pointer stars consumed by the most recent zero_cc_parse_type_name
     * call (declarator stars immediately following the base specifier,
     * e.g. the `*` in `char *a, *b;`).  Multi-declarator parsing uses this
     * to recover the pre-star base type. */
    int type_ptr_depth;
    int depth;                             /* Expression parser recursion depth counter */
} ZeroCCExprState;

/* Sprint 383: DWARF debug info state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCDwarfState {
    int enabled;                           /* 1 = emit DWARF debug info (-g) */
    int version;                           /* 4 (default) or 5 (-gdwarf-5) */
    ZeroCCDwarfLineEntry *lines;           /* Line number entries for .debug_line */
    size_t line_count;
    size_t line_capacity;
    bool pending_prologue_end;
} ZeroCCDwarfState;

/* Sprint 391: compile options, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCOptionsState {
    /* Debug flags */
    bool dump_ir;  /* Dump IR after lowering */
    bool dump_cfg; /* Dump CFG after lowering (-dump-cfg) */
    bool ext80_long_double; /* SysV x86-64 binary80 scalar model. */

    int function_sections;                 /* -ffunction-sections: emit each function in .text.<name> */
    int data_sections;                     /* -fdata-sections: emit each global var in .data/.bss/.rodata.<name> */

    /* Optimization level (from -O flag) */
    OptLevel opt_level;

    /* Frame pointer policy (from -fomit-frame-pointer / -fno-omit-frame-pointer):
     * -1 = default (omit for fixed-frame functions at -O1 and above),
     *  0 = always keep the frame pointer,
     *  1 = always omit when the frame is static. */
    int omit_frame_pointer;
    bool disable_fib_loop; /* Keep recursive calls for PIC/shared or explicit no-sibling-call builds. */
    uint8_t pic_mode;      /* Joint 10 (ZcPicMode): 0=none, 1=PIE, 2=SHLIB_NO_INTERPOSE, 3=SHLIB_INTERPOSE. */
    uint8_t tls_model;     /* Joint 10 Stage 2: 0=auto (IE under pic_mode, else LE), 1=LE, 2=IE. */
    uint8_t default_visibility; /* Joint 10 Stage 2: -fvisibility=default|hidden|protected|internal. */
    bool lto_requested;  /* Driver selected -flto even for the ordinary machine-code half of Fat-LTO. */

    /* Standard dialect (from -std=): drives __STDC_VERSION__ and dialect-gated
     * keywords (true/false/constexpr under c23/gnu23).  ZeroCC's unified
     * permissive dialect accepts syntax from all standards regardless. */
    ZeroCCStdDialect std_dialect;

    /* -fno-builtin control (c-torture execute/builtins: the abs/labs
     * builtin lowering must fall back to a real call when the flag is set
     * and the user declares the function). */
    bool no_builtin_all;          /* -fno-builtin */
    int no_builtin_count;         /* -fno-builtin-<name> entries */
    char no_builtin_names[16][32];
    int sanitize_overflow;        /* -fsanitize=undefined: emit OP_OVF_TRAP after signed add/sub/mul */
    int sanitize_report;          /* -fsanitize-trap: report (UBSan-style) before each zero_san trap */
    int sanitize_address;         /* -fsanitize=address: target AddressSanitizer */
    bool bundled_asan;            /* native musl ASan range-check runtime */
    int sanitize_null;            /* -fsanitize=null: trap on NULL pointer dereference */
    int sanitize_vla_bound;       /* -fsanitize=vla-bound: trap on non-positive VLA dimension */
    int sanitize_ptr_overflow;    /* -fsanitize=pointer-overflow: trap on pointer index overflow */
    int sanitize_bool;            /* -fsanitize=bool: trap on invalid bool value */
    int stack_protector;          /* -fstack-protector[-all|-strong]: 0=off, 1=basic, 2=all, 3=strong */
    int profile_generate;         /* -fprofile-generate: instrument execution profile */
    int profile_use;              /* -fprofile-use: guide optimizations with profile */
    const char *profile_file;     /* profile file path (default.zcprof) */
    uint32_t pgo_block_seq;       /* per-function sequence number for PGO block IDs */
    size_t pgo_fn_name_rodata_offset; /* cached rodata offset of current function's name */
    struct ZeroCCPGOProfile *pgo_profile; /* loaded profile for -fprofile-use */
} ZeroCCOptionsState;

/* Sprint 392: target ISA and feature state, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCTargetState {
    /* ISA backend */
    ZeroCCISA isa;                        /* Target ISA */
    const ZeroCCISABackend *isa_backend;  /* ISA-specific codegen backend */
    bool is_thumb;                        /* ARM Thumb / Thumb-2 mode (Sprint 275) */
    bool is_v6m;   /* ARMv6-M: A32 words lowered to Thumb-1; is_thumb stays false */
    bool v6m_unaligned; /* a packed layout was declared: check addresses */
    bool hosted_linux;                    /* Driver-selected hosted ELF Unix target */
    bool is_windows;                      /* PE/MinGW target: LLP64, 2-byte wchar_t (Sprint 1583) */
    bool is_darwin;                       /* Mach-O target: __APPLE__/__MACH__, LP64 (Sprint 1594) */
    const char *no_fpu;                   /* flag ruling out an FPU, or NULL (Joint 15) */
    bool soft_float_ok;                   /* -c/-S: soft float may be expanded, nothing links */
    bool no_muldiv;                       /* RV32 -march without M: call libgcc helpers */
    /* Backend pointers */
    const ZeroCCTLSBackend *tls_backend;  /* TLS variable handling */
    bool has_avx;                          /* -mavx: enable 256-bit AVX vectors */
    bool has_aes;                          /* -maes: __AES__ defined (Sprint 1591) */
    bool has_pclmul;                       /* -mpclmul: __PCLMUL__ defined (Sprint 1591) */
    bool has_avx2;                         /* -mavx2: enable AVX2 vector integer ops */
    bool has_avx512f;                      /* -mavx512f: enable 512-bit AVX-512 foundation */
    bool has_avx512bw;                     /* -mavx512bw: enable AVX-512 byte and word instructions */
    bool has_avx512dq;                     /* -mavx512dq: enable AVX-512 doubleword and quadword instructions */
    bool has_sve;                          /* -msve: enable ARM Scalable Vector Extension */
    bool has_sve2;                         /* -msve2: enable ARM SVE2 */
    bool has_rvv;                          /* -mrvv: enable RISC-V Vector Extension (RVV 1.0) */
    bool has_zvfhmin;                      /* -mzvfhmin: Zvfhmin FP converts (Sprint 693) */
    bool rvv_dynamic_vl;                   /* true when dynamic vector length is in effect via vsetvli */
    bool used_avx;                         /* true if any 256-bit AVX instruction was emitted */
    bool used_avx512;                      /* true if any 512-bit AVX-512 instruction was emitted */
} ZeroCCTargetState;

/* Sprint 393: output sections, sizes and relocations, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCOutputState {
    ZeroCCBuffer text_section;            /* Machine bytecode (.text) */
    size_t text_alignment;                /* Extra base alignment requested by emitted text */
    bool soft_fp_used;                    /* RV32 FP was expanded: object is ilp32 */
    ZeroCCBuffer rodata_section;          /* Read-only string constants (.rodata) */
    ZeroCCBuffer data_section;            /* Initialized globals (.data) */
    size_t bss_size;                      /* .bss size */
    /* Static TLS block (_Thread_local, x86-64).  AOT: .tdata (initialized)
     * followed by .tbss (uninitialized); finalized by the TLS backend after
     * all top-level declarations.  JIT: the block lives in the data section
     * and TLS variables are ordinary globals (jit.mode = 1). */
    ZeroCCBuffer tls_data_section;        /* .tdata contents (AOT) */
    size_t tls_bss_size;                  /* .tbss size (AOT) */
    size_t tls_block_align;               /* .tdata/.tbss section alignment */
    ZeroCCReloc relocs[ZERO_CC_MAX_RELOCS];
    size_t reloc_count;
    /* Latch: the text reloc table overflowed and the error was reported once.
     * Emitters keep their silent-drop guard (compilation continues so the
     * user sees one clear error, not a cascade), but must call
     * zero_cc_reloc_overflow_note() on the drop path. */
    int reloc_overflow_reported;
    ZeroCCStringReloc str_relocs[ZERO_CC_MAX_STR_RELOCS];
    size_t str_reloc_count;
    ZeroCCDataReloc data_relocs[ZERO_CC_MAX_DATA_RELOCS];
    size_t data_reloc_count;
} ZeroCCOutputState;

/* Sprint 394: type, function and global symbol tables, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCSymbolState {
    ZeroCCTypedef typedefs[ZERO_CC_MAX_TYPEDEFS];
    size_t typedef_count;
    size_t fn_typedef_base;
    ZeroCCStructDef structs[ZERO_CC_MAX_STRUCTS];
    size_t struct_count;
    size_t fn_struct_base;
    /* Struct/union member-array ownership (make asan / LeakSanitizer):
     * every member array reachable from the live tables or the type pool
     * at the end of a compilation is RECORDED here (zero_cc_note_members_array)
     * instead of being freed per-compile - the structs/typedefs tables
     * persist across compiles, so a per-compile free would dangle an array
     * the next compile still reads; and an array retired by a redefinition
     * overwrite is unreachable from the tables by then, so a per-compile
     * free would leak it.  The list is the single owner: freed exactly once
     * in zero_cc_compiler_free. */
    ZeroCCStructMember **members_arrays;
    size_t members_arrays_count;
    size_t members_arrays_cap;
    ZeroCCEnumDef enums[ZERO_CC_MAX_ENUM_DEFS];
    size_t enum_count;
    /* Enum constants: open-addressing hash table (string -> value).
     * Power-of-two capacity; empty slots have name[0] == '\0'.
     * Grows on load factor > 0.7.  O(1) registration and lookup. */
    ZeroCCEnumConst *enum_constants;     /* dynamically allocated table */
    size_t enum_const_capacity;          /* power of two */
    size_t enum_const_count;             /* active entries */
    ZeroCCFunction functions[ZERO_CC_MAX_FUNCTIONS];
    size_t function_count;
    Arena *fn_arena;                      /* Arena for function parameter slices */
    /* Function-name hash backing zero_cc_find_function (Sprint 67):
     * covers entries [0, fn_hash_upto), incrementally updated - the table
     * is append-only.  Without it, a TU with 100k extern declarations
     * (c-torture compile/limits-externdecl) pays O(n^2) strcmps. */
    int32_t *fn_hash;                     /* open addressing; -1 = empty */
    int32_t *fn_hash_next;                /* same-name chain per entry; -1 end */
    size_t fn_hash_cap;                   /* power of two */
    size_t fn_hash_upto;                  /* entries covered by the hash */
    size_t nested_fn_base;
    size_t tramp_pool_parse_owner;          /* index plus one while parsing the owning body */
    /* Explicit identity for the next zero_cc_lower_ast call: the index in
     * c->syms.functions of the function whose body is about to be lowered.
     * When unset, the heuristic (most recently registered non-prototype)
     * is used. Needed because nested functions registered while PARSING
     * the enclosing body sit on top of the enclosing function in
     * c->syms.functions, so the heuristic would capture the nested one (losing
     * main's implicit-`return 0` init and mis-attributing diagnostics). */
    bool has_pending_lowering_fn;
    size_t pending_lowering_fn_idx;
    /* Set while re-parsing a nested function's body: the by-reference
     * capture flags of the ENCLOSING function. A nested function capturing
     * another nested function's by-ref capture POINTER PARAM (same name as
     * the mirror local that shadows it) must rename that param to a hidden
     * name, or the duplicate name resolves to the pointer and `x += 4`
     * lowers as pointer arithmetic (c-torture execute/20061220-1.c). */
    const bool *enc_byref_captures;
    size_t enc_capture_count;
    /* Phase 2: nested function trampoline tracking */
    size_t nested_trampoline_count;        /* Number of trampolines allocated */
    /* Global variable table & name hash (Sprint 77: migrated from file-scope globals) */
    ZeroCCGlobalVar *global_vars;
    size_t global_var_count;
    size_t global_var_capacity;
    size_t g_name_hash_cap;
    size_t *g_name_hash;
    uint32_t *g_name_hash_sig;
} ZeroCCSymbolState;

/* Sprint 395: token stream and source position, grouped out of ZeroCCCompiler. */
typedef struct ZeroCCLexState {
    ZeroCCToken *tokens;
    size_t token_count;
    size_t token_pos;
    uint32_t current_line;                 /* Current source line during lowering */
    uint16_t current_col;                  /* Current source column during lowering */
    const char *source_filename;           /* Source filename */
    const char *comp_dir;                  /* Current compilation directory */
} ZeroCCLexState;

typedef struct ZeroCCCompiler {
    /* State group lifetimes:
     *   [TU]   lives for the whole translation unit
     *   [DECL] reset per top-level/local declaration
     *   [FUNC] reset per function in zc_reset_func_state() (lowering/core.c)
     *   [EMIT] reset per function emission pass
     */
    ZeroCCLexState lex;                    /* [TU] token stream & source pos */
    struct ZcCheckedConst *checked_const; /* Scoped bounded initializer evaluation */
    ZeroCCExprState expr;                  /* [FUNC] expr-lowering channel */

    bool is_win64_abi;                     /* [TU] */
    bool x86_tramp_pool_aot;               /* [TU] opt-in for hosted non-LTO ELF */

    bool emit_seh;                         /* [TU] */
    ZeroCCPendingAttrs pend;               /* [DECL] attributes for next decl */

    ZeroCCLocalsState loc;                 /* [FUNC] local symbols & frame */
    int tu_index;                          /* [TU] multi-TU index (default 0) */
    size_t anon_struct_seq;                /* [TU] unique anon struct counter */
    ZeroCCType (*parse_struct_body)(struct ZeroCCCompiler *c, bool is_union);
    ZeroCCSymbolState syms;                /* [TU] globals, structs, fns */

    /* Register allocator state */
    RegAllocator regalloc;                 /* [FUNC] linear-scan allocator */
    ZeroCCIrState ir;                      /* [FUNC] IR arena, temps, labels, CFG */
    SemContext *sem_ctx;                   /* [TU] semantic context */

    /* Label resolution for jump patching */
    struct {
        const char *name;
        size_t offset;
        size_t patches[16];
        int patch_count;
    } labels[32];
    int label_count;

    /* User label text offsets for JIT data-reloc resolution (static &&label tables) */
    struct {
        size_t func_idx;
        uint16_t ir_label;
        size_t text_offset;
#define ZERO_CC_MAX_USER_LABEL_OFFSETS 4096
    } user_label_offsets[ZERO_CC_MAX_USER_LABEL_OFFSETS];
    size_t user_label_offset_count;

    /* Sprint 99: nonlocal goto absolute-jump relocations (AOT .o only):
     * an adrp/auipc at (text_patch_offset - 4) and an add/jalr at
     * text_patch_offset targeting a local label symbol at
     * text_target_offset (the ancestor's label position in .text). */
    struct {
        size_t text_patch_offset;    /* the add / jalr instruction */
        size_t text_target_offset;   /* label position in .text */
    } nl_goto_relocs[64];
    size_t nl_goto_reloc_count;

    ZeroCCTargetState tgt;                 /* [TU] target ISA & ABI */

    ZeroCCOutputState out;                 /* [TU] ELF/PE/Mach-O output */
    // Thread‑local (static alias) storage – per compiler instance
    struct {
        char name[128];
        int64_t value;
        ZeroCCType type;
    } thread_locals[64];
    size_t thread_local_count;
    /* TLS variable descriptors (declaration order) used by finalize to lay
     * out the .tdata/.tbss block and patch each global's data_offset. */
    ZeroCCTLSVar tls_vars[64];
    size_t tls_var_count;
    ZeroCCJitState jit;                   /* --run JIT settings (mode, argc, argv) */
    bool zerocc_rt_linked;                /* output link includes ZeroCC's runtime ABI */

    ZeroCCDiagState diag;                 /* error flag, messages and pragma state */

    /* Pragma pack alignment (0 = default) */
    int default_pack;
    /* #pragma pack events recorded by the tokenizer: from token index
     * pack_ev_tok[i] onward the pack value is pack_ev_val[i]. */
    size_t pack_ev_tok[256];
    int pack_ev_val[256];
    size_t pack_ev_n;

    ZeroCCOptionsState opts;               /* compile options: dump flags, section flags, -O, dialect, sanitizers, PGO */
    ZeroCCDwarfState dwarf;                /* DWARF debug info state (-g) */
    ZeroCCAsmState asm_st;                 /* assembly output and inline-asm state */




    /* binary128 literal patterns (x86-64 quad model): the parser
     * interns the correctly-rounded 128-bit pattern of each Q- or
     * f128/f64x-suffixed float literal (the lexer's double is not
     * precise enough); NODE_FLOAT.quad_idx indexes this array,
     * 1-based (0 = no pattern). Freed with the compiler. */
    uint64_t (*quad_consts)[2];
    size_t quad_const_count;
    size_t quad_const_cap;

    /* Translation-unit level AST arena for inlinable functions */
    void *tu_ast_arena;

    /* Lowering state - Task 61/62: Encapsulated per-compiler-instance state */
    LoweringState lowering;

    /* Label patcher state - Task 62: Unified label resolution */
    LabelPatcherState label_patcher;

    /* Machine-code emitter label resolution / patching context (Sprint 137, asm goto) */
    void *mc_label_state;

    /* Stable string pool (chunked): interned copies of identifiers, labels,
     * member names and string literals referenced by AST nodes. Chunks are
     * never realloc'd, so interned pointers stay valid across token-buffer
     * growth (which moves the ZeroCCToken.str_val buffers they copied from). */
    struct ZeroCCStrChunk *str_chunks;

    /* C23 constexpr: compile-time function evaluation parameter bindings.
     * Used during CTFE to substitute parameter references with argument
     * values. Reset between evaluations.
     *
     * Values are stored as parallel arrays (int64_t + double + kind) so
     * both integer and floating-point (and pointer, encoded as an integer
     * address) parameters are supported in constexpr function bodies.
     * ctfe_param_values_i/r/kind are fixed-size inline arrays (16 entries)
     * so they remain valid across parse_primary() returns - a stack array
     * in the caller would dangle once that function returns.
     *
     * Kind encoding: 0 = integer, 1 = float, 2 = complex, 3 = pointer. */
    const char **ctfe_param_names;
    int64_t ctfe_param_values_i[16];
    double ctfe_param_values_r[16];
    uint8_t ctfe_param_kinds[16];
    uint32_t ctfe_param_elem_sizes[16];
    uint8_t ctfe_param_elem_tags[16];
    size_t ctfe_param_count;

    /* C23 constexpr: local variable environment during CTFE evaluation.
     * Parallel arrays of name -> value.  Supports block scope via
     * ctfe_scope_stack (each entry records the local count at scope entry).
     * Locals shadow parameters (searched last).
     *
     * Kind encoding: 0 = integer, 1 = float, 2 = complex, 3 = pointer. */
    char **ctfe_local_names;
    int64_t *ctfe_local_values_i;
    double *ctfe_local_values_r;
    uint8_t *ctfe_local_kinds;
    uint32_t *ctfe_local_elem_sizes;
    uint8_t *ctfe_local_elem_tags;
    uint8_t **ctfe_local_bufs;
    size_t ctfe_local_count;
    size_t ctfe_local_cap;
    size_t ctfe_local_base;
    size_t *ctfe_scope_stack;
    size_t ctfe_scope_count;
    size_t ctfe_scope_cap;

    /* LTO (Link-Time Optimization, -flto) state */
    bool lto_mode;                        /* -flto enabled */
    int lto_phase;                        /* 0 = off, 1 = Phase 1 AST capture, 2 = Phase 2 lowering */
    void *lto_perm_arena;                 /* Active semantic perm Arena * during Phase 2 lowering */
    void *lto_kept_perm_arena;            /* Preserved perm Arena * owned by this TU for Phase 2 */
    void *lto_ctx;                        /* struct ZeroCCLTOContext * active during Phase 2 */
} ZeroCCCompiler;

/* Report (at most once per compilation) that the TU's text-relocation
 * table is full and a further reloc was dropped. A dropped reloc leaves an
 * unpatched immediate in the code image (silent miscompile / segfault), so
 * the drop must surface as a clean compile error instead of vanishing.
 * Callers keep their silent-drop guard so the rest of the TU still emits
 * and the user gets exactly one clear diagnostic. */
static inline void zc_reloc_capacity_note(ZeroCCCompiler *c, const char *kind,
                                          int limit) {
    if (c->out.reloc_overflow_reported) return;
    c->out.reloc_overflow_reported = 1;
    c->diag.had_error = 1;
    snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
             "too many %s in this translation unit (limit %d); "
             "split the file into smaller units", kind, limit);
}

static inline void zero_cc_reloc_overflow_note(ZeroCCCompiler *c) {
    zc_reloc_capacity_note(c, "relocations", ZERO_CC_MAX_RELOCS);
}

/* Every append to str_relocs / data_relocs asks here first. A full table is a
 * compile error: skipping the entry leaves the reference unpatched. */
static inline bool zc_str_reloc_room(ZeroCCCompiler *c) {
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) return true;
    zc_reloc_capacity_note(c, "string and constant references",
                           ZERO_CC_MAX_STR_RELOCS);
    return false;
}

static inline bool zc_data_reloc_room(ZeroCCCompiler *c) {
    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) return true;
    zc_reloc_capacity_note(c, "pointer initializers", ZERO_CC_MAX_DATA_RELOCS);
    return false;
}

/* Forward declaration for self-referential struct */
typedef struct ZeroCCStrChunk ZeroCCStrChunk;

/* Chunked stable string pool. AST nodes store pointers into these chunks
 * (zero-copy into the token buffer is unsafe: c->lex.tokens is realloc'd when
 * it outgrows its capacity, dangling every previously captured str_val). */
struct ZeroCCStrChunk {
    char *data;
    size_t len;
    size_t cap;
    struct ZeroCCStrChunk *next;
};

/* String pool functions (implemented in string_pool.c) */
extern const char *zero_cc_intern_string(ZeroCCCompiler *c, const char *s);
/* Length-aware intern for strings that may contain embedded NUL bytes
 * (string literals); copies exactly len content bytes + terminating NUL. */
extern const char *zero_cc_intern_string_len(ZeroCCCompiler *c, const char *s, size_t len);
extern void zero_cc_free_string_pool(ZeroCCCompiler *c);

/* Full teardown of a compiler instance (implemented in
 * core/compiler_free.c): frees tokens, locals/hash tables, struct member
 * arrays, IR arenas, the TU AST arena, the string pool, regalloc, the CFG
 * cache, and the code sections, then the struct itself. Call after you no
 * longer need the compiled code; `asm_out` is caller-owned and not closed.
 * (The compile API has no other destroy path — without this, every
 * multi-compile consumer leaks one IR arena per compile.) */
extern void zero_cc_compiler_free(ZeroCCCompiler *c);

extern int64_t decl_align_spec; /* alignment specifier from _Alignas */

static inline const TargetTraits *zc_target_traits(const ZeroCCCompiler *c) {
    if (!c) return zero_cc_get_target_traits(ISA_X86_64);
    if (c->tgt.isa_backend && c->tgt.isa_backend->traits) return c->tgt.isa_backend->traits;
    return zero_cc_get_target_traits(c->tgt.isa);
}

/* FP registers exist on this target and the request did not rule them out. */
static inline bool zc_hard_float(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->hard_float && !c->tgt.no_fpu;
}

/* AAPCS32 VFP variant: fixed (non-variadic) FP arguments and results use s/d
 * registers, variadic functions fall back to the core-register base PCS. The
 * sites that ask this have nothing to do under the soft-float base ABI. */
static inline bool zc_vfp_arg_abi(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->vfp_arg_bank;
}

/* AArch32 base AAPCS for a signature: FP values travel in core registers and
 * on the stack. Variadic functions use it always, soft float everywhere.
 * Other ISAs get `variadic` back unchanged. */
static inline bool zc_a32_base_pcs(const ZeroCCCompiler *c, bool variadic) {
    if (variadic) return true;
    if (!c || c->tgt.isa != ISA_AARCH32) return false;
    if (c->lowering.a32_pcs == 1) return true;
    if (c->lowering.a32_pcs == 2) return false;
    if (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        int pcs = c->syms.functions[c->lowering.current_func_idx].a32_pcs;
        if (pcs == 1) return true;
        if (pcs == 2) return false;
    }
    return c->tgt.no_fpu && c->tgt.soft_float_ok;
}

static inline bool zc_target_is_32bit(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->is_32bit;
}

/* `long` is 4 bytes on the ILP32 targets and on Windows x86-64 (LLP64:
 * 8-byte pointers, 4-byte long). Sites deciding the width/rank of `long`
 * ask this, not the pointer width; -mabi=ms on a Linux target keeps LP64. */
static inline bool zc_long_is_32(const ZeroCCCompiler *c) {
    return zc_target_is_32bit(c) || (c && c->tgt.is_windows);
}

/* Sprint 432: reject a 16-byte integer _Complex (_Complex long long) on the
 * 32-bit targets with a clear error (implemented in semantic/diagnostics.c).
 * Returns true when the type was rejected. */
extern bool zc_reject_complex_ll32(ZeroCCCompiler *c, const ZeroCCType *t);
extern bool zc_reject_complex_x86_f128(ZeroCCCompiler *c, const ZeroCCType *t);
extern bool zc_reject_wide_complex_op32(ZeroCCCompiler *c, bool elem_is_fp, size_t elem_size);

/* Sprint 444: AAPCS (32-bit Arm) maps long double to IEEE double: an 8-byte,
 * 8-aligned object that is the same type as double.  x86-64 keeps 16-byte
 * 80-bit extended; AArch64 (AAPCS64 Linux) and RISC-V use 16-byte IEEE
 * binary128. */
static inline bool zc_long_double_is_double(const ZeroCCCompiler *c) {
    return c && c->tgt.isa == ISA_AARCH32;
}

static inline bool zc_rv64_scalar_quad(const ZeroCCCompiler *c) {
    return c && c->tgt.isa == ISA_RISCV64 && c->tgt.hosted_linux;
}

static inline bool zc_rv32_scalar_quad(const ZeroCCCompiler *c) {
    return c && c->tgt.isa == ISA_RISCV32 && c->tgt.hosted_linux;
}

static inline bool zc_long_double_is_binary128(const ZeroCCCompiler *c) {
    return c && (c->tgt.isa == ISA_AARCH64 || zc_rv64_scalar_quad(c) || zc_rv32_scalar_quad(c));
}

static inline bool zc_rv_cx_quad_storage(const ZeroCCCompiler *c, size_t part_bytes) {
    return part_bytes == 16 && zc_long_double_is_binary128(c);
}

static inline bool zc_f128_active(const ZeroCCCompiler *c) {
    return c && (c->tgt.isa == ISA_X86_64 || zc_long_double_is_binary128(c));
}

static inline bool zc_zt_is_ext80(const ZeroCCCompiler *c, const ZeroCCType *t) {
    return c->opts.ext80_long_double && !c->is_win64_abi && t && !t->is_complex &&
           t->tag == TYPE_DOUBLE && t->is_long_double && !t->is_float128;
}

static inline bool zc_zt_is_quad(const ZeroCCCompiler *c, const ZeroCCType *t) {
    return t && !t->is_complex && t->tag == TYPE_DOUBLE && zc_f128_active(c) &&
           (t->is_float128 || (zc_long_double_is_binary128(c) && t->is_long_double));
}

/* Sprint 452: plain-char signedness is per-ABI (unsigned on
 * AAPCS/AAPCS64/RISC-V, signed on x86-64 SysV). */
static inline bool zc_plain_char_unsigned(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->plain_char_unsigned;
}
static inline ZeroCCType zero_cc_type_plain_char(const ZeroCCCompiler *c) {
    ZeroCCType t;
    memset(&t, 0, sizeof(t));
    t.tag = zc_plain_char_unsigned(c) ? TYPE_UINT8 : TYPE_INT8;
    t.size = 1;
    t.align = 1;
    t.is_plain_char = true;
    return t;
}

static inline int zc_target_ptr_size(const ZeroCCCompiler *c) {
    return (int)zc_target_traits(c)->ptr_size;
}

static inline int zc_target_slot_size(const ZeroCCCompiler *c) {
    return (int)zc_target_traits(c)->slot_size;
}

static inline bool zc_target_has_red_zone(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->has_red_zone;
}

static inline int zc_target_red_zone_bytes(const ZeroCCCompiler *c) {
    return (int)zc_target_traits(c)->red_zone_bytes;
}

static inline int zc_target_caller_arg_offset(const ZeroCCCompiler *c) {
    int base = (int)zc_target_traits(c)->caller_stack_arg_offset;
    if (c->lowering.current_func_idx >= c->syms.function_count ||
        !c->syms.functions[c->lowering.current_func_idx].is_variadic) return base;
    switch (c->tgt.isa) {
        case ISA_AARCH32: return base + ZC_A32_VA_SAVE;
        case ISA_RISCV32: return base + ZC_RV32_VA_SAVE;
        case ISA_RISCV64: return ZC_RV64_VA_ENTRY;
        default: return base;
    }
}

static inline bool zc_target_has_simd(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->has_simd;
}

static inline int zc_target_default_vec_width(const ZeroCCCompiler *c) {
    if (c && c->tgt.has_rvv && (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32)) return 4;
    if (c && c->tgt.has_sve && c->tgt.isa == ISA_AARCH64) return 16;
    if (c && c->tgt.has_avx512f && c->tgt.isa == ISA_X86_64) return 16;
    if (c && c->tgt.has_avx && c->tgt.isa == ISA_X86_64) return 8;
    return (int)zc_target_traits(c)->default_vec_width_f32;
}

static inline int zc_target_max_vec_bytes(const ZeroCCCompiler *c) {
    if (c && c->tgt.has_rvv && (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32)) return 16;
    if (c && c->tgt.has_sve && c->tgt.isa == ISA_AARCH64) return 64;
    if (c && c->tgt.has_avx512f && c->tgt.isa == ISA_X86_64) return 64;
    if (c && c->tgt.has_avx && c->tgt.isa == ISA_X86_64) return 32;
    return (int)zc_target_traits(c)->max_vec_bytes;
}

static inline int zc_target_ret_vec_hi(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->ret_vec_hi;
}

static inline int zc_target_ret_gpr_lo(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->ret_gpr_lo;
}

static inline int zc_target_ret_gpr_hi(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->ret_gpr_hi;
}

static inline uint8_t zc_target_dwarf_fp_reg(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->dwarf_fp_reg;
}

static inline int zc_target_word_size(const ZeroCCCompiler *c) {
    return (int)zc_target_traits(c)->word_size;
}

static inline int zc_target_stack_align(const ZeroCCCompiler *c) {
    return (int)zc_target_traits(c)->stack_align;
}

static inline int zc_target_sret_gpr(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->sret_gpr;
}

static inline bool zc_target_sret_consumes_arg0(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->sret_consumes_arg0;
}

static inline int zc_target_ret_struct_max_regs_size(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->ret_struct_max_regs_size;
}

static inline size_t zc_target_text_sym_reloc_field(const ZeroCCCompiler *c) {
    return (size_t)zc_target_traits(c)->text_sym_reloc_field;
}

static inline bool zc_target_complex_float_in_single_fp_reg(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->complex_float_in_single_fp_reg;
}

static inline bool zc_target_pass_large_struct_by_value_on_stack(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->pass_large_struct_by_value_on_stack;
}

static inline bool zc_target_struct_units_split_fp(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->struct_units_split_fp;
}

static inline bool zc_target_has_sysv_va_list(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->has_sysv_va_list;
}

static inline VAListLayout zc_target_va_layout(const ZeroCCCompiler *c) {
    return zc_target_traits(c)->va_layout;
}

static inline int zc_target_max_promoted_int_params(const ZeroCCCompiler *c) {
    return (int)zc_target_traits(c)->max_promoted_int_params;
}

#endif /* ZERO_CC_TYPES_SYMBOLS_H */
