/* ARMv6-M object emission: the code generator emits A32 words and they are
 * lowered here. A word with no lowering is a compile error, never a wrong
 * object. */
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/aarch32/armv6m_lower.h"
#include "zero_cc/semantic/diagnostics.h"

static void v6m_put(ZeroCCCompiler *c, const Armv6mSequence *s) {
    for (size_t i = 0; i < s->count; i++) thumb_emit_u16(c, s->hw[i]);
}

static void v6m_fail(ZeroCCCompiler *c, const char *what, uint32_t detail) {
    if (c->diag.had_error) return;
    const char *fn = c->lowering.current_func_idx < c->syms.function_count
                         ? c->syms.functions[c->lowering.current_func_idx].name : "?";
    diag_report_error_at_token(c, "function '%s': ARMv6-M cannot generate %s yet (0x%08x)",
                               fn, what, (unsigned)detail);
}

void aarch32_emit_as_v6m(ZeroCCCompiler *c, uint32_t insn) {
    Armv6mSequence s;
    if (zc_armv6m_lower(insn, &s)) v6m_put(c, &s);
    else v6m_fail(c, "this operation", insn);
}

void aarch32_v6m_slot(ZeroCCCompiler *c, unsigned cond, int64_t target_minus_here) {
    Armv6mSequence s;
    if (zc_armv6m_branch_slot(cond, (int32_t)target_minus_here, &s)) v6m_put(c, &s);
    else v6m_fail(c, "a branch this far", (uint32_t)target_minus_here);
}

/* rd = a link-time address from an inline literal word. Returns the word's
 * offset for its R_ARM_ABS32. No instruction here changes the flags. */
size_t aarch32_v6m_pool(ZeroCCCompiler *c, int rd) {
    unsigned r = (unsigned)rd & 15u, lo = r < 8 ? r : 0;
    if (r >= 8) thumb_emit_u16(c, 0xB401);                  /* push {r0} */
    bool pad = (me_get_offset(c) & 3u) != 0;
    thumb_emit_u16(c, (uint16_t)(0x4800u | (lo << 8) | (pad ? 1u : 0u))); /* ldr lo,[pc] */
    thumb_emit_u16(c, pad ? 0xE002 : 0xE001);               /* b past the word */
    if (pad) thumb_emit_u16(c, 0x46C0);                     /* nop */
    size_t word = me_get_offset(c);
    thumb_emit_u32(c, 0, 0);
    if (r >= 8) {
        thumb_emit_u16(c, (uint16_t)(0x4680u | (r & 7u)));  /* mov rd, r0 */
        thumb_emit_u16(c, 0xBC01);                          /* pop {r0} */
    }
    return word;
}

size_t aarch32_v6m_patch(ZeroCCCompiler *c, size_t at, size_t target) {
    if (at + 2 > c->out.text_section.length) return at;
    uint8_t *site = c->out.text_section.data + at;
    unsigned hw = site[0] | ((unsigned)site[1] << 8);
    /* The slot says which kind it is: B<inverse> first means conditional. */
    unsigned cond = (hw & 0xF000u) == 0xD000u ? ((hw >> 8) & 15u) ^ 1u : 14u;
    Armv6mSequence seq;
    if (!zc_armv6m_branch_slot(cond, (int32_t)((int64_t)target - (int64_t)at), &seq)) {
        v6m_fail(c, "a branch this far", (uint32_t)target);
        return at;
    }
    for (size_t k = 0; k < seq.count; k++) {
        site[2 * k] = (uint8_t)seq.hw[k];
        site[2 * k + 1] = (uint8_t)(seq.hw[k] >> 8);
    }
    return at;
}

void aarch32_v6m_lea_rodata(ZeroCCCompiler *c, int rd, size_t rodata_offset) {
    size_t word = aarch32_v6m_pool(c, rd);
    if (zc_str_reloc_room(c)) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = word;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = rd;
        c->out.str_reloc_count++;
    }
}
