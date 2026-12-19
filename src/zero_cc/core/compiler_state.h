#ifndef ZERO_CC_CORE_COMPILER_STATE_H
#define ZERO_CC_CORE_COMPILER_STATE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#include "zero_cc/types/type_system.h"

#define ZERO_CC_MAX_INCLUDE_PATHS  256
#define ZERO_CC_MAX_MACROS         32768
#define ZERO_CC_MAX_FUNCTIONS      16384
#define ZERO_CC_MAX_LOCALS         8192
#define ZERO_CC_MAX_TYPEDEFS       8192
#define ZERO_CC_MAX_STRUCTS        8192
#define ZERO_CC_MAX_ENUMS          16384
#define ZERO_CC_MAX_ENUM_DEFS      8192
/* Text-relocation cap. Generous on purpose: the array lives in the
 * heap-allocated compiler state, and a tight cap was hit by c-torture
 * execute/memclr.c (2048 statics x 22 mirror relocations ~ 45k) -
 * overflow used to be a SILENT drop (unpatched imm64 -> segfault).
 * Dropped relocs now also report via zero_cc_reloc_overflow_note(). */
#define ZERO_CC_MAX_RELOCS         65536
#define ZERO_CC_MAX_STR_RELOCS     16384
#define ZERO_CC_MAX_DATA_RELOCS    16384
#define ONCE_FILES_MAX 64


/* High-speed FNV-1a 64-bit string hashing */
static inline uint64_t zero_cc_hash64(const char *str) {
    uint64_t h = 14695981039346656037ULL;
    while (*str) {
        h ^= (uint64_t)(unsigned char)*str++;
        h *= 1099511628211ULL;
    }
    return h;
}

typedef struct {
    char name[128];
    char *params[32];
    int param_count;     /* -1 = object macro, >= 0 = function macro */
    bool is_variadic;
    char *replacement;
} ZeroCCMacro;

typedef struct {
    char name[128];
    bool is_defined;
    ZeroCCMacro macro;
} ZeroCCMacroStackEntry;

typedef struct {
    char *paths[ZERO_CC_MAX_INCLUDE_PATHS];
    bool system[ZERO_CC_MAX_INCLUDE_PATHS];
    size_t count;
} ZeroCCIncludeDirs;

typedef enum {
    ZC_DEPS_NONE,
    ZC_DEPS_USER, /* -MMD */
    ZC_DEPS_ALL   /* -MD */
} ZCDependencyMode;

typedef struct {
    ZeroCCMacro *macros;
    size_t macro_count;
    size_t macro_capacity;
    int32_t hash_buckets[4096];
    int32_t *hash_next;
    ZeroCCIncludeDirs include_dirs;
    int cond_depth;
    bool cond_true[64];
    bool cond_seen_true[64];
    char *filename;
    size_t line_num;
    /* Blue-paint STACK (C99 6.10.3.4p2): the set of macros currently being
     * expanded, outermost first. A macro is blue from the start of its
     * expansion until the rescan of its replacement finishes - INCLUDING
     * while nested macros expand - so a self-referencing body cannot
     * re-expand the outer macro while an inner one expands (e.g.
     * `#define GLOBAL(t,v) v` + `#define vfsList GLOBAL(t, vfsList)`: the
     * vfsList in GLOBAL's substituted result is still blue and stays
     * literal). A single slot (the old expanding_macro_index) lost the
     * outer blue state as soon as a nested macro became blue, so such
     * bodies re-expanded into unbounded mutual recursion until the depth
     * guard fired (sqlite3.c's vfsList left 43 literal GLOBAL( calls).
     * expanding_top is -1 when the stack is empty. */
    int expanding_stack[40];
    int expanding_top;
    int expand_depth; /* macro expansion nesting (depth guard) */
    /* True while pre-expanding a macro argument (C99 6.10.3.4p3): a '#' at
     * line start in the argument text is a plain token (e.g. k(#),
     * k(#undef k) - c-torture compile/921227-1), NOT a directive. */
    int arg_expand_depth;
    /* Sprint 781 (nginx siginfo si_pid): macro indices expanded while
     * pre-expanding arguments. A self-referential residue in the
     * expanded argument (si_pid -> __si_fields...si_pid) is blue
     * during argument expansion but the text-based rescan of the
     * substituted body would re-expand it; such residues are marked
     * with a \x01 sentinel in the argument text and emitted literal
     * (sentinel preserved while still inside argument expansion,
     * stripped on final emission). */
    int arg_expanded[128];
    int arg_expanded_count;
    char *once_files[ONCE_FILES_MAX];
    size_t once_file_count;

    /* Stack of the nearest REAL-file include directories (C99 6.10.2p2:
     * a quoted include is searched first in the directory of the file
     * containing the directive).  Virtual (built-in) headers have no
     * directory and leave the stack untouched. */
    char include_file_dirs[32][PATH_MAX];
    int include_dir_depth;

    /* First missing-include diagnostic (C99 6.10.2: a diagnostic is
     * required if the named file cannot be found).  Empty if every
     * include resolved; zeroed by zero_cc_cpp_init's memset. */
    char include_error[PATH_MAX + 96];

    /* Pragma state */
    int pack_stack[32];
    int pack_stack_depth;
    int default_pack;

    ZeroCCMacroStackEntry macro_stack[128];
    int macro_stack_depth;

    /* GCC diagnostic pragma state */
    struct {
        bool warning_as_error;
        char *disabled_warnings[64];
        int disabled_warning_count;
        int stack_depth;
        bool warning_as_error_stack[16];
        char *disabled_warnings_stack[16][64];
        int disabled_warning_count_stack[16];
    } diagnostic_state;

    /* Dependency tracking for -MD/-MMD/-MF/-MT (Toolchain T0) */
    ZCDependencyMode dep_mode;
    bool dep_system_header;  /* Current include chain passes through a system header */
    char **dep_files;         /* Array of included file paths */
    size_t dep_file_count;    /* Number of included files */
    size_t dep_file_capacity; /* Capacity of dep_files array */
    char *dep_target;         /* Target name for .d file (from -MT) */
    int emit_phony;           /* -MP: emit phony targets for each dependency */

    /* Standard dialect (from -std=): drives __STDC_VERSION__ value */
    ZeroCCStdDialect std_dialect;

    /* Set for -E (preprocess-only) runs: known pragmas the compiler consumes
     * at compile time (e.g. #pragma pack, forwarded to the lexer as a
     * TK_HASH event) must be stripped from the -E output for gcc parity -
     * gcc -E never emits them. */
    bool preproc_only;
} ZeroCCPreprocessor;

#endif /* ZERO_CC_CORE_COMPILER_STATE_H */
