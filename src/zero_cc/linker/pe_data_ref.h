/* Static-initializer addresses, shared by the PE image and COFF object writers. */
#ifndef ZERO_CC_LINKER_PE_DATA_REF_H
#define ZERO_CC_LINKER_PE_DATA_REF_H

#include "zero_cc.h"
#include "zero_cc/types/global_vars.h"

/* Where a static initializer's address points.  The section numbers match the
 * COFF object layout below. */
enum { PE_REF_EXTERN = 0, PE_REF_TEXT = 1, PE_REF_DATA = 2, PE_REF_RDATA = 3, PE_REF_BSS = 4 };

typedef struct {
    int sec;
    uint64_t off;      /* section offset, or addend for PE_REF_EXTERN */
    const char *name;  /* PE_REF_EXTERN only */
} PeDataRef;

static inline int pe_global_section(const ZeroCCGlobalVar *gv) {
    if (gv->is_rodata) return PE_REF_RDATA;
    return gv->is_bss ? PE_REF_BSS : PE_REF_DATA;
}

/* Kind 6 (a label difference) is a plain value, not an address. */
static inline PeDataRef pe_data_reloc_ref(ZeroCCCompiler *comp, const ZeroCCDataReloc *dr) {
    PeDataRef ref = {PE_REF_DATA, dr->target_data_offset, dr->target_extern_name};
    switch (dr->target_kind) {
    case 0:
        ref.sec = PE_REF_RDATA;
        ref.off = dr->rodata_offset + dr->target_data_offset;
        break;
    case 1: {
        if (dr->target_global_idx < 0 || (size_t)dr->target_global_idx >= comp->syms.global_var_count) break;
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[dr->target_global_idx];
        bool base = dr->target_data_offset == (size_t)-1;
        if (gv->is_extern) {
            ref.sec = PE_REF_EXTERN;
            ref.name = gv->name;
            ref.off = base ? 0 : (uint64_t)dr->target_data_offset - gv->data_offset;
        } else {
            ref.sec = pe_global_section(gv);
            ref.off = base ? gv->data_offset : dr->target_data_offset;
        }
        break;
    }
    case 2: {
        ZeroCCGlobalVar *gv = find_global_var(comp, dr->target_extern_name);
        if (gv && !gv->is_extern) {
            ref.sec = pe_global_section(gv);
            ref.off = gv->data_offset + dr->target_data_offset;
        } else {
            ref.sec = PE_REF_EXTERN;
        }
        break;
    }
    case 3: {
        ZeroCCFunction *fn = zero_cc_find_function_by_symbol(comp, dr->target_extern_name);
        if (fn && !fn->is_prototype && !fn->is_external && !fn->is_dllimport) {
            ref.sec = PE_REF_TEXT;
            ref.off = fn->text_offset;
        } else {
            ref.sec = PE_REF_EXTERN;
            ref.off = 0;
        }
        break;
    }
    case 4: {
        ZeroCCGlobalVar *gv = find_global_var(comp, dr->target_extern_name);
        if (gv) ref.sec = pe_global_section(gv);
        break;
    }
    case 5:
        ref.sec = PE_REF_TEXT;
        break;
    default:
        break;
    }
    return ref;
}

/* Bytes a data relocation occupies, or 0 when it falls outside .data. */
static inline size_t pe_data_reloc_size(const ZeroCCCompiler *comp, const ZeroCCDataReloc *dr) {
    size_t size = dr->target_kind == 6 && dr->rodata_offset == 4 ? 4 : 8;
    if (!comp->out.data_section.data || dr->data_patch_offset + size > comp->out.data_section.length) return 0;
    return size;
}

#endif
