#ifndef ZERO_CC_TYPES_TYPE_SYSTEM_H
#define ZERO_CC_TYPES_TYPE_SYSTEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

/* A GNU `__label__` name and the function-unique name it stands for. */
typedef struct ZeroCCLocalLabel { const char *name, *unique; } ZeroCCLocalLabel;

typedef enum {
    TYPE_VOID,
    TYPE_BOOL,
    TYPE_INT8,
    TYPE_UINT8,
    TYPE_INT16,
    TYPE_UINT16,
    TYPE_INT32,
    TYPE_UINT32,
    TYPE_INT64,
    TYPE_UINT64,
    TYPE_INT128,    /* GNU __int128: 16-byte signed integer */
    TYPE_UINT128,   /* GNU unsigned __int128 / __uint128_t */
    TYPE_FLOAT,
    TYPE_DOUBLE,
    TYPE_NULLPTR,
    TYPE_PTR,
    TYPE_ARRAY,
    TYPE_STRUCT,
    TYPE_UNION,
    TYPE_ENUM,
    /* Reserved range for JIT intrinsics & SIMD vector types */
    TYPE_USER_0,
    TYPE_USER_1,
    TYPE_USER_2,
    TYPE_USER_3
} ZeroTypeTag;

struct ZeroCCType;
typedef struct ZeroCCStructMember {
    char name[128];
    ZeroTypeTag tag;
    size_t size;
    size_t offset;
    size_t align;
    struct ZeroCCType *base;
    bool is_flexible;  /* True for flexible array member (FAM) */
    bool is_bitfield;  /* True for bit-field member (: width) */
    uint8_t bit_offset;/* Bit offset within storage unit (0..63) */
    uint8_t bit_width; /* Bit-field width in bits (1..64) */
    bool is_signed;    /* Signed vs unsigned bit-field */
    bool is_plain_char; /* Member declared plain `char` (distinct from signed/unsigned char) */
    bool long_rank;     /* see ZeroCCType.long_rank */
    bool is_const;
    bool is_volatile;
    bool is_atomic;    /* atomic member object (or atomic pointer) */
    bool is_atomic_pointee; /* `_Atomic T *p`: pointee is atomic (Sprint 569) */
    bool is_restrict;  /* `T *restrict p` (Sprint 569) */
    bool is_complex;   /* C99 6.2.5: _Complex T member (base = element type) */
    bool is_long_double; /* C99 6.2.5: long double member (16B, value in low 8B) */
    bool is_float128;   /* GNU __float128 member (16B, value in low 8B as double) */
    bool is_half;       /* _Float16 member (2B binary16 bits) */
    bool is_bf16;       /* __bf16 member (2B bfloat16 bits) */
    bool is_decimal;    /* Existing classification marker, including array members. */
    uint8_t dec_width;  /* 0 on wrappers, 32/64/128 on scalar members. */
    bool is_float32;    /* _Float32 member: float object, distinct varargs convention */
    bool is_func_ptr;  /* Member is `T (*name)(args)` - base holds the RETURN
                        * type; the TypeInfo field must be pointer→function. */
    /* GNU variably-modified struct member (`char b[argc];` inside a
     * block-scope struct): the array dimension is a runtime expression.
     * Compile-time layout uses a 2-element placeholder (GCC's rule) so
     * later members get stable static offsets; the RUNTIME object size
     * re-lays the struct out with the real dimension (see
     * zc_vla_struct_size_ast in parser/vla_struct.h). */
    bool is_vla;
    size_t vla_dim;          /* arena ASTRef of the dimension expr (0 = none) */
    size_t vla_elem_size;    /* element size times the constant dims */
    /* GNU `__attribute__((scalar_storage_order("big-endian")))`:
     * bit-fields in this struct's allocation units are assigned from the
     * MSB and the unit's bytes are stored big-endian.  bit_offset is
     * remapped (value-domain, from the unit LSB) and sso_unit is the unit
     * size in bytes for the storage byte-swap. */
    bool sso_be;
    uint8_t sso_unit;
    /* Anonymous struct/union members are flattened into the parent. On the
     * first member of such a group, anon_lens[0..anon_depth-1] records the
     * member counts of nested anonymous groups (innermost at 0, outermost at
     * anon_depth - 1) and anon_union_mask bit k marks whether group k is a
     * union: a braced initializer at that member initializes the outermost
     * unentered group (C11 6.7.9). */
#define ZERO_CC_MAX_ANON_DEPTH 8
    uint8_t anon_depth;
    uint8_t anon_union_mask;
    uint16_t anon_lens[ZERO_CC_MAX_ANON_DEPTH];
} ZeroCCStructMember;

typedef struct ZeroCCType {
    ZeroTypeTag tag;
    char struct_name[128];
    size_t size;
    size_t align;
    struct ZeroCCType *base;              /* For PTR and ARRAY */
    size_t array_len;                     /* For ARRAY */
    /* VLA typedef dimension (C99 6.7.8: `typedef T name[expr];` with a
     * non-constant expr): arena index of the dimension AST expression,
     * 0 (AST_NULL) when not a VLA.  `size` then holds the STATIC factor
     * (element size times the product of the constant dims), so
     * `sizeof name` = vla_dim * size, evaluated at runtime. */
    size_t vla_dim;
    /* Sprint 1440: TU-arena ASTRef of the same captured bound (an ident
     * naming the hidden capture local), for consumers that build
     * TU-arena dimension expressions (VLA struct member capture clones
     * from the TU arena). 0 when the bound has no TU-arena form. */
    size_t vla_dim_tu;
    ZeroCCStructMember *members;     /* For STRUCT/UNION (heap; NULL when none) */
    size_t members_cap;              /* capacity of the heap members array */
    bool is_atomic;                       /* For _Atomic */
    bool is_bitfield;                     /* Sprint 981: walker marker for a bit-field member access (sizeof/_Alignof reject it) */
    uint8_t promote_width;                /* that member's width, for the integer promotions */
    bool is_const;
    bool is_volatile;
    bool is_restrict;
    bool is_vla;
    /* True for a struct/union that contains one or more VLA members
     * (GNU extension). `size` is the STATIC placeholder layout (VLA
     * members contribute 2 elements); the runtime object size is
     * dim-dependent (zc_vla_struct_size_ast). Locals are allocated via
     * OP_VLA_ALLOC, by-value parameters travel as (hidden pointer,
     * total size) GPR pairs. */
    bool is_vla_struct;
    bool is_func_ptr;
    /* C99 long double: 16-byte object (x86-64 SysV) but lowered with the
     * 64-bit double value model. */
    bool is_long_double;
    /* GNU __float128: 16-byte object (16-byte aligned), lowered with the
     * 64-bit double value model (value in low 8 bytes; quad precision is
     * NOT implemented - same model as long double). */
    bool is_float128;
    /* _Float16: 2-byte object (TYPE_UINT16 tag) carrying IEEE binary16 bits. */
    bool is_half;
    /* __bf16: 2-byte object (TYPE_UINT16 tag) carrying bfloat16 bits
     * (1 sign / 8 exponent / 7 mantissa - the top half of a float). */
    bool is_bf16;
    /* _Float32: a TYPE_FLOAT object whose spelling matters only for
     * variadic calls - C23 does not default-promote _Float32 to double
     * (gcc passes it unpromoted, like _Float16), while plain float is
     * promoted. The flag is a calling-convention hint, not a distinct
     * type for compatibility checks. */
    bool is_float32;
    /* C23 _Decimal32/64/128: a TYPE_FLOAT (4B) or TYPE_DOUBLE (8/16B)
     * object carrying IEEE 754 BID bit patterns. All operations lower
     * to libgcc __bid_* helper calls (zero_rt/core/soft_decimal.c);
     * dec_width identifies the scalar independently of layout. Pointer
     * and array types refer to the scalar through base. */
    bool is_decimal; /* Existing classification marker. */
    uint8_t dec_width; /* 0 for nondecimal, otherwise 32/64/128. */
    /* C99 6.2.5: _Complex T - a two-part object of element type
     * `*base` (re-tagged), size 2 * element.  Lowering intercepts
     * arithmetic/comparisons and the __real__/__imag__ operators. */
    bool is_complex;
    /* C23 static/constexpr compound literal storage flags (Sprint 245). */
    bool is_static;
    bool is_constexpr;
    /* Function type marker: the type denotes a function, not an object
     * (e.g. the alias in `typedef int f(void);`).  Applying a pointer
     * declarator on top of it yields a function pointer (is_func_ptr).
     * A function suffix applied to a base type sets this flag; a pointer
     * chunk then converts it. */
    bool is_func;
    bool is_fixed_enum; /* C23 fixed underlying type specified */
    bool enum_unsigned; /* Fixed underlying type is unsigned (or _Bool) */
    bool is_packed_enum; /* width came from the values, not a `: type` */
    /* Plain `char` (C99 6.2.5): a distinct type from signed/unsigned char
     * whose signedness is the target ABI's (tag carries it: TYPE_INT8 on
     * x86-64, TYPE_UINT8 on ARM/RISC-V). The flag preserves distinctness
     * for _Generic / type compatibility. */
    bool is_plain_char;
    /* The same-width integer type that is not the default for this tag:
     * `long` on ILP32 (TYPE_INT32/UINT32), `long long` on LP64
     * (TYPE_INT64/UINT64). Distinct type in _Generic / compatibility. */
    bool long_rank;
    uint8_t anon_entered; /* Number of outermost anonymous groups at members[0] already entered */

    /* Declared prototype of a function (type) / function pointer (type
     * held in the pointer's `base`): the pointee's parameter types, so
     * the ZeroCCType -> TypeInfo conversion can rebuild the full
     * signature.  `fn_params == NULL` means "no prototype" (`()`, K&R,
     * implicit declaration): callers must not convert arguments against
     * declared parameter types.  Heap-allocated (malloc; lifetime of the
     * compiler process, like the type pool). */
    const struct ZeroCCType *fn_params;
    size_t fn_param_count;
    bool fn_has_prototype;
    bool fn_is_variadic;
    bool fn_is_ms_abi;
    int fn_a32_pcs; /* 0 default, 1 aapcs, 2 aapcs-vfp */

    size_t member_count;
} ZeroCCType;

/* Grow the (heap) member table of a struct/union type on demand (M3: the
 * fixed 64-member array silently dropped members beyond the cap). The array
 * is only mutated while the struct body is being parsed, before the type is
 * registered/shared, so all copies of a ZeroCCType may share it read-only. */
static inline bool zero_cc_type_reserve_members(ZeroCCType *t, size_t need) {
    if (need <= t->members_cap) return true;
    size_t old_cap = t->members_cap;
    size_t cap = old_cap ? old_cap : 8;
    while (cap < need) cap *= 2;
    ZeroCCStructMember *nm = (ZeroCCStructMember *)realloc(t->members, cap * sizeof(*nm));
    if (!nm) return false;
    /* Newly grown capacity must be zeroed: member write sites set fields
     * individually and rely on the rest (e.g. .base for scalars) being 0 -
     * the same invariant the old inline (zero-initialized) array provided. */
    if (cap > old_cap) memset(nm + old_cap, 0, (cap - old_cap) * sizeof(*nm));
    t->members = nm;
    t->members_cap = cap;
    return true;
}

/* Type Definitions & Struct Registry */
typedef struct {
    char alias[128];
    ZeroCCType type;
} ZeroCCTypedef;

typedef struct {
    char name[128];
    ZeroCCType type;
} ZeroCCStructDef;

typedef struct {
    char name[128];
    ZeroCCType type;
} ZeroCCEnumDef;

typedef struct {
    char name[128];
    char enum_tag[128]; /* owning enum tag for DWARF scoping (Sprint 569) */
    int64_t value;
} ZeroCCEnumConst;

/* Snapshot of parameter or local variable for DWARF debug info */
typedef struct ZeroCCDwarfVar {
    char name[128];
    ZeroCCType type;
    int32_t stack_offset;
    int32_t vla_slot_off; /* VLA runtime-size slot (Sprint 569 DWARF bound) */
    bool is_param;
    bool is_static_local;
    size_t static_data_offset;
    uint32_t line;
    uint16_t col;
} ZeroCCDwarfVar;

/* Line number entry for DWARF .debug_line */
typedef struct ZeroCCDwarfLineEntry {
    size_t text_offset;
    uint32_t line;
    uint16_t col;
    bool is_stmt;
    bool is_prologue_end;
} ZeroCCDwarfLineEntry;

/* Array levels of a variably modified element type that can be indexed. */
#define ZC_VM_LEVELS 4
/* `sizeof` of a row `depth` subscripts down is NODE_VLA_SLOT with
 * int_val = -(sym + (depth - 1) * ZC_VM_SYM_SPAN) - 2. */
#define ZC_VM_SYM_SPAN (1 << 20)

/* Local Symbol Representation */
typedef struct {
    char name[128];
    ZeroCCType type;
    int32_t stack_offset;                 /* Offset from RBP */
    uint32_t line;                        /* Source line */
    uint16_t col;                         /* Source column */
    /* Runtime VLA dimension/object-size slot (C99 6.7.6.2): 8-byte frame
     * slot holding the VLA's runtime size, reserved for VLA params
     * (dim value evaluated at entry) and VLA locals (allocation size
     * written at declaration). NODE_VLA_SLOT loads it for runtime
     * `sizeof` on VLA types. 0 = no slot. */
    int32_t vla_slot_off;
    /* Variably modified objects: the runtime dimensions of the element type.
     * Entry i is the frame slot holding the dimension of the i-th array level
     * of type.base, saved where the object is declared; 0 for a constant
     * level. */
    int32_t vm_dim_off[ZC_VM_LEVELS];
    bool is_param;
    int param_reg_idx;
    bool is_vla;
    /* True when the object is a struct/union with VLA members (local or
     * by-value parameter): the frame slot holds the OBJECT POINTER (the
     * storage is runtime-allocated below RSP, or lives in the caller's
     * frame for parameters), not an inline copy - address materialization
     * loads the pointer instead of LEA-ing the slot. */
    bool is_vla_struct;
    bool is_atomic;
    bool is_const;
    bool is_volatile;
    bool is_restrict;
    bool is_promoted;                     /* Parameter promoted to register (frameless leaf) */
    int promoted_vreg;                    /* Virtual register holding promoted parameter */
    /* Static local (Sprint 37): block-scoped declaration with static
     * storage duration. The object lives in the data section
     * (registered in the global table under static_global_name) and the
     * stack slot is a per-call mirror: the prologue copies
     * data -> slot, the epilogue (shared by all return paths) copies
     * slot -> data, so every access site stays frame-relative. */
    bool is_static_local;
    size_t static_data_offset;            /* Offset in data_section */
    char static_global_name[128];         /* Mangled name in the global table */
    /* Sprint 72: the object's ADDRESS is materialized in this function
     * (address-of, array decay, or a member/pointer escape). A mirror slot
     * is then unsound - the escaped pointer must be the stable data-section
     * object, and every access (value AND address) must target it, so the
     * prologue/epilogue mirror is skipped and accesses go to the data
     * section directly. Set by a pre-scan before lowering (see
     * zero_cc_prescan_static_addr_taken in lowering/core.c). */
    bool static_addr_taken;
    bool addr_taken;                      /* Local variable address is taken in function body */
    /* SROA (Sprint 231): Scalar Replacement of Aggregates for non-escaping structs */
    bool is_sroa;
    int32_t sroa_offsets[16];
    bool has_bare_use;
    bool is_extern;                       /* Block-scope extern declaration */
    /* C11 6.2.1: the block scope of this declaration has ended during
     * lowering (its enclosing NODE_BLOCK finished). The flat latest-wins
     * local table cannot express "out of scope" with the single numeric
     * loc.lookup_bound - a shadowed name declared in a nested block
     * would otherwise be selected by outer-scope references before or
     * after the block. zero_cc_find_local skips scope-ended symbols. */
    bool scope_ended;
    /* Phase 3b: by-reference capture pointer parameter of a nested
     * function. The symbol's type is the POINTER to the enclosing
     * storage; the body's semantic scope registers the capture name with
     * the POINTEE type, and every body access (load/store/address) is
     * routed through this slot's pointer value (zc_sym_load/store/addr)
     * instead of treating the slot as the storage itself. A mirror local
     * would break aliasing: the caller may hand &capture to the nested
     * function as a user argument, which must alias the body's `i`.
     * When a deeper nested function captures this parameter itself, the
     * call site passes the pointer VALUE (the storage pointer), keeping
     * the indirection depth at one level. */
    bool is_capture_mirror;
    /* Sprint 99: GNU `__label__ x;` - x is a local of type int (label
     * value type, held as int64). Its value is the ADDRESS of the label
     * named x in the current function (materialized at declaration, like
     * &&x), so computed gotos through x work. `goto x;` where x is a
     * __label__ variable jumps to the label named x (which may be in an
     * ANCESTOR function - nonlocal goto). */
    bool is_label_value;
    /* GNU asm label: `register int b asm ("eax");` / `static int x asm ("y");`
     * - the declared symbol/register name.  Recorded for diagnostics and
     * future register pinning; storage is the normal frame/data object. */
    char asm_name[64];
    /* Target function name if function pointer symbol has known target (Sprint 225 Devirtualization) */
    char fn_target_name[128];
    /* C23 `constexpr` object: usable in other constexpr initializers. */
    bool is_constexpr_obj;
} ZeroCCSym;

/* Maximum parameters supported in a parsed function prototype/definition.
 * Conforms to C99/C11 translation limit (section 5.2.4.1 requires at least 127).
 * Parameters are stored as arena-allocated slices on ZeroCCFunction, so
 * unused capacity consumes zero memory. */
#define ZERO_CC_MAX_PARAMS 256

/* Function Definition Record */
/* Machine-emitted Win64 entry effects; offsets are instruction ends. */
typedef struct {
    size_t start, length, push_rbp_end, allocate_end, frame_end;
    uint32_t allocation;      /* fixed bytes represented in UNWIND_INFO */
    uint32_t body_allocation; /* probed below the RBP-anchored fixed part */
    uint8_t frame_offset;
    uint8_t save_count;
    uint8_t xmm_count;
    bool recorded;
    struct { size_t code_end; uint32_t stack_offset; uint8_t reg; } saves[7], xmm_saves[10];
} ZeroCCSehPrologue;

/* ELF symbol visibility (Joint 6.1, Sprint 1505). Numeric values match
 * ElfSymbolVisibility (STV_DEFAULT=0, STV_INTERNAL=1, STV_HIDDEN=2,
 * STV_PROTECTED=3) across frontend, ZIR, ELF writer, and text asm. */
typedef enum {
    ZC_SYM_VIS_DEFAULT   = 0,
    ZC_SYM_VIS_INTERNAL  = 1,
    ZC_SYM_VIS_HIDDEN    = 2,
    ZC_SYM_VIS_PROTECTED = 3
} ZcSymVisibility;

typedef struct ZeroCCFunction {
    char name[128];
    size_t text_offset;                   /* Byte offset in text_section */
    ZeroCCType return_type;
    size_t param_count;
    const char **param_names;             /* Arena-allocated array of param name strings */
    ZeroCCType *param_types;              /* Arena-allocated array of param types */
    bool returns_struct;
    size_t ret_struct_sz;
    int32_t sret_stack_offset;              /* Stack offset (positive, below rbp) for hidden sret ptr */
    char nested_sym_name[128];              /* Unique AOT symbol name for nested fns (they can share source names in different enclosing fns) */
    char asm_name[64];                      /* GNU `__asm("sym")` / `__attribute__((asm("sym")))` label on the declarator: the symbol emitted for the definition and targeted by calls (empty = plain name) */
    bool is_variadic;
    bool noreturn;
    bool is_prototype;                    /* True for external prototypes (no body) */
    bool has_prototype;                   /* True when the declaration has a parameter
                                            * type list (incl. explicit (void)); empty-paren
                                            * () declarations are not prototypes (C99 6.7.5). */
    bool is_external;                     /* True for extern declarations */
    bool is_object;                       /* Extern OBJECT (variable) declaration
                                           * registered in the function table
                                           * (`extern int j;`): return_type holds
                                           * the variable type, and the global
                                           * scope must see it as a variable, not
                                           * a function. */
    bool is_inline;                       /* True for inline declarations (C99) */
    bool is_constexpr;                    /* C23 constexpr: function can be evaluated at compile time */
    bool is_static;                       /* True for static functions (internal linkage) */
    bool is_nested;                       /* True for GNU nested functions defined inside a block (Phase 1 trampolines) */
    size_t align;                         /* __attribute__((aligned(N))) on prototype/definition (0 = default) */
    bool can_inline;                      /* Eligible for small function inlining */
    bool is_interrupt;                    /* Embedded ISR: __attribute__((interrupt)) */
    bool is_constructor;                  /* GNU startup function (Sprint 1474) */
    int constructor_priority;             /* -1 = unprioritized, else 0..65535 */
    bool is_destructor;                   /* GNU teardown function */
    int destructor_priority;              /* -1 = unprioritized, else 0..65535 */
    int interrupt_mode;                   /* 0 = default (machine/IRQ), 1 = FIQ, 2 = user, 3 = supervisor */
    bool is_ms_abi;                       /* Microsoft x64 calling convention (__attribute__((ms_abi))) */
    int a32_pcs;                          /* AArch32 pcs: 0 default, 1 aapcs, 2 aapcs-vfp */
    bool is_dllimport;                    /* Windows PE/COFF __declspec(dllimport) */
    bool is_dllexport;                    /* Windows PE/COFF __declspec(dllexport) */
    uint32_t inline_body;                 /* ASTRef root of function body in compiler's tu_ast_arena */
    void *ast_arena;                      /* Pointer to ZeroCCASTArena owning inline_body */
    uint32_t *param_dim_exprs;    /* C99 6.7.6.2: VLA parameter dimension expressions (ASTRef),
                                     one slot per param (0 = none); evaluated in param
                                     order at function entry. */
    void *param_dim_arena;        /* ZeroCCASTArena* owning the param_dim_exprs nodes */
    /* Nested function body token range (Phase 1): the body tokens are saved
     * at parse time so the body can be re-parsed and compiled after the
     * enclosing function is lowered. */
    size_t nested_body_start;
    size_t nested_body_end;

    /* C23 constexpr: body token range for compile-time function evaluation.
     * [constexpr_body_start, constexpr_body_end) spans the function body
     * tokens (including the braces). Set when pend.constexpr_fn is true
     * and the function has a body. */
    size_t constexpr_body_start;
    size_t constexpr_body_end;

    /* Phase 2: closure capture via hidden value parameters.
     * Captured variables are passed as additional leading parameters to the
     * nested function, avoiding stack-slot issues with register-allocated
     * enclosing variables. */
    size_t nested_enclosing_fn_idx;         /* Index of enclosing function in c->syms.functions, or (size_t)-1 */
    size_t nested_captured_count;           /* Number of captured variables (leading hidden params) */
    size_t *nested_captured_indices;        /* Arena-allocated array: indices into enclosing_local_snapshot */
    ZeroCCSym *enclosing_local_snapshot;    /* Copy of enclosing function's locals for type lookup */
    size_t enclosing_local_count;           /* Number of locals in the snapshot */
    struct ZeroCCLocalLabel *enclosing_labels;  /* `__label__` aliases at the definition */
    int enclosing_label_count;
    /* Phase 3a: by-reference capture. A capture is by-reference when its
     * pointee is a scalar of size <= 8 (int/pointer/float/double/...): the
     * hidden param is then a POINTER to the enclosing slot and the nested
     * function mirrors the pointee into a same-named local (mirror-in at
     * entry, mirror-out at exit), so writes are visible to the enclosing
     * function (GNU semantics share the stack object). Larger/aggregate
     * captures stay Phase 2 by-value (reads work, writes don't). */
    bool *nested_capture_byref;             /* Per capture: true = pointer param + mirror */
    ZeroCCType *nested_capture_types;       /* Per capture: the original (pointee) type */
    /* Phase 3b: trampoline for INDIRECT calls (taking the address of a
     * capturing nested function). The mangled function's ABI has the hidden
     * capture parameters, so `fp = f2` must point at a small stub
     * (tramp_stub_name, registered as its own ZeroCCFunction and emitted
     * right after the nested fn) that loads the captures from a static
     * context object (tramp_ctx_name, 32 bytes per capture - by-reference
     * = pointer word, by-value = value) and dispatches to the real fn.
     * Address-taking lowers to: build ctx, then MOV_GLOBAL(stub). */
    char tramp_stub_name[128];              /* "" when no trampoline (no captures) */
    char tramp_ctx_name[128];
    size_t tramp_ctx_size;
    int tramp_stub_fn_idx;                  /* c->syms.functions index of the stub, -1 = none */
    bool is_tramp_stub;                      /* this entry IS a trampoline stub (no AST body) */
    size_t tramp_pool_owner;                 /* lexical owner index plus one, or zero */
    int32_t tramp_pool_ctx_off, tramp_pool_cookie_off;
    bool has_variadic_chain;                /* ILP32 static chain, outside public arguments */
    bool ms_abi_captures;                   /* declared ms_abi, but its captures use the SysV order */
    int32_t variadic_chain_off;             /* saved incoming static chain */
    int32_t variadic_gp_save_off;           /* register-save base (RV64: local initial cursor slot) */
    bool has_tramp_pool_children;


    /* Sprint 99: nonlocal goto (goto to a label in an ANCESTOR function).
     * The nested function's body may contain `goto X;` where X is a label
     * (or __label__ variable) of an enclosing function. At the jump point
     * the dynamic stack chain is N over A over ... over main - jumping
     * straight to A's label would strand N's frame. GNU C restores the
     * target frame's (rbp, rsp) at the jump. The nested function carries
     * one hidden (rbp, rsp) PAIR parameter per ancestor scope (outermost
     * first, after the capture params): the call site / ctx writer pass
     * the pair for the immediate enclosing scope (LEA 0 / LEA -frame) and
     * forward the remaining pairs from its own slots; the jump restores
     * the pair for the label's scope and transfers control. */
    int goto_pair_count;                     /* # ancestor scopes with a pair param, 0 = none */
    /* User label registry: names + (post-lowering) IR label indices, so a
     * later-compiled nested function can resolve `goto name` against an
     * already-compiled ancestor. */
    char *nl_labels[32];
    uint16_t nl_label_ir[32];
    int nl_label_count;
    /* GNU __attribute__((section("name"))): named ELF section for AOT -c
     * function code (Sprint 108).  Empty = default .text.  The code stays in
     * text_section (JIT-safe); at -c emission a copy is emitted in the named
     * PROGBITS|EXECINSTR section and the symbol is placed there at
     * named_text_sec_off.  The .text copy is left in place (dead). */
    char section[64];
    size_t named_text_sec_off;
    size_t text_alignment;                   /* Required by inline text alignment */
    /* GNU __attribute__((weak)): emit the symbol with STB_WEAK binding so a
     * strong definition in another TU wins at link time (Unity setup stubs). */
    int is_weak;
    uint8_t visibility;                      /* ZcSymVisibility (ELF STV_*) */
    bool visibility_explicit;                /* true when set via __attribute__((visibility(...))) */
    char alias_target[128]; /* GNU alias("tgt"): symbol synonym (1486) */

    /* DWARF debug information */
    uint32_t line;                           /* Declaration line */
    uint16_t col;                            /* Declaration column */
    size_t text_size;                        /* Machine code size in bytes */
    ZeroCCDwarfVar *dwarf_vars;              /* Parameter and local variable snapshot */
    size_t dwarf_var_count;                  /* Count of dwarf_vars */

    /* LTO (Link-Time Optimization, -flto) state */
    uint32_t lto_body;                       /* Cloned ASTRef root in fn->ast_arena */
    void *perm_arena;                        /* Semantic perm Arena * for TypeInfo resolution */
    ZeroCCSym *lto_locals;                   /* Captured locals snapshot from Phase 1 */
    size_t lto_local_count;                  /* Count of lto_locals */
    int32_t lto_stack_frame;                 /* Saved c->loc.stack_frame */
    int32_t lto_canary_offset;               /* Saved c->loc.canary_offset */
    int owner_tu;                            /* Owning translation unit index */
    bool lto_defer;                          /* Phase 1: lowering deferred to LTO Phase 2 */
    bool lto_lowered;                        /* Phase 2: already lowered & emitted */
    bool lto_eliminated;                     /* Eliminated as dead code by LTO */
    bool lto_can_cross_inline;               /* Eligible for cross-TU inlining */
    bool lto_is_const_ret;                   /* Pure constant return value proven by LTO */
    int64_t lto_const_ret_val;               /* Proven constant return value */
    bool lto_param_is_const[16];             /* IPCP: param i constant across all call sites */
    bool lto_param_const_unsat[16];          /* IPCP: param i had non-const or differing args */
    int64_t lto_param_const_val[16];         /* IPCP: constant value for param i */

    /* Sprint 217: Function Cloning & IPCP Specialization */
    bool is_clone;                           /* Specialized clone of another function */
    size_t clone_orig_fn_idx;                /* Index of original function in c->syms.functions */
    int call_count;                          /* Direct call site count */
    bool is_addr_taken;                      /* Function address was taken */
    bool has_specialized_clones;             /* Original function has spawned specialized clones */
    bool has_static_label_addr;              /* Static data holds &&label of this body: never clone */

    /* Sprint 274: Windows PE/COFF SEH & Unwind Tables */
    ZeroCCSehPrologue seh;
} ZeroCCFunction;

/* GNU __asm("sym") label / nested-function mangled name: calls and definition emission
 * must target this symbol instead of plain fn->name. */
static inline const char *zero_cc_fn_emit_symbol(const ZeroCCFunction *fn) {
    if (fn->asm_name[0]) return fn->asm_name;
    if (fn->is_nested && fn->nested_sym_name[0]) return fn->nested_sym_name;
    return fn->name;
}

/* Relocation Record */
typedef struct {
    size_t text_patch_offset;
    char target_symbol[128];
    bool is_call;
    bool is_abs_call;  /* JIT: external call emitted as `mov r11, imm64; call *r11` (far target, no PLT); patch the 8-byte imm64 with the absolute address */
    bool is_tls;        /* TLS access: AOT emits R_X86_64_TPOFF64 */
    uint8_t addr_mat_kind; /* ZcAddrMatClass for OP_MOV_GLOBAL (Joint 10 Stage 1) */
    size_t data_offset;  /* For data references (global variables) */
} ZeroCCReloc;

typedef struct {
    size_t text_patch_offset;
    size_t rodata_offset;
    int dst_reg;  /* Destination register for FP immediate loads */
    uint8_t addr_mat_kind; /* ZcAddrMatClass (Joint 10.5 AArch32 PIC pool) */
} ZeroCCStringReloc;

/* Relocation for a pointer in .data that must be patched to address either
 * a byte range in .rodata (e.g. `const char *g = "abc";`) or another global
 * variable's storage (e.g. `int *p = &x;`). The 8 bytes at data_patch_offset
 * (within .data) receive the final absolute address.
 *   target_kind 0: .rodata + rodata_offset
 *   target_kind 1: .data + target_data_offset (global_vars[target_global_idx])
 *   target_kind 2: an object defined in ANOTHER translation unit, referenced
 *                  by name (target_extern_name). AOT: emitted as a .rela..
 *                  data relocation against the UND symbol; JIT: resolved
 *                  against the merged global-registry at patch time.
 *   target_kind 3: a function symbol by name (target_extern_name).
 *   target_kind 4: an absolute offset within this TU's .data (address of an
 *                  in-TU static local). Raw AOT and JIT use target_data_offset
 *                  as the absolute offset within .data. Text AOT uses the
 *                  static-local symbol (target_extern_name) and its own
 *                  byte addend (rodata_offset) so a moved slot still resolves.
 *   target_kind 5: code label target (address of a label within a function;
 *                  target_global_idx = func_idx, target_data_offset = ir_label,
 *                  target_extern_name = label name / assembly label). */
typedef struct {
    size_t data_patch_offset;
    int    target_kind;
    size_t rodata_offset;
    size_t target_data_offset;
    int    target_global_idx;
    char   target_extern_name[128];
} ZeroCCDataReloc;

/* C standard dialect (-std=).  ZeroCC's permissive unified dialect accepts
 * syntax from all standards; the dialect only *enables* (C23 keywords,
 * correct __STDC_VERSION__) and never *rejects* (gnu89/C89 leniency wins). */
typedef enum {
    ZC_STD_C99,     /* -std=c99      -> __STDC_VERSION__ 199901L */
    ZC_STD_GNU99,   /* -std=gnu99    -> 199901L + GNU extensions */
    ZC_STD_C11,     /* -std=c11      -> __STDC_VERSION__ 201112L */
    ZC_STD_GNU11,   /* -std=gnu11    -> 201112L + GNU extensions (default) */
    ZC_STD_C17,     /* alias of c11    -> 201112L */
    ZC_STD_GNU17,   /* alias of gnu11  -> 201112L + GNU extensions */
    ZC_STD_C23,     /* -std=c23      -> __STDC_VERSION__ 202311L + C23 keywords */
    ZC_STD_GNU23,   /* -std=gnu23    -> 202311L + GNU extensions */
} ZeroCCStdDialect;


#endif /* ZERO_CC_TYPES_TYPE_SYSTEM_H */
