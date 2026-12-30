/* Windows x64 UNWIND_INFO serialization from emitted prologue facts.
 *
 * One builder serves both consumers of a translation unit's unwind
 * table: the single-unit PE writer (entries become image RVAs) and the
 * COFF object writer (entries become ADDR32NB addends against the .text
 * and .xdata section symbols).  Which functions carry unwind info and
 * how their prologues encode is decided here, once. */
#ifndef ZERO_CC_LINKER_PE_UNWIND_H
#define ZERO_CC_LINKER_PE_UNWIND_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc.h"
#include "zero_cc/linker/pe_writer.h"
#include "zero_cc/types/type_system.h"

static inline size_t zc_pe_encode_unwind(uint8_t *out, const ZeroCCSehPrologue *u) {
    ZeroCCUnwindInfoHeader hdr = {.version_and_flags = 1, .size_of_prolog = (uint8_t)u->length};
    uint16_t codes[62] = {0};
    size_t n_codes = 0;
    for (size_t j = u->xmm_count; j > 0; --j) {
        uint32_t off = u->xmm_saves[j - 1].stack_offset;
        uint16_t reg_and_end = (uint16_t)(u->xmm_saves[j - 1].reg << 12 | u->xmm_saves[j - 1].code_end);
        if (off / 16 <= UINT16_MAX) {
            codes[n_codes++] = reg_and_end | (ZERO_CC_UWOP_SAVE_XMM128 << 8);
            codes[n_codes++] = (uint16_t)(off / 16);
        } else {
            codes[n_codes++] = reg_and_end | (ZERO_CC_UWOP_SAVE_XMM128_FAR << 8);
            codes[n_codes++] = (uint16_t)off;
            codes[n_codes++] = (uint16_t)(off >> 16);
        }
    }
    for (size_t j = u->save_count; j > 0; --j) {
        uint32_t off = u->saves[j - 1].stack_offset;
        uint16_t reg_and_end = (uint16_t)(u->saves[j - 1].reg << 12 | u->saves[j - 1].code_end);
        if (off / 8 <= UINT16_MAX) {
            codes[n_codes++] = reg_and_end | (ZERO_CC_UWOP_SAVE_NONVOL << 8);
            codes[n_codes++] = (uint16_t)(off / 8);
        } else {
            codes[n_codes++] = reg_and_end | (ZERO_CC_UWOP_SAVE_NONVOL_FAR << 8);
            codes[n_codes++] = (uint16_t)off;
            codes[n_codes++] = (uint16_t)(off >> 16);
        }
    }
    if (u->frame_end) {
        hdr.frame_register_and_offset = (uint8_t)(u->frame_offset | 5);
        codes[n_codes++] = (uint16_t)(u->frame_end | (ZERO_CC_UWOP_SET_FPREG << 8));
    }
    if (u->allocate_end) {
        uint16_t end = (uint16_t)u->allocate_end;
        uint32_t size = u->allocation;
        if (size <= 128) {
            codes[n_codes++] = (uint16_t)(end | (ZERO_CC_UWOP_ALLOC_SMALL << 8) | ((size / 8 - 1) << 12));
        } else if (size / 8 <= UINT16_MAX) {
            codes[n_codes++] = end | (ZERO_CC_UWOP_ALLOC_LARGE << 8);
            codes[n_codes++] = (uint16_t)(size / 8);
        } else {
            codes[n_codes++] = end | (ZERO_CC_UWOP_ALLOC_LARGE << 8) | (1 << 12);
            codes[n_codes++] = (uint16_t)size;
            codes[n_codes++] = (uint16_t)(size >> 16);
        }
    }
    if (u->push_rbp_end)
        codes[n_codes++] = (uint16_t)(u->push_rbp_end | (ZERO_CC_UWOP_PUSH_NONVOL << 8) | (5 << 12));
    hdr.count_of_codes = (uint8_t)n_codes;
    n_codes = (n_codes + 1) & ~(size_t)1;

    memcpy(out, &hdr, sizeof(hdr));
    memcpy(out + sizeof(hdr), codes, n_codes * sizeof(uint16_t));
    return sizeof(hdr) + n_codes * sizeof(uint16_t);
}

/* A unit's .pdata entries and .xdata payload.  Entry begin/end are
 * text_base plus the function's offset in the unit's .text;
 * unwind_info_address is the offset of its UNWIND_INFO in xdata.  The
 * PE writer adds the section RVAs, the COFF writer stores the values
 * as relocation addends.  Entries are sorted by begin address, as the
 * Windows unwinder's binary search requires. */
typedef struct {
    ZeroCCRuntimeFunction *entries;
    size_t count;
    uint8_t *xdata;
    size_t xdata_len;
} ZcPeUnwindTable;

static inline void zc_pe_free_unwind_table(ZcPeUnwindTable *table) {
    free(table->entries);
    free(table->xdata);
    memset(table, 0, sizeof(*table));
}

static inline int zc_pe_compare_runtime_functions(const void *a, const void *b) {
    const ZeroCCRuntimeFunction *fa = (const ZeroCCRuntimeFunction *)a;
    const ZeroCCRuntimeFunction *fb = (const ZeroCCRuntimeFunction *)b;
    if (fa->begin_address < fb->begin_address) return -1;
    if (fa->begin_address > fb->begin_address) return 1;
    return 0;
}

/* Build the table for every function the unit defines.  A defined
 * function without a recorded SEH prologue is an error, not a silent
 * gap: a partial table makes the unwinder stop mid-stack.  Returns
 * false (table cleared) on that or on allocation failure. */
static inline bool zc_pe_build_unwind_table(ZeroCCCompiler *comp, uint32_t text_base,
                                            ZcPeUnwindTable *table) {
    memset(table, 0, sizeof(*table));
    size_t cap = 0;
    size_t xdata_cap = 0;
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *f = &comp->syms.functions[i];
        if (!f->name[0] || f->is_prototype || f->is_external || f->is_object ||
            f->lto_eliminated || f->text_size == 0) {
            continue;
        }
        const ZeroCCSehPrologue *u = &f->seh;
        if (!u->recorded || u->start != f->text_offset || u->length > 255) {
            fprintf(stderr, "zerocc: cannot encode Win64 unwind prologue for '%s'\n", f->name);
            zc_pe_free_unwind_table(table);
            return false;
        }
        /* UNWIND_INFO is DWORD-aligned; pad between records. */
        size_t xoff = (table->xdata_len + 3) & ~(size_t)3;
        if (xoff + 128 > xdata_cap) {
            xdata_cap = xdata_cap ? xdata_cap * 2 : 4096;
            while (xoff + 128 > xdata_cap) xdata_cap *= 2;
            uint8_t *grown = (uint8_t *)realloc(table->xdata, xdata_cap);
            if (!grown) {
                zc_pe_free_unwind_table(table);
                return false;
            }
            table->xdata = grown;
        }
        memset(table->xdata + table->xdata_len, 0, xoff - table->xdata_len);
        table->xdata_len = xoff + zc_pe_encode_unwind(table->xdata + xoff, u);
        if (table->count == cap) {
            cap = cap ? cap * 2 : 64;
            ZeroCCRuntimeFunction *grown =
                (ZeroCCRuntimeFunction *)realloc(table->entries, cap * sizeof(*grown));
            if (!grown) {
                zc_pe_free_unwind_table(table);
                return false;
            }
            table->entries = grown;
        }
        ZeroCCRuntimeFunction *entry = &table->entries[table->count++];
        entry->begin_address = text_base + (uint32_t)f->text_offset;
        entry->end_address = entry->begin_address + (uint32_t)f->text_size;
        entry->unwind_info_address = (uint32_t)xoff;
    }
    if (table->count > 1) {
        qsort(table->entries, table->count, sizeof(*table->entries),
              zc_pe_compare_runtime_functions);
    }
    return true;
}

#endif
