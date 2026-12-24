#ifndef ZERO_CC_AARCH64_VARARG_SAVE_H
#define ZERO_CC_AARCH64_VARARG_SAVE_H

/* AAPCS64 LP64 va_list fields and ascending register banks. The
 * frame allocation base denotes gr_top, and vr_top lies 64 B below. */
enum {
    ZC_A64_VA_STACK = 0,
    ZC_A64_VA_GR_TOP = 8,
    ZC_A64_VA_VR_TOP = 16,
    ZC_A64_VA_GR_OFFS = 24,
    ZC_A64_VA_VR_OFFS = 28,
    ZC_A64_VA_GR_SLOT = 8,
    ZC_A64_VA_VR_SLOT = 16,
    ZC_A64_VA_GR_BYTES = 8 * ZC_A64_VA_GR_SLOT,
    ZC_A64_VA_VR_BYTES = 8 * ZC_A64_VA_VR_SLOT,
    ZC_A64_VA_SAVE_BYTES = ZC_A64_VA_GR_BYTES + ZC_A64_VA_VR_BYTES
};

#endif
