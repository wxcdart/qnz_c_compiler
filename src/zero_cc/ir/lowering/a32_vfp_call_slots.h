/* Fixed AAPCS-VFP outgoing call placement from spill-slot metadata. */
#ifndef ZC_A32_VFP_CALL_SLOTS_H
#define ZC_A32_VFP_CALL_SLOTS_H

#include <stdbool.h>
#include <stdint.h>

#include "zero_cc/ir/lowering/abi32.h"

typedef struct {
    int8_t lane; /* S or D register index; -1 means use the existing stack path. */
    bool single;
} ZcA32VfpCallSlot;

/* Scalar tags belong to the caller's metadata, not the ABI planner. */
typedef struct {
    uint8_t f32;
    uint8_t f64;
    bool compat_f64_tags;
} ZcA32VfpScalarTags;

/* A preassigned group must not be split and reclassified as scalars.
 * Otherwise reuse ABI32's scalar backfill and spill rules. The optional
 * compatibility rule accepts the historically supported secondary tags
 * as F64; it does not change first-tag dispatch or any lane decision. */
static inline bool zc_a32_plan_vfp_call(const uint8_t *kinds, int count,
                                        ZcA32VfpScalarTags tags, ZcA32VfpCallSlot *out) {
    if (count <= 0 || kinds[0] < tags.f32) return false;
    if (abi32_a32_fpslot_reg(kinds[0]) >= 0) {
        for (int i = 0; i < count; i++) {
            int reg = abi32_a32_fpslot_reg(kinds[i]);
            out[i] = (ZcA32VfpCallSlot){reg >= 64 ? reg - 64 : reg, reg >= 64};
        }
        return true;
    }

    Abi32Arg args[ABI32_MAX_ARGS];
    Abi32Assign assigned;
    int n = count < ABI32_MAX_ARGS ? count : ABI32_MAX_ARGS;
    for (int i = 0; i < n; i++) {
        bool f32 = kinds[i] == tags.f32;
        if (!f32 && kinds[i] != tags.f64 &&
            (!tags.compat_f64_tags || kinds[i] < tags.f32)) return false;
        args[i] = (Abi32Arg){f32 ? ABI32_FP32 : ABI32_FP64, 0, 0};
    }
    if (abi32_assign(ABI32_ISA_AARCH32, args, n, 0, 0, &assigned) != 0) return false;
    for (int i = 0; i < count; i++) {
        Abi32LocKind kind = i < n ? assigned.locs[i].kind : ABI32_LOC_STACK;
        bool single = kind == ABI32_LOC_VFP_S;
        int lane = (single || kind == ABI32_LOC_VFP_D) ? assigned.locs[i].first : -1;
        out[i] = (ZcA32VfpCallSlot){lane, single};
    }
    return true;
}

/* Register ID understood by the AArch32 spill loaders, not a lane decision. */
static inline int zc_a32_vfp_call_reg(ZcA32VfpCallSlot slot) {
    return slot.lane < 0 ? -1 : slot.lane + (slot.single ? 64 : 0);
}

#endif
