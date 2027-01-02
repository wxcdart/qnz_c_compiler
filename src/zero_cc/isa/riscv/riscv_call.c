/* RISC-V direct calls: jal when the target is known to be in reach,
 * auipc+jalr otherwise (Sprint 1607). Shared by RV64 and RV32. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"

static bool riscv_call_in_jal_range(int64_t disp) {
    return disp >= -(1LL << 20) && disp < (1LL << 20);
}

void riscv_emit_call_offset(ZeroCCCompiler *c, size_t target) {
    int64_t disp = (int64_t)target - (int64_t)me_get_offset(c);
    if (riscv_call_in_jal_range(disp)) {
        riscv_emit_u32(c, rv64_J(1 /* ra */, (int32_t)disp));
        return;
    }
    int64_t hi = (disp + 0x800) >> 12;
    riscv_emit_u32(c, rv64_AUIPC(1, (uint32_t)hi));
    riscv_emit_u32(c, rv64_I(1, 1, 0, (int16_t)(disp - hi * 4096), 0x67));
}

/* The callee to patch directly, or NULL when the call needs a relocation
 * (external, not yet emitted, nested, or preemptible under PIC). */
static ZeroCCFunction *riscv_call_patch_target(ZeroCCCompiler *c, const char *func_name) {
    ZeroCCFunction *fn = func_name ? zero_cc_find_function_by_symbol(c, func_name) : NULL;
    if (c->opts.pic_mode && func_name && !zc_symbol_uses_pcrel_pic(c, func_name)) return NULL;
    if (!fn || fn->is_prototype || fn->is_nested || (fn->lto_defer && !fn->lto_lowered) ||
        (fn->is_clone && !fn->lto_lowered))
        return NULL;
    return fn;
}

void riscv64_emit_call(ZeroCCCompiler *c, const char *func_name) {
    /* Calls to code already emitted are patched here. Everything else takes
     * auipc+jalr + R_RISCV_CALL_PLT: the distance is not known until link. */
    ZeroCCFunction *fn = riscv_call_patch_target(c, func_name);
    size_t pos = me_get_offset(c);
    if (fn) {
        riscv_emit_call_offset(c, fn->text_offset);
    } else {
        riscv_emit_u32(c, rv64_AUIPC(1, 0));
        riscv_emit_u32(c, rv64_I(1, 1, 0, 0, 0x67));
        if (func_name && c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
            memset(r, 0, sizeof(*r));
            r->text_patch_offset = pos;
            snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", func_name);
            r->is_call = true;
        } else if (func_name) {
            zero_cc_reloc_overflow_note(c);
        }
    }
    zc_rv32_softfp_after_call(c);
}
