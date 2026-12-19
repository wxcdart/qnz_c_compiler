#ifndef ZERO_CC_CORE_MULTI_TU_H
#define ZERO_CC_CORE_MULTI_TU_H
/*
 * multi_tu.h - Multi-translation-unit merge for the JIT driver (T1).
 *
 * The JIT execution model runs ONE ZeroCCCompiler image: text+rodata on an
 * RX page, .data on an RW page, with every relocation resolved by name
 * (zero_cc_find_function / find_global_var / dlsym). Multi-file `--run`
 * therefore compiles each input into its own ZeroCCCompiler and merges
 * them sequentially into the first one before execution:
 *
 *   zero_cc_tu_merge(base, tu, err, errsz)
 *
 * Merging `tu` into `base`:
 *   - .text/.rodata/.data are appended (16/8/8-aligned) so every offset
 *     inside `tu` shifts by a fixed per-section base
 *   - `tu`'s function table is appended with re-based text_offset; a
 *     duplicate *definition* is an error (linker "multiple definition")
 *   - call/data relocations shift by the text base; string relocations
 *     shift both fields; .data pointer initializers shift by the data
 *     base (and their rodata targets by the rodata base)
 *
 * Global-var registry: the process-wide table (global_vars.h) is reset at
 * the START of every compilation, so the driver must snapshot the merged
 * registry before compiling each next TU and re-append it (re-based by the
 * data base) after the merge - the merge itself does NOT touch the
 * registry. See the multi-TU loop in main.c (compile_jit).
 *
 * Cross-TU resolution is then free: a call or &global reference from TU1
 * to TU0's symbol was compiled as an external (the registry was reset
 * before TU1's parse), and at patch time the name lookup finds the merged
 * table / registry entry. Internal call relocations need no per-reloc
 * retargeting - execute_jit resolves them by name against the merged
 * function table (which prefers definitions over prototypes).
 *
 * Known limitations (documented, out of T1 scope):
 *   - `static` file-scope globals share the bare-name registry, so two
 *     TUs each defining `static int x` would alias (linkage rules not
 *     modeled); the duplicate check only applies to functions.
 *   - _Thread_local storage is per-compiler and not merged.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "zero_cc/core/buffers.h"
#include "zero_cc/core/compiler_state.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/types/symbol_mgmt.h"

static inline size_t zero_cc_align_up(size_t v, size_t align) {
    return (v + align - 1) & ~(align - 1);
}

/* Append len zero bytes to a section buffer (alignment padding). */
static inline int zero_cc_buf_append_zeros(ZeroCCBuffer *b, size_t len) {
    if (len == 0) return 0;
    zero_cc_buf_ensure(b, len);
    memset(b->data + b->length, 0, len);
    b->length += len;
    return 0;
}

/*
 * Merge compiled TU `tu` into `base`. On success returns 0; on failure
 * returns -1 with a message in err (no partial state is left visible -
 * the caller must destroy both compilers either way). The caller is
 * responsible for the global-var registry (see file header).
 */
static inline int zero_cc_tu_merge(ZeroCCCompiler *base, ZeroCCCompiler *tu,
                                   char *err, size_t errsz) {
    if (!base || !tu) {
        if (err && errsz) snprintf(err, errsz, "internal: null merge input");
        return -1;
    }

    /* Duplicate-definition check BEFORE mutating anything. A prototype in
     * `base` + a definition in `tu` (the universal-header pattern) is the
     * expected cross-TU shape and merges cleanly; two definitions are a
     * multiple-definition error.  Weak symbols (GNU __attribute__((weak)),
     * e.g. Unity's SETUP_STUBS) merge like the ELF linker resolves them:
     * a strong definition beats a weak one, weak vs weak keeps the first.
     * A weak duplicate that loses is still appended below as dead text -
     * name resolution (zero_cc_find_function, first match) hits the winner.
     * STATIC (internal-linkage) duplicates from different TUs are legal C
     * (zlib's `local void fixedtables` exists in both inflate.c and
     * infback.c) and coexist exactly as they do in ELF objects: same-TU
     * calls are relative and resolved at emit time, so no retargeting is
     * needed.  (Residual hazard, matching ELF local-symbol semantics only
     * when the names differ: a same-TU FORWARD call to a static that an
     * earlier TU also defines as a static would resolve by name to the
     * first copy - rare, and unobservable in the current corpus.) */
    size_t text_align = tu->out.text_alignment > 16 ? tu->out.text_alignment : 16;
    size_t text_base = zero_cc_align_up(base->out.text_section.length, text_align);
    for (size_t i = 0; i < tu->syms.function_count; i++) {
        if (tu->syms.functions[i].is_prototype || tu->syms.functions[i].lto_eliminated) continue;
        ZeroCCFunction *prev = zero_cc_find_function(base, tu->syms.functions[i].name);
        if (prev && !prev->is_prototype && !prev->lto_eliminated) {
            if (prev->is_static || tu->syms.functions[i].is_static) {
                /* Internal linkage on at least one side: no cross-TU
                 * collision (ELF local symbols); keep both copies. */
                continue;
            }
            if (!prev->is_weak && !tu->syms.functions[i].is_weak) {
                snprintf(err, errsz, "multiple definition of '%s' (first in an earlier input file)",
                         tu->syms.functions[i].name);
                return -1;
            }
            if (prev->is_weak && !tu->syms.functions[i].is_weak) {
                /* Strong beats weak: the appended copy of the strong
                 * definition wins; re-point the (first-found) symbol entry
                 * at it.  Signatures match by C name-identity, so the
                 * stale param metadata on the entry stays valid. */
                prev->text_offset = text_base + tu->syms.functions[i].text_offset;
                prev->is_weak = 0;
            }
        }
    }

    /* Capacity headroom for the merged tables. */
    if (base->syms.function_count + tu->syms.function_count > ZERO_CC_MAX_FUNCTIONS) {
        snprintf(err, errsz, "too many functions for multi-TU image (max %d)", ZERO_CC_MAX_FUNCTIONS);
        return -1;
    }
    if (base->out.reloc_count + tu->out.reloc_count > ZERO_CC_MAX_RELOCS) {
        snprintf(err, errsz, "too many relocations for multi-TU image (max %d)", ZERO_CC_MAX_RELOCS);
        return -1;
    }
    if (base->out.str_reloc_count + tu->out.str_reloc_count > ZERO_CC_MAX_STR_RELOCS) {
        snprintf(err, errsz, "too many string relocations for multi-TU image (max %d)", ZERO_CC_MAX_STR_RELOCS);
        return -1;
    }
    if (base->out.data_reloc_count + tu->out.data_reloc_count > ZERO_CC_MAX_DATA_RELOCS) {
        snprintf(err, errsz, "too many data relocations for multi-TU image (max %d)", ZERO_CC_MAX_DATA_RELOCS);
        return -1;
    }

    size_t rodata_base = zero_cc_align_up(base->out.rodata_section.length, 8);
    size_t data_base = zero_cc_align_up(base->out.data_section.length, 8);
    size_t bss_base = zero_cc_align_up(base->out.bss_size, 8);

    /* Alignment padding + section append. */
    if (zero_cc_buf_append_zeros(&base->out.text_section, text_base - base->out.text_section.length) != 0 ||
        zero_cc_buf_append_zeros(&base->out.rodata_section, rodata_base - base->out.rodata_section.length) != 0 ||
        zero_cc_buf_append_zeros(&base->out.data_section, data_base - base->out.data_section.length) != 0) {
        snprintf(err, errsz, "out of memory appending sections");
        return -1;
    }
    zero_cc_buf_put_bytes(&base->out.text_section, tu->out.text_section.data, tu->out.text_section.length);
    if (tu->out.text_alignment > base->out.text_alignment)
        base->out.text_alignment = tu->out.text_alignment;
    zero_cc_buf_put_bytes(&base->out.rodata_section, tu->out.rodata_section.data, tu->out.rodata_section.length);
    zero_cc_buf_put_bytes(&base->out.data_section, tu->out.data_section.data, tu->out.data_section.length);

    /* Isolate internal-linkage (static) functions and globals from non-0 TUs
     * so merged JIT lookup by name never collides with earlier TUs. */
    if (tu->tu_index > 0) {
        size_t s_cap = tu->syms.function_count + tu->syms.global_var_count;
        char (*s_old)[128] = s_cap ? (char (*)[128])malloc(s_cap * 128) : NULL;
        char (*s_new)[128] = s_cap ? (char (*)[128])malloc(s_cap * 128) : NULL;
        size_t s_count = 0;
        if (s_old && s_new) {
            for (size_t i = 0; i < tu->syms.function_count; i++) {
                ZeroCCFunction *fn = &tu->syms.functions[i];
                if (!fn->is_static || fn->lto_eliminated || fn->is_nested || fn->is_tramp_stub) continue;
                const char *emit = zero_cc_fn_emit_symbol(fn);
                if (!emit || !emit[0]) continue;
                size_t k = 0;
                for (; k < s_count; k++) {
                    if (strcmp(s_old[k], emit) == 0) break;
                }
                if (k == s_count) {
                    snprintf(s_old[s_count], 128, "%s", emit);
                    snprintf(s_new[s_count], 128, "__zc_tu%d_%.100s", tu->tu_index, emit);
                    s_count++;
                }
                snprintf(fn->name, sizeof(fn->name), "%s", s_new[k]);
                if (fn->asm_name[0]) {
                    snprintf(fn->asm_name, sizeof(fn->asm_name), "%s", s_new[k]);
                }
            }
            for (size_t g = 0; g < tu->syms.global_var_count; g++) {
                ZeroCCGlobalVar *gv = &tu->syms.global_vars[g];
                if (!gv->is_static || gv->lto_eliminated || !gv->name[0]) continue;
                size_t k = 0;
                for (; k < s_count; k++) {
                    if (strcmp(s_old[k], gv->name) == 0) break;
                }
                if (k == s_count) {
                    snprintf(s_old[s_count], 128, "%s", gv->name);
                    snprintf(s_new[s_count], 128, "__zc_tu%d_%.100s", tu->tu_index, gv->name);
                    s_count++;
                }
                snprintf(gv->name, sizeof(gv->name), "%s", s_new[k]);
            }
            for (size_t r = 0; r < tu->out.reloc_count; r++) {
                for (size_t k = 0; k < s_count; k++) {
                    if (strcmp(tu->out.relocs[r].target_symbol, s_old[k]) == 0) {
                        snprintf(tu->out.relocs[r].target_symbol,
                                 sizeof(tu->out.relocs[r].target_symbol), "%s", s_new[k]);
                        break;
                    }
                }
            }
            for (size_t dr = 0; dr < tu->out.data_reloc_count; dr++) {
                if (!tu->out.data_relocs[dr].target_extern_name[0]) continue;
                for (size_t k = 0; k < s_count; k++) {
                    if (strcmp(tu->out.data_relocs[dr].target_extern_name, s_old[k]) == 0) {
                        snprintf(tu->out.data_relocs[dr].target_extern_name,
                                 sizeof(tu->out.data_relocs[dr].target_extern_name), "%s", s_new[k]);
                        break;
                    }
                }
            }
        }
        free(s_old);
        free(s_new);
    }

    /* Functions: re-base text_offset and append (skipping LTO-eliminated entries). */
    for (size_t i = 0; i < tu->syms.function_count; i++) {
        if (tu->syms.functions[i].lto_eliminated) continue;
        base->syms.functions[base->syms.function_count] = tu->syms.functions[i];
        base->syms.functions[base->syms.function_count].lto_locals = NULL;
        base->syms.functions[base->syms.function_count].lto_local_count = 0;
        base->syms.functions[base->syms.function_count].param_dim_arena = NULL;
        if (tu->syms.functions[i].param_count > 0 && tu->syms.functions[i].param_types) {
            Arena *farena = zero_cc_get_fn_arena(base);
            base->syms.functions[base->syms.function_count].param_names =
                (const char **)arena_alloc(farena, tu->syms.functions[i].param_count * sizeof(const char *));
            base->syms.functions[base->syms.function_count].param_types =
                (ZeroCCType *)arena_alloc(farena, tu->syms.functions[i].param_count * sizeof(ZeroCCType));
            for (size_t p = 0; p < tu->syms.functions[i].param_count; p++) {
                base->syms.functions[base->syms.function_count].param_names[p] =
                    tu->syms.functions[i].param_names && tu->syms.functions[i].param_names[p]
                        ? zero_cc_intern_string(base, tu->syms.functions[i].param_names[p])
                        : "";
                base->syms.functions[base->syms.function_count].param_types[p] =
                    tu->syms.functions[i].param_types[p];
            }
        }
        base->syms.functions[base->syms.function_count].text_offset += text_base;
        base->syms.function_count++;
    }

    /* Call/data relocations: shift the patch site by the text base. The
     * target symbol is resolved by name at patch time, so no retargeting
     * is needed. */
    for (size_t i = 0; i < tu->out.reloc_count; i++) {
        base->out.relocs[base->out.reloc_count] = tu->out.relocs[i];
        base->out.relocs[base->out.reloc_count].text_patch_offset += text_base;
        base->out.reloc_count++;
    }

    /* String-literal relocations: patch site by text base, rodata target
     * by rodata base. */
    for (size_t i = 0; i < tu->out.str_reloc_count; i++) {
        base->out.str_relocs[base->out.str_reloc_count] = tu->out.str_relocs[i];
        base->out.str_relocs[base->out.str_reloc_count].text_patch_offset += text_base;
        base->out.str_relocs[base->out.str_reloc_count].rodata_offset += rodata_base;
        base->out.str_reloc_count++;
    }

    /* .data pointer initializers: patch site by data base; rodata targets
     * by rodata base, global-storage targets by data base. Kind-2 (extern by
     * name) targets need no rebase - they resolve by name at patch time. */
    int g_offset = (int)base->syms.global_var_count;
    for (size_t i = 0; i < tu->out.data_reloc_count; i++) {
        base->out.data_relocs[base->out.data_reloc_count] = tu->out.data_relocs[i];
        base->out.data_relocs[base->out.data_reloc_count].data_patch_offset += data_base;
        if (base->out.data_relocs[base->out.data_reloc_count].target_kind == 0) {
            base->out.data_relocs[base->out.data_reloc_count].rodata_offset += rodata_base;
        } else if (base->out.data_relocs[base->out.data_reloc_count].target_kind == 1 ||
                   base->out.data_relocs[base->out.data_reloc_count].target_kind == 4) {
            bool target_is_bss = false;
            if (base->out.data_relocs[base->out.data_reloc_count].target_kind == 1 &&
                base->out.data_relocs[base->out.data_reloc_count].target_global_idx >= 0) {
                int old_gi = base->out.data_relocs[base->out.data_reloc_count].target_global_idx;
                if ((size_t)old_gi < tu->syms.global_var_count) {
                    target_is_bss = tu->syms.global_vars[old_gi].is_bss;
                }
                base->out.data_relocs[base->out.data_reloc_count].target_global_idx += g_offset;
            }
            /* Kind 1: target global's data offset rebases with data/bss base.
             * Kind 4: absolute in-TU .data offset (static local) - the
             * target moves with the patch site. The (size_t)-1 "global
             * base" sentinel is resolved at patch time, not rebased. */
            if (base->out.data_relocs[base->out.data_reloc_count].target_data_offset != (size_t)-1)
                base->out.data_relocs[base->out.data_reloc_count].target_data_offset +=
                    target_is_bss ? bss_base : data_base;
        }
        base->out.data_reloc_count++;
    }

    /* Merge global variables from tu into base */
    if (zero_cc_global_vars_reserve(base, tu->syms.global_var_count) == 0) {
        for (size_t g = 0; g < tu->syms.global_var_count; g++) {
            ZeroCCGlobalVar gv = tu->syms.global_vars[g];
            if (gv.is_bss) {
                gv.data_offset += bss_base;
            } else {
                gv.data_offset += data_base;
            }
            base->syms.global_vars[base->syms.global_var_count] = gv;
            if (!gv.lto_eliminated) {
                zero_cc_gname_hash_insert(base, gv.name, base->syms.global_var_count, base->syms.global_var_count + 1);
            }
            base->syms.global_var_count++;
        }
    }
    base->out.bss_size = bss_base + tu->out.bss_size;

    return 0;
}

#endif /* ZERO_CC_CORE_MULTI_TU_H */
