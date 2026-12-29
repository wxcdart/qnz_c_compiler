#ifndef ZERO_CC_PARSER_H
#define ZERO_CC_PARSER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef struct ZeroCCCompiler ZeroCCCompiler;
typedef struct SemContext SemContext;

#ifdef __cplusplus
extern "C" {
#endif

/* 32-bit thin pointer into the AST Arena */
typedef uint32_t ASTRef;
#define AST_NULL 0

/* AST Node Types */
typedef enum {
    NODE_NONE = 0,
    /* Literals & Primary */
    NODE_INT,
    NODE_FLOAT,
    NODE_STRING,
    NODE_IDENT,
    NODE_NULLPTR,
    NODE_BOOL,
    /* Operators */
    NODE_UNOP,        /* op in aux.op, left = operand */
    NODE_BINOP,       /* op in aux.op, left = lhs, right = rhs */
    NODE_ASSIGN,      /* op in aux.op (=, +=, etc.), left = target, right = val */
#define NODE_IDENT_CLEANUP_FN (1u << 0) /* callback, bound to the visible function */
#define NODE_ASSIGN_EMPTY_ASM_TIE (1u << 0) /* exact x86-64 GNU register tie */
    NODE_TERNARY,     /* left = cond, right = then_expr, aux.alt = else_expr */
    NODE_CAST,        /* left = expr, aux.type_ref */
    NODE_MEMBER,      /* left = struct_expr, flags = NODE_MEMBER_*, s.str = member */
    /* Flags for NODE_MEMBER: */
#define NODE_MEMBER_IS_ARROW    (1u << 0)
#define NODE_MEMBER_IS_BITFIELD (1u << 1)
#define NODE_FLAG_DESIGNATED    (1u << 15)  /* element has explicit designator (.field or [idx]) */
#define NODE_FLAG_WIDE          (1u << 14)  /* wide character or string literal */
#define NODE_STRING_UTF16       (1u << 10)  /* NODE_STRING only: two-byte code units */
#define NODE_STRING_UNSIGNED    (1u << 9)   /* NODE_STRING only: unsigned four-byte units */
#define NODE_FLAG_ABS_FLOAT     (1u << 13)  /* ABS-stamped leaf is float/double */
#define NODE_FLAG_ABS_EXT80     (1u << 12)  /* ABS-stamped scalar extended-precision leaf */
#define NODE_FLAG_ABS_QUAD      (1u << 11)  /* ABS-stamped scalar binary128 leaf */
/* Initializer elements carry their absolute placement in the HIGH BIT of
 * desig_idx (the flags field is only 16 bits):
 *   desig_idx = ZC_INIT_ABS_TAG | (offset << 3) | size_code
 * (see ZC_INIT_ABS_STAMP in types/type_funcs.h).  Stamped by the
 * brace-initializer parser so nested sub-aggregate designators, .member[i]
 * and [i..j] ranges place at the right member/element offset. */
#define ZC_INIT_ABS_TAG         (1u << 31)
    NODE_VA_START,    /* left = ap expr, right = last expr (for computing spill area) */
    NODE_VA_ARG,      /* left = va_list expr, aux.type_ref = target type */
    NODE_INDEX,       /* left = array_expr, right = index_expr */
    NODE_CALL,        /* left = callee, right = arg_list */
    NODE_COMPOUND_LIT,/* left = init_list */
    NODE_STMT_EXPR,   /* GNU statement expression: ({ ... }), left = block */
    /* Statements */
    NODE_BLOCK,       /* left = first_stmt (chained via next) */
    NODE_EXPR_STMT,   /* left = expr */
    NODE_IF,          /* left = cond, right = then_stmt, aux.alt = else_stmt */
    NODE_WHILE,       /* left = cond, right = body */
    NODE_DO_WHILE,    /* left = cond, right = body */
    NODE_FOR,         /* left = init, right = cond, aux.step, aux.body */
    NODE_SWITCH,      /* left = expr, right = body */
    NODE_CASE,        /* left = const_expr, right = stmt */
    NODE_DEFAULT,     /* left = stmt */
    NODE_BREAK,
    NODE_CONTINUE,
    NODE_GOTO,        /* s.str = label name, or left = expr for computed goto */
    NODE_LABEL,       /* s.str = label name, left = stmt */
    NODE_LABEL_ADDR,  /* GNU &&label unary expr: s.str = label name */
    NODE_RETURN,      /* left = expr (optional) */
    NODE_DECL,        /* var / func declaration: left = init, str_val = name */
    /* GNU inline asm statement (Sprint 135): int_val = index into
     * c->asm_st.stmts (the ZeroCCAsmStmt payload: template, operands with
     * constraints, clobbers, volatile flag). Empty templates never reach
     * the AST (they lower to C-level assignments / barriers at parse time). */
    NODE_ASM,         /* int_val = c->asm_st.stmts index */
    /* Flags for NODE_DECL: */
#define NODE_DECL_FUNC_PROTO  (1u << 0)  /* function prototype (no body, has param list) */
#define NODE_FLAG_FUNC_PROTO  NODE_DECL_FUNC_PROTO /* alias for backwards-compat */
#define NODE_DECL_IS_VLA      (1u << 1)  /* variable length array declaration */
#define NODE_DECL_VLA_STRUCT_DEF (1u << 2) /* this declaration DEFINES a block-scope
                                             * struct/union with VLA members - the
                                             * lowering captures the member dimensions
                                             * at definition time (GCC semantics) */
#define NODE_DECL_AUTO_DEDUCE (1u << 3)  /* C23 `auto` type deduction: the
                                             * declared type is void/unset and
                                             * must be inferred from the
                                             * initializer expression during
                                             * semantic analysis */
#define NODE_DECL_GNU_AUTO    (1u << 4)  /* GNU __auto_type: name starts after initializer */
#define NODE_DECL_ROW_BOUND   (1u << 5)  /* `T (*p)[n]`: right = n */
/* `right` is a runtime bound, not a function body. */
#define NODE_DECL_HAS_BOUND   (NODE_DECL_IS_VLA | NODE_DECL_ROW_BOUND)
    NODE_TYPEDEF_DECL,/* struct/enum/scalar typedef */
    NODE_STATIC_ASSERT/* left = cond */,
    NODE_COMMA,       /* left = lhs, right = rhs (comma operator) */
    NODE_VLA_SLOT,    /* runtime VLA size: int_val = c->loc.syms index of the
                       * VLA param/local; lowers to LOAD [fp - vla_slot_off] */
    NODE_VLA_DIM_SLOT,/* GNU VLA struct member dimension: s.str = struct tag,
                       * desig_idx = index among the VLA members (member
                       * order), left = the original dim expr (TU arena,
                       * fallback).
                       * Lowers to a load of the definition-time capture
                       * slot (c->lowering.vla_struct_captures). */
    NODE_CLEANUP_ADDR, /* int_val = the annotated local's zero-based symbol slot */
} ZeroCCASTTag;

/* Cache-friendly, 32-bit thin-pointer AST node (32 bytes total) */
typedef struct ZeroCCASTNode {
    uint16_t tag;         /* ZeroCCASTTag */
    uint16_t flags;       /* is_const, is_arrow, is_atomic, etc. */
    uint32_t line;        /* 1-based source line */
    uint32_t col;         /* 1-based source column */

    /* 32-bit arena indices (thin pointers) */
    ASTRef left;
    ASTRef right;
    ASTRef next;          /* next statement in block or next arg in call list */
    uint32_t desig_idx;   /* member/element index for NODE_FLAG_DESIGNATED initializer elements.
                           * Kept out of the payload union: aux.alt aliases the high half of
                           * s.str / int_val, so storing it there corrupted string pointers
                           * and 64-bit constants of designated initializers. */
    union {
        const char *member_name; /* NODE_MEMBER: original name before aux.alt stores offset */
        const char *cleanup_fn;  /* NODE_DECL: GNU cleanup callback, or NULL */
    };

    /* Length of s.str in bytes.  Kept OUTSIDE the payload union: the aux
     * half (expr_node_set_type's aux.extra, member offsets in aux.alt) is
     * written by the semantic pass and would clobber a union-aliased len.
     * For NODE_STRING this is the full literal content length and may
     * exceed strlen(s.str) when the literal contains embedded NUL bytes. */
    size_t s_len;

    /* NODE_FLOAT: 1-based index into c->quad_consts holding the
     * literal's correctly-rounded binary128 pattern (Q / f128 / f64x
     * suffixed literals only; 0 = none). Kept OUTSIDE the payload
     * union for the same reason as s_len. */
    uint32_t quad_idx;

    /* NODE_FLOAT: 1-based index into c->quad_consts holding the
     * literal's BID pattern (df/dd/dl suffixed literals only;
     * 0 = none). The width comes from the node's decimal TypeInfo. */
    union { uint32_t dec_idx; uint32_t ext80_idx; };

    /* Payload */
    union {
        int64_t  int_val;
        double   float_val;
        struct {
            const char *str;  /* pointer into token/source, zero-copy, unlimited size */
        } s;
        struct {
            uint32_t op;      /* operator token type */
            uint32_t alt;     /* secondary branch (e.g. else_stmt in if) */
            uint32_t step;    /* step in for loop */
            uint32_t extra;   /* extra metadata / type id */
        } aux;
    };
} ZeroCCASTNode;

static inline size_t zc_ast_string_width(const ZeroCCASTNode *node) {
    return (node->flags & NODE_STRING_UTF16) ? 2 : (node->flags & NODE_FLAG_WIDE) ? 4 : 1;
}

/* GNU __asm__ payload (Sprint 135). One per non-empty-template asm statement;
 * referenced by NODE_ASM.int_val (index into c->asm_st.stmts). The parser fills
 * this in; the lowering (lowering/stmt.c) consumes it and builds OP_ASM.
 * Constraint strings are the unquoted literal text ("=r", "0", "m", ...);
 * clobber_names hold bare clobber tokens ("memory", "cc", "rcx", ...). */
#define ZC_ASM_MAX_OPS      8
#define ZC_ASM_MAX_CLOBBERS 8
#define ZC_ASM_MAX_LABELS   8

typedef struct ZeroCCAsmStmt {
    const char *template_str;   /* concatenated template (malloc'd, NUL-terminated) */
    ASTRef      out_exprs[ZC_ASM_MAX_OPS];
    char        out_constraints[ZC_ASM_MAX_OPS][8];
    int         out_count;
    ASTRef      in_exprs[ZC_ASM_MAX_OPS];
    char        in_constraints[ZC_ASM_MAX_OPS][8];
    int         in_count;
    char        clobber_names[ZC_ASM_MAX_CLOBBERS][16];
    int         clobber_count;
    char        goto_labels[ZC_ASM_MAX_LABELS][64];
    int         goto_label_count;
    int         is_goto;
    int         is_volatile;
    uint32_t    line;
    uint32_t    col;
} ZeroCCAsmStmt;

#define ZERO_CC_AST_CHUNK_BITS 10
#define ZERO_CC_AST_CHUNK_SIZE (1 << ZERO_CC_AST_CHUNK_BITS) /* 1024 nodes per chunk */
#define ZERO_CC_AST_CHUNK_MASK (ZERO_CC_AST_CHUNK_SIZE - 1)

/* Segmented Chunk Arena for AST Nodes: pointers never dangle on growth */
typedef struct {
    ZeroCCASTNode **chunks;
    size_t chunk_count;
    size_t chunk_capacity;
    size_t count;
    ASTRef first_cleanup_decl;
} ZeroCCASTArena;

/* Arena Lifecycle */
void zero_cc_ast_arena_init(ZeroCCASTArena *arena, size_t initial_cap);
void zero_cc_ast_arena_free(ZeroCCASTArena *arena);
void zero_cc_ast_arena_reset(ZeroCCASTArena *arena);
ASTRef zero_cc_ast_alloc_node(ZeroCCASTArena *arena, ZeroCCASTTag tag);
size_t zero_cc_ast_node_count(ZeroCCASTArena *arena, ASTRef root);
/* Compile-time size of the AST node; the caller (main) compares it against
 * its own sizeof(ZeroCCASTNode) to catch stale-build objects. */
size_t zero_cc_ast_node_size(void);
ASTRef zero_cc_ast_clone(ZeroCCASTArena *src_arena, ASTRef root, ZeroCCASTArena *dst_arena);
bool zero_cc_ast_has_call(ZeroCCASTArena *arena, ASTRef root, const char *target_name);
bool zero_cc_ast_has_local_decl(ZeroCCASTArena *arena, ASTRef root);
bool zero_cc_ast_has_label_goto(ZeroCCASTArena *arena, ASTRef root);
bool zero_cc_ast_has_asm(ZeroCCASTArena *arena, ASTRef root);
bool zero_cc_ast_addr_of_param(ZeroCCASTArena *arena, ASTRef root,
                               const char *param_names[], int param_count);
bool zero_cc_ast_member_on_param(ZeroCCASTArena *arena, ASTRef root,
                                 const char *param_names[], int param_count);
bool zero_cc_ast_assigns_to_param(ZeroCCASTArena *arena, ASTRef root,
                                  const char *param_names[], int param_count);
static inline ZeroCCASTNode *zero_cc_ast_get(ZeroCCASTArena *arena, ASTRef ref) {
    if (!arena || ref == AST_NULL || ref >= arena->count) return NULL;
    size_t chunk_idx = ref >> ZERO_CC_AST_CHUNK_BITS;
    size_t node_idx  = ref & ZERO_CC_AST_CHUNK_MASK;
    return &arena->chunks[chunk_idx][node_idx];
}

/* Parser Functions using 32-bit AST Arena */
ASTRef zero_cc_parse_expr_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena);
ASTRef zero_cc_parse_stmt_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena, SemContext *ctx);

/* AST Pretty-Printer / Dumper for debugging and testing */
void zero_cc_ast_dump(ZeroCCASTArena *arena, ASTRef root, int indent);

/* AST Lowering to AMD64 Machine Code */
void zero_cc_lower_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef root);

#ifdef __cplusplus
}
#endif

/* The name a label use refers to: its `__label__` alias in scope, else itself. */
const char *zc_label_name(struct ZeroCCCompiler *c, const char *name);

#endif /* ZERO_CC_PARSER_H */
