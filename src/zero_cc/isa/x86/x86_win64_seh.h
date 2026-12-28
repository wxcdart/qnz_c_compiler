/* Machine Win64 prologue and epilogue used by PE -fseh. */
#ifndef ZERO_CC_X86_WIN64_SEH_H
#define ZERO_CC_X86_WIN64_SEH_H

#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"

static inline bool zc_win64_seh(const ZeroCCCompiler *c) {
    return c->is_win64_abi && c->emit_seh && !c->asm_st.emit;
}

static inline bool zc_win64_seh_realign(const ZeroCCCompiler *c) {
    return zc_win64_seh(c) && c->lowering.frame_align > 16;
}

enum {
    ZC_WIN64_SEH_GPR_RESERVE = 64,
    ZC_WIN64_SEH_SAVE_RESERVE = 64 + 10 * 16,
    ZC_WIN64_SEH_MAX_FIXED = 240
};

/* Bytes below the frame pointer that hold callee-saved GPRs.  Win64 saves
 * seven (rbx, rsi, rdi, r12-r15), two more than the SysV backend value, so
 * locals and temporaries of an ms_abi function must start lower. */
static inline int zc_csr_save_bytes(const ZeroCCCompiler *c, bool ms_fn) {
    int bytes = BE(c)->callee_save_frame_reserve;
    if (c->tgt.isa == ISA_X86_64 && (ms_fn || c->is_win64_abi)) {
        const ISACallingConvention *conv = x86_64_get_win64_conv();
        int last = conv->callee_save_slot_offsets[conv->callee_saved_gpr_count - 1];
        if (last > bytes) bytes = last;
    }
    return bytes;
}

static inline int zc_function_frame_reserve(const ZeroCCCompiler *c, bool ms_fn) {
    return zc_win64_seh(c) ? ZC_WIN64_SEH_SAVE_RESERVE : zc_csr_save_bytes(c, ms_fn);
}

/* The fixed top area covers all nonvolatile saves. A function that never
 * acquired a local slot can drop the unused reserved region. */
static inline int zc_frame_spill_reserve(ZeroCCCompiler *c, bool ms_fn, bool save_xmm) {
    if (!zc_win64_seh(c)) return zc_csr_save_bytes(c, ms_fn);
    c->lowering.seh_save_xmm = save_xmm;
    if (save_xmm) return ZC_WIN64_SEH_SAVE_RESERVE;
    if (c->loc.stack_frame == ZC_WIN64_SEH_SAVE_RESERVE) c->loc.stack_frame = 0;
    return ZC_WIN64_SEH_GPR_RESERVE;
}

static inline int zc_seh_csr_base(const ZeroCCCompiler *c) {
    return zc_win64_seh(c) ? BE(c)->fp_reg : zero_cc_frame_base_reg(c);
}

static inline int32_t zc_seh_csr_disp(const ZeroCCCompiler *c, int32_t slot) {
    return zc_win64_seh(c) ? -slot : zero_cc_frame_disp(c, -slot);
}

static inline void x86_win64_touch_sp(ZeroCCCompiler *c) {
    me_emit_u8(c, 0x80); me_emit_u8(c, 0x3C); me_emit_u8(c, 0x24); me_emit_u8(c, 0);
}

static inline void x86_emit_win64_body_align(ZeroCCCompiler *c) {
    me_emit_u8(c, 0x48); me_emit_u8(c, 0x81); me_emit_u8(c, 0xE4);
    me_emit_u32(c, (uint32_t)(-c->lowering.frame_align)); /* and rsp,-N */
    me_emit_u8(c, 0x80); me_emit_u8(c, 0x3C); me_emit_u8(c, 0x24); me_emit_u8(c, 0);
}

static inline void x86_win64_alloc_stack(ZeroCCCompiler *c, size_t alloc) {
    if (alloc >= 4096) {
        /* Touch each intervening page in descending address order. Keep
         * the probe size fixed so large frames fit the 8-bit prologue
         * length. RAX and R11 are volatile and not incoming parameters. */
        me_emit_u8(c, 0x48); me_emit_u8(c, 0x89); me_emit_u8(c, 0xE0); /* mov rax,rsp */
        me_emit_u8(c, 0x41); me_emit_u8(c, 0xBB); /* mov r11d,count */
        me_emit_u32(c, (uint32_t)(alloc / 4096));
        size_t loop = me_get_offset(c);
        me_emit_u8(c, 0x48); me_emit_u8(c, 0x2D); me_emit_u32(c, 4096); /* sub rax,4096 */
        me_emit_u8(c, 0x80); me_emit_u8(c, 0x38); me_emit_u8(c, 0); /* cmp byte [rax],0 */
        me_emit_u8(c, 0x41); me_emit_u8(c, 0xFF); me_emit_u8(c, 0xCB); /* dec r11d */
        me_emit_u8(c, 0x75); /* jne loop */
        me_emit_u8(c, (uint8_t)(-(int)(me_get_offset(c) + 1 - loop)));
        if (alloc % 4096) {
            /* Touch the last partial page as well. */
            me_emit_u8(c, 0x80); me_emit_u8(c, 0xb8);
            me_emit_u32(c, (uint32_t)-(int32_t)(alloc % 4096));
            me_emit_u8(c, 0);
        }
    }
    if (alloc > 0) {
        me_emit_u8(c, 0x48); me_emit_u8(c, 0x81); me_emit_u8(c, 0xec);
        me_emit_u32(c, (uint32_t)alloc);
    }
}

static inline bool x86_emit_win64_seh_prologue(ZeroCCCompiler *c, size_t frame) {
    if (!zc_win64_seh(c)) return false;
    ZeroCCFunction *fn = &c->syms.functions[c->lowering.current_func_idx];
    ZeroCCSehPrologue *u = &fn->seh;
    *u = (ZeroCCSehPrologue){.start = me_get_offset(c)};
    if (frame > INT32_MAX) return false;
    u->recorded = true;
    if (c->lowering.is_frameless) return true;
    bool has_fp = zc_win64_seh_realign(c) || !c->lowering.omit_frame_pointer;
    size_t fixed = frame;
    if (has_fp) {
        me_emit_u8(c, 0x55); /* push rbp */
        u->push_rbp_end = me_get_offset(c) - u->start;
        if (fixed > ZC_WIN64_SEH_MAX_FIXED) fixed = ZC_WIN64_SEH_MAX_FIXED;
        u->body_allocation = (uint32_t)(frame - fixed);
    } else fixed = (size_t)c->lowering.frame_delta + 8;
    x86_win64_alloc_stack(c, fixed);
    if (fixed) {
        u->allocate_end = me_get_offset(c) - u->start;
        u->allocation = (uint32_t)fixed;
    }
    if (has_fp) {
        /* Point RBP at the saved caller RBP, not merely at an unwind
         * anchor near the bottom of the entire stack allocation. Treat
         * the remaining body area like alloca under that fixed frame. */
        x86_rm(c, 0x8d, X86_RBP, X86_RSP, (int32_t)fixed);
        u->frame_end = me_get_offset(c) - u->start;
        u->frame_offset = (uint8_t)fixed;
    }
    return true;
}

static inline void x86_win64_seh_body_stack(ZeroCCCompiler *c, const ZeroCCSehPrologue *u) {
    if (u->body_allocation) {
        /* The small fixed allocation may itself enter a new page. Touch
         * it before probing down from there, so no guard page is skipped. */
        x86_win64_touch_sp(c);
        x86_win64_alloc_stack(c, u->body_allocation);
        if (u->body_allocation < 4096 && zc_win64_seh_realign(c)) x86_win64_touch_sp(c);
    }
    if (zc_win64_seh_realign(c)) x86_emit_win64_body_align(c);
}

static inline void x86_win64_xmm_save(ZeroCCCompiler *c, ZeroCCSehPrologue *u) {
    if (!c->lowering.seh_save_xmm || !u->recorded) return;
    for (int r = 6; r <= 15; ++r) {
        int32_t disp = -ZC_WIN64_SEH_SAVE_RESERVE + 16 * (r - 6);
        uint32_t off = (uint32_t)(u->frame_offset + disp);
        x86_emit_vstore(c, r, zc_seh_csr_base(c), disp);
        size_t idx = u->xmm_count++;
        u->xmm_saves[idx].code_end = me_get_offset(c) - u->start;
        u->xmm_saves[idx].stack_offset = off;
        u->xmm_saves[idx].reg = (uint8_t)r;
    }
}

static inline void x86_win64_xmm_restore(ZeroCCCompiler *c) {
    if (!c->lowering.seh_save_xmm) return;
    const ZeroCCSehPrologue *u = &c->syms.functions[c->lowering.current_func_idx].seh;
    for (size_t i = 0; i < u->xmm_count; ++i) {
        x86_emit_vload(c, u->xmm_saves[i].reg, zc_seh_csr_base(c),
                      (int32_t)u->xmm_saves[i].stack_offset - u->frame_offset);
    }
}

static inline void x86_emit_win64_seh_leave(ZeroCCCompiler *c) {
    /* Recognized Win64 epilogue: LEA restores RSP, then POP and RET. */
    x86_rm(c, 0x8d, X86_RSP, X86_RBP, 0);
    me_emit_u8(c, 0x5d); /* pop rbp */
}

#endif
