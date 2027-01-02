/* ARMv6-M object emission: the code generator emits A32 words and they are
 * lowered here. A word with no lowering is a compile error, never a wrong
 * object. */
#include <string.h>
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

static void v6m_word(ZeroCCCompiler *c, uint32_t insn) {
    Armv6mSequence s;
    if (zc_armv6m_lower(insn, c->tgt.v6m_unaligned, &s)) v6m_put(c, &s);
    else v6m_fail(c, "this operation", insn);
}

/* ZeroCC's own 64-bit helpers have no ARMv6-M build; the libgcc ones take the
 * same arguments and return in the same registers. */
const char *aarch32_v6m_helper(const char *name) {
    static const char *const map[][2] = {
        {"zc_udiv64", "__udivdi3"}, {"zc_sdiv64", "__divdi3"},
        {"zc_umod64", "__umoddi3"}, {"zc_smod64", "__moddi3"},
        {"zc_shl64", "__ashldi3"}, {"zc_shr64", "__lshrdi3"},
        {"zc_sar64", "__ashrdi3"}};
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (strcmp(name, map[i][0]) == 0) return map[i][1];
    return name;
}

/* A divide or long multiply in the middle of A32 code: call the helper and
 * leave every other register and the flags as the A32 instruction would.
 * `hi` is -1 for a single result; `widen` extends both operands to 64 bits
 * (0 none, 1 zero, 2 sign). */
static void v6m_helper_op(ZeroCCCompiler *c, const char *name, int lo, int hi,
                          unsigned a, unsigned b, int widen) {
    if (a >= 13 && a != 14) { v6m_fail(c, "this operand", a); return; }
    if (b >= 13 && b != 14) { v6m_fail(c, "this operand", b); return; }
    v6m_word(c, 0xE92D503Fu);            /* push {r0-r5, r12, lr} */
    v6m_word(c, 0xE52D0004u | (b << 12)); /* push {b}; push {a} */
    v6m_word(c, 0xE52D0004u | (a << 12));
    v6m_word(c, 0xE49D0004u);            /* pop {r0} */
    if (widen) {
        v6m_word(c, 0xE49D2004u);        /* pop {r2} */
        if (widen == 2) {
            thumb_emit_u16(c, 0x17C1);   /* asrs r1, r0, #31 */
            thumb_emit_u16(c, 0x17D3);   /* asrs r3, r2, #31 */
        } else {
            thumb_emit_u16(c, 0x2100);   /* movs r1, #0 */
            thumb_emit_u16(c, 0x2300);   /* movs r3, #0 */
        }
    } else {
        v6m_word(c, 0xE49D1004u);        /* pop {r1} */
    }
    thumb_emit_u32(c, 0xF3EF, 0x8400);   /* mrs r4, apsr */
    aarch32_emit_call(c, name);
    thumb_emit_u32(c, 0xF384, 0x8800);   /* msr apsr, r4 */
    /* A saved register gets its result in the stack slot it pops from. */
    int dst[2] = {lo, hi};
    for (int k = 0; k < 2; k++) {
        int d = dst[k];
        if (d < 0) continue;
        int slot = d <= 5 ? d : d == 12 ? 6 : d == 14 ? 7 : -1;
        if (slot >= 0)
            thumb_emit_u16(c, (uint16_t)(0x9000 | (k << 8) | slot)); /* str rk,[sp] */
        else
            thumb_emit_u16(c, (uint16_t)(0x4600 | ((d & 8) << 4) | (k << 3) | (d & 7)));
    }
    v6m_word(c, 0xE8BD503Fu);            /* pop {r0-r5, r12, lr} */
}

void aarch32_emit_as_v6m(ZeroCCCompiler *c, uint32_t insn) {
    unsigned hi = (insn >> 16) & 15u, lo = (insn >> 12) & 15u;
    unsigned rs = (insn >> 8) & 15u, rm = insn & 15u;
    if ((insn & 0xFFD0F0F0u) == 0xE710F010u) { /* SDIV, UDIV: Rd is `hi` */
        v6m_helper_op(c, insn & 0x00200000u ? "__aeabi_uidiv" : "__aeabi_idiv",
                      (int)hi, -1, rm, rs, 0);
        return;
    }
    if ((insn & 0xFFB000F0u) == 0xE0800090u) { /* UMULL, SMULL */
        v6m_helper_op(c, "__aeabi_lmul", (int)lo, (int)hi, rm, rs,
                      insn & 0x00400000u ? 2 : 1);
        return;
    }
    Armv6mSequence s;
    if (zc_armv6m_lower(insn, c->tgt.v6m_unaligned, &s)) v6m_put(c, &s);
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
