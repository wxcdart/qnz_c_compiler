/* Windows x64 UNWIND_INFO serialization from emitted prologue facts. */
#ifndef ZERO_CC_LINKER_PE_UNWIND_H
#define ZERO_CC_LINKER_PE_UNWIND_H

#include <string.h>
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

#endif
