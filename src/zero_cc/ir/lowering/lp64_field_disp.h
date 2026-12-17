#ifndef ZERO_CC_LP64_FIELD_DISP_H
#define ZERO_CC_LP64_FIELD_DISP_H

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/x86/x86_64_common.h"

/* Backend-private operand for the proven struct loop. Set after generic IR
 * optimization; never an input format or a new IR opcode. */
#define ZC_LP64_FIELD_DISP (-1)

static inline bool zc_lp64_field_operand(const Instr *in) {
    return in->imm == ZC_LP64_FIELD_DISP &&
        (((in->op == OP_DEREF || in->op == OP_STORE_64) && in->imm64 == 8) ||
         ((in->op == OP_LOAD_32 || in->op == OP_STORE_32) && (in->imm64 == 16 || in->imm64 == 20)));
}

static inline bool zc_lp64_emit_field(ZeroCCCompiler *c, const Instr *in, int dst,
                                      int s1, int s2, FILE *out) {
    if (!zc_lp64_field_operand(in)) return false;
    const bool store = in->op == OP_STORE_32 || in->op == OP_STORE_64;
    const bool wide = in->op == OP_DEREF || in->op == OP_STORE_64;
    const int reg = store ? s1 : dst, base = store ? s2 : s1, off = (int)in->imm64;
    if (c->tgt.isa == ISA_X86_64) {
        if (out) {
            static const char *const r32[] = {
                "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
                "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"
            };
            const char *r = wide ? BE(c)->core.get_hw_reg_name(reg) : r32[reg];
            const char *b = BE(c)->core.get_hw_reg_name(base);
            if (store) fprintf(out, "\tmov%c\t%%%s,%d(%%%s)\n", wide ? 'q' : 'l', r, off, b);
            else fprintf(out, "\tmov%c\t%d(%%%s),%%%s\n", wide ? 'q' : 'l', off, b, r);
        } else {
            x86_rex(c, wide, (reg >> 3) & 1, 0, (base >> 3) & 1);
            me_emit_u8(c, store ? 0x89 : 0x8b);
            x86_modrm(c, 1, reg & 7, base & 7);
            if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
            me_emit_u8(c, (uint8_t)off);
        }
    } else if (c->tgt.isa == ISA_AARCH64) {
        if (out) {
            fprintf(out, "\t%s\t%c%d, [%s, #%d]\n", store ? "str" : "ldr", wide ? 'x' : 'w',
                    reg, BE(c)->core.get_hw_reg_name(base), off);
        } else {
            const unsigned size_shift = wide ? 3 : 2;
            uint32_t op = (wide ? 0xf9000000u : 0xb9000000u) | (store ? 0 : 0x00400000u);
            arm64_emit_u32(c, op | ((uint32_t)(off >> size_shift) << 10) |
                           ((base & 31) << 5) | (reg & 31));
        }
    } else if (c->tgt.isa == ISA_RISCV64) {
        if (out) {
            fprintf(out, "\t%s\t%s, %d(%s)\n", store ? (wide ? "sd" : "sw") : (wide ? "ld" : "lw"),
                    BE(c)->core.get_hw_reg_name(reg), off, BE(c)->core.get_hw_reg_name(base));
        } else {
            int f3 = wide ? 3 : 2;
            riscv_emit_u32(c, store ? rv64_S(RV_REG(base), RV_REG(reg), f3, off, 0x23)
                                    : rv64_I(RV_REG(reg), RV_REG(base), f3, off, 0x03));
        }
    } else return false;
    return true;
}

/* The generic lookup returns a default register for spills or missing
 * intervals. A combined load cannot use that fallback. */
static inline int zc_a64_struct_mapped_gpr(RegAllocator *ra, int temp) {
    if ((unsigned)temp >= 65536 || zc_temp_is_vreg((uint32_t)temp)) return -1;
    int idx = ra->temp_to_interval[temp];
    if (idx < 0 || (size_t)idx >= ra->interval_count) return -1;
    const LiveInterval *iv = &ra->intervals[idx];
    return iv->is_spilled || iv->reg_class != REG_CLASS_GPR ? -1 : iv->assigned_reg;
}

/* Only the closed struct loop stamps this private +8 field operand. Pair
 * its adjacent 0/8 reads after allocation, with no writeback and no new
 * alignment requirement: each LDP element has the original 8-byte width.
 * Leaving IR intact keeps both def/use intervals and strict AOT checking. */
static inline bool zc_a64_struct_ldp(ZeroCCCompiler *c, const Instr *hi,
                                      const Instr *lo, FILE *out) {
    if (c->tgt.isa != ISA_AARCH64 || c->dwarf.enabled ||
        hi->op != OP_DEREF || hi->imm != ZC_LP64_FIELD_DISP || hi->imm64 != 8 ||
        lo->op != OP_DEREF || lo->imm || lo->imm64 || hi->width || lo->width ||
        hi->temp_src1 == TEMP_NONE || hi->temp_src1 != lo->temp_src1 ||
        hi->temp_src2 != TEMP_NONE || lo->temp_src2 != TEMP_NONE ||
        hi->temp_dest == TEMP_NONE || lo->temp_dest == TEMP_NONE) return false;
    RegAllocator *ra = &c->regalloc;
    int x = zc_a64_struct_mapped_gpr(ra, lo->temp_dest);
    int y = zc_a64_struct_mapped_gpr(ra, hi->temp_dest);
    int base = zc_a64_struct_mapped_gpr(ra, hi->temp_src1);
    if ((unsigned)x >= 31 || (unsigned)y >= 31 || (unsigned)base >= 31 ||
        x == y || x == base || y == base) return false;
    if (out) fprintf(out, "\tldp\tx%d, x%d, [x%d]\n", x, y, base);
    else arm64_emit_u32(c, 0xa9400000u | ((unsigned)y << 10) | ((unsigned)base << 5) | (unsigned)x);
    return true;
}

#endif
