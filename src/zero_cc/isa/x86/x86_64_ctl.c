/* x86-64 jump, call, stack-guard, param-save and variadic emitters (MC + text-asm twins) */
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"
#include "zero_cc/isa/x86/x86_win64_seh.h"
#include "zero_cc/ir/abi_classify.h"

size_t x86_emit_jmp(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0xE9);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);  /* placeholder for rel32 patch */
    /* Record this patch for later resolution */
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JMP */
void x86_emit_jmp_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjmp\t%s\n", label);
}

size_t x86_emit_jeq(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x84);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JEQ */
void x86_emit_jeq_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tje\t%s\n", label);
}

size_t x86_emit_jne(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x85);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JNE */
void x86_emit_jne_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjne\t%s\n", label);
}

size_t x86_emit_jlt(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x8C);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JLT */
void x86_emit_jlt_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjl\t%s\n", label);
}

size_t x86_emit_jle(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x8E);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JLE */
void x86_emit_jle_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjle\t%s\n", label);
}

size_t x86_emit_jgt(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x8F);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JGT */
void x86_emit_jgt_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjg\t%s\n", label);
}

size_t x86_emit_jge(ZeroCCCompiler *c, const char *label) {
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x8D);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* JGE */
void x86_emit_jge_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjge\t%s\n", label);
}

/* Conditional jump with explicit condition code */
size_t x86_emit_jcond(ZeroCCCompiler *c, int cond, const char *label) {
    /* Condition code mapping: CC_LT=0, CC_LE=1, CC_GT=2, CC_GE=3, CC_EQ=4,
     * CC_NE=5, unsigned relational 6-9 (Sprint 525). */
    static const uint8_t jcc_codes[] = {0x8C, 0x8E, 0x8F, 0x8D, 0x84, 0x85,
                                        0x82, 0x86, 0x87, 0x83};
    /* 0x8C=jl 0x8E=jle 0x8F=jg 0x8D=jge 0x84=je 0x85=jne (Sprint 491: the
     * LE/GE entries were swapped; the opcode had no producers before the
     * compare/branch fusion, so the table was never executed).
     * 0x82=jb 0x86=jbe 0x87=ja 0x83=jae. */

    if (cond < 0 || cond > 9) {
        fprintf(stderr, "Invalid condition code in x86_emit_jcond: %d\n", cond);
        abort();
    }

    me_emit_u8(c, 0x0F);
    me_emit_u8(c, jcc_codes[cond]);
    size_t patch_pos = me_get_offset(c);  /* rel32 field */
    me_emit_u32(c, 0);
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
    return patch_pos;
}

/* Function call - direct call with relative offset */
void x86_emit_call(ZeroCCCompiler *c, const char *fn_name) {
    ZeroCCFunction *fn = zero_cc_find_function_by_symbol(c, fn_name);
    bool is_external = (!fn || fn->is_prototype);

    /* In JIT mode there is no linker/PLT, and the code image is mmap'd far
     * from external libraries, so a relative `call rel32` cannot reach an
     * external function >2GB away (the int32 offset overflows). Emit an
     * absolute call (`mov r11, imm64; call *r11`) for external calls in JIT
     * mode; the 8-byte imm64 is patched with the resolved address at load
     * time (is_abs_call reloc). Internal calls stay relative (near the call
     * site). AOT objects keep the relative call + R_X86_64_PLT32 (the host
     * linker uses the PLT for far targets). */
    if (is_external && c->jit.mode) {
        me_emit_u8(c, 0x49);              /* REX.WR */
        me_emit_u8(c, 0xBB);              /* mov r11, imm64 */
        size_t patch_pos = me_get_offset(c);
        me_emit_u64(c, 0);                /* placeholder target address (8 bytes) */
        me_emit_u8(c, 0x41);              /* REX.B */
        me_emit_u8(c, 0xFF);              /* call *r/m64 */
        me_emit_u8(c, 0xD3);              /* r11 (scratch_reg2) */
        if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
            r->text_patch_offset = patch_pos;
            snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", fn_name);
            r->is_call = false;
            r->is_abs_call = true;
        } else {
            zero_cc_reloc_overflow_note(c);
        }
        return;
    }

    /* Relative call (E8 rel32): internal calls always; external calls in AOT
     * mode, where the host linker patches the PLT entry. */
    me_emit_u8(c, 0xE8);
    size_t patch_pos = me_get_offset(c);

    /* Emit placeholder offset (0 for external, calculated for internal) */
    int32_t rel = 0;
    if (fn && !fn->is_prototype && (!fn->lto_defer || fn->lto_lowered)) {
        rel = (int32_t)(fn->text_offset - (patch_pos + 4));
    }
    me_emit_u32(c, (uint32_t)rel);

    /* Add relocation entry for linker to patch. The cap must be the full
     * array size (ZERO_CC_MAX_RELOCS), matching every other reloc-emitting
     * site: the shared c->out.relocs array also receives data relocations
     * (OP_MOV_GLOBAL etc.), so a small hardcoded cap silently drops call
     * relocations once a TU accumulates enough of them — leaving `call +0`
     * instructions that skip the callee's body (Sprint 49: zero_rt printf
     * segfault root cause). */
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = patch_pos;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", fn_name);
        r->is_call = true;
        /* For external functions, linker will use PLT; for internal, it's a direct call */
    } else {
        zero_cc_reloc_overflow_note(c);
    }
}

void x86_emit_tail_jmp(ZeroCCCompiler *c, const char *fn_name) {
    ZeroCCFunction *fn = zero_cc_find_function_by_symbol(c, fn_name);
    bool is_external = (!fn || fn->is_prototype);

    if (is_external && c->jit.mode) {
        me_emit_u8(c, 0x49);              /* REX.WR */
        me_emit_u8(c, 0xBB);              /* mov r11, imm64 */
        size_t patch_pos = me_get_offset(c);
        me_emit_u64(c, 0);                /* placeholder target address (8 bytes) */
        me_emit_u8(c, 0x41);              /* REX.B */
        me_emit_u8(c, 0xFF);              /* jmp *r/m64 */
        me_emit_u8(c, 0xE3);              /* r11 (scratch_reg2) */
        if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
            r->text_patch_offset = patch_pos;
            snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", fn_name);
            r->is_call = false;
            r->is_abs_call = true;
        } else {
            zero_cc_reloc_overflow_note(c);
        }
        return;
    }

    /* Relative jump (E9 rel32) */
    me_emit_u8(c, 0xE9);
    size_t patch_pos = me_get_offset(c);

    int32_t rel = 0;
    if (fn && !fn->is_prototype && (!fn->lto_defer || fn->lto_lowered)) {
        rel = (int32_t)(fn->text_offset - (patch_pos + 4));
    }
    me_emit_u32(c, (uint32_t)rel);

    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = patch_pos;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", fn_name);
        r->is_call = true;
        r->is_tls = false;
    } else {
        zero_cc_reloc_overflow_note(c);
    }
}

void x86_emit_stack_guard_init(ZeroCCCompiler *c, int32_t slot_off) {
    /* mov %fs:40, %r11: 64 4c 8b 1c 25 28 00 00 00 */
    const uint8_t fs_load_r11[] = {0x64, 0x4c, 0x8b, 0x1c, 0x25, 0x28, 0x00, 0x00, 0x00};
    me_emit_bytes(c, fs_load_r11, sizeof(fs_load_r11));
    int base_reg = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    x86_emit_store(c, X86_R11, base_reg, disp);
    /* xor %r11, %r11: 4d 31 db */
    const uint8_t xor_r11[] = {0x4d, 0x31, 0xdb};
    me_emit_bytes(c, xor_r11, sizeof(xor_r11));
}

void x86_emit_stack_guard_init_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    fprintf(out, "\tmovq\t%%fs:40, %%r11\n");
    fprintf(out, "\tmovq\t%%r11, %d(%%%s)\n", (int)disp, base_name);
    fprintf(out, "\txorq\t%%r11, %%r11\n");
}

void x86_emit_stack_guard_check(ZeroCCCompiler *c, int32_t slot_off) {
    int base_reg = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    x86_emit_load(c, X86_R11, base_reg, disp);
    /* sub %fs:40, %r11: 64 4c 2b 1c 25 28 00 00 00 */
    const uint8_t fs_sub_r11[] = {0x64, 0x4c, 0x2b, 0x1c, 0x25, 0x28, 0x00, 0x00, 0x00};
    me_emit_bytes(c, fs_sub_r11, sizeof(fs_sub_r11));
    /* je .Lok (over the call to __stack_chk_fail) */
    me_emit_u8(c, 0x74); /* je rel8 */
    size_t patch_jump = me_get_offset(c);
    me_emit_u8(c, 0); /* placeholder */
    x86_emit_call(c, "__stack_chk_fail");
    size_t end_pos = me_get_offset(c);
    int8_t disp8 = (int8_t)(end_pos - (patch_jump + 1));
    c->out.text_section.data[patch_jump] = (uint8_t)disp8;
}

void x86_emit_stack_guard_check_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    size_t fn_idx = c->lowering.current_func_idx;
    fprintf(out, "\tmovq\t%d(%%%s), %%r11\n", (int)disp, base_name);
    fprintf(out, "\tsubq\t%%fs:40, %%r11\n");
    fprintf(out, "\tje\t.LSP_ok_%zu\n", fn_idx);
    fprintf(out, "\tcall\t__stack_chk_fail\n");
    fprintf(out, ".LSP_ok_%zu:\n", fn_idx);
}

/* call [reg] - call through register */
void x86_emit_call_reg(ZeroCCCompiler *c, int reg) {
    x86_rex(c, 1, 0, 0, (reg >> 3) & 1);
    me_emit_u8(c, 0xff);
    x86_modrm(c, 3, 2, reg & 7); /* call r/m64 */
}

/* jmp [reg] - indirect jump through register */
void x86_emit_jmp_reg(ZeroCCCompiler *c, int reg) {
    x86_rex(c, 1, 0, 0, (reg >> 3) & 1);
    me_emit_u8(c, 0xff);
    x86_modrm(c, 3, 4, reg & 7); /* jmp r/m64 */
}

/* Body-time stack allocations have their own runtime size. Probe with
 * volatile scratch, preserving live values and the fixed RBP anchor. */
static void x86_emit_win64_probe_dynamic(ZeroCCCompiler *c, int size_reg) {
    me_emit_u8(c, 0x50); /* push rax */
    me_emit_u8(c, 0x41); me_emit_u8(c, 0x53); /* push r11 */
    x86_mov_rr(c, X86_RAX, size_reg);
    x86_rm(c, 0x8d, X86_R11, X86_RSP, 16); /* lea r11,[rsp+16] */
    me_emit_u8(c, 0x49); me_emit_u8(c, 0x29); me_emit_u8(c, 0xc3); /* sub r11,rax */
    x86_rm(c, 0x8d, X86_RAX, X86_RSP, 16); /* lea rax,[rsp+16] */
    size_t loop = me_get_offset(c);
    me_emit_u8(c, 0x48); me_emit_u8(c, 0x2d); me_emit_u32(c, 4096); /* sub rax,4096 */
    me_emit_u8(c, 0x4c); me_emit_u8(c, 0x39); me_emit_u8(c, 0xd8); /* cmp rax,r11 */
    me_emit_u8(c, 0x72); me_emit_u8(c, 5); /* jb final */
    me_emit_u8(c, 0x80); me_emit_u8(c, 0x38); me_emit_u8(c, 0); /* cmp byte [rax],0 */
    me_emit_u8(c, 0xeb); me_emit_u8(c, (uint8_t)(-(int)(me_get_offset(c) + 1 - loop)));
    me_emit_u8(c, 0x41); me_emit_u8(c, 0x80); me_emit_u8(c, 0x3b); me_emit_u8(c, 0);
    me_emit_u8(c, 0x41); me_emit_u8(c, 0x5b); /* pop r11 */
    me_emit_u8(c, 0x58); /* pop rax */
}

void x86_emit_vla_alloc(ZeroCCCompiler *c, int dst_reg, int size_reg) {
    int32_t sp_disp = c->lowering.vla.cur_sp_slot_disp;
    if (sp_disp != 0) {
        /* cmpq $0, sp_disp(%rbp): 48 83 BD <disp32> 00 (8B) */
        me_emit_u8(c, 0x48);
        me_emit_u8(c, 0x83);
        me_emit_u8(c, 0xBD);
        me_emit_u32(c, (uint32_t)sp_disp);
        me_emit_u8(c, 0x00);
        /* jne .Lrestore (+9B): 75 09 (2B) */
        me_emit_u8(c, 0x75);
        me_emit_u8(c, 0x09);
        /* movq %rsp, sp_disp(%rbp): 48 89 A5 <disp32> (7B) */
        me_emit_u8(c, 0x48);
        me_emit_u8(c, 0x89);
        me_emit_u8(c, 0xA5);
        me_emit_u32(c, (uint32_t)sp_disp);
        /* jmp .Lalloc (+7B): EB 07 (2B) */
        me_emit_u8(c, 0xEB);
        me_emit_u8(c, 0x07);
        /* .Lrestore: movq sp_disp(%rbp), %rsp: 48 8B A5 <disp32> (7B) */
        me_emit_u8(c, 0x48);
        me_emit_u8(c, 0x8B);
        me_emit_u8(c, 0xA5);
        me_emit_u32(c, (uint32_t)sp_disp);
    }
    if (zc_win64_seh(c)) x86_emit_win64_probe_dynamic(c, size_reg);
    /* sub rsp, size_reg: 48 29 /r */
    x86_rex(c, 1, (size_reg >> 3) & 1, 0, 0);
    me_emit_u8(c, 0x29);
    x86_modrm(c, 3, size_reg & 7, X86_RSP);
    /* mov dst_reg, rsp: 48 89 /r */
    x86_mov_rr(c, dst_reg, X86_RSP);
}

/* VLA_ALLOC */
void x86_emit_vla_alloc_asm(ZeroCCCompiler *c, int dst, int size, FILE *out) {
    static int vla_lbl_seq = 0;
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *size_name = BE(c)->core.get_hw_reg_name(size);
    int32_t sp_disp = c->lowering.vla.cur_sp_slot_disp;
    if (sp_disp != 0) {
        int seq = ++vla_lbl_seq;
        fprintf(out, "\tcmpq\t$0,%d(%%rbp)\n", (int)sp_disp);
        fprintf(out, "\tjne\t.Lvla_rst_%d\n", seq);
        fprintf(out, "\tmovq\t%%rsp,%d(%%rbp)\n", (int)sp_disp);
        fprintf(out, "\tjmp\t.Lvla_alc_%d\n", seq);
        fprintf(out, ".Lvla_rst_%d:\n", seq);
        fprintf(out, "\tmovq\t%d(%%rbp),%%rsp\n", (int)sp_disp);
        fprintf(out, ".Lvla_alc_%d:\n", seq);
    }
    fprintf(out, "\tsubq\t%%%s,%%rsp\n", size_name);
    fprintf(out, "\tmovq\t%%rsp,%%%s\n", dst_name);
}

/* Parameter spilling: integer register to stack */
void x86_emit_param_save_int(ZeroCCCompiler *c, int reg_idx, int32_t offset) {
    /* mov base,disp <- reg; base = FP (or SP with delta, Option 4) */
    if (reg_idx >= 0 && reg_idx < BE(c)->conv->int_arg_reg_count) {
        int reg = BE(c)->conv->int_arg_regs[reg_idx];
        x86_rm(c, 0x89, reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -offset));
    }
}

/* PARAM_SAVE_INT: save incoming integer parameter to -offset(%%rbp) (or SP+delta) */
void x86_emit_param_save_int_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, FILE *out) {
    if (reg_idx >= 0 && reg_idx < BE(c)->conv->int_arg_reg_count) {
        int reg = BE(c)->conv->int_arg_regs[reg_idx];
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
        fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", reg_name,
                (int)zero_cc_frame_disp(c, -offset), base_name);
    }
}

/* Parameter spilling: float register (XMM) to stack */
void x86_emit_param_save_fp(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single) {
    if (reg_idx < 0 || reg_idx >= 8) return;
    int base = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -offset);
    if (is_single == 5) {
        /* _Float16 parameter (gcc xmm ABI): store the low 16 bits of the
         * incoming XMM register - the binary16 pattern - into the
         * parameter's 2-byte frame slot (pextrw word 0). */
        x86_xmm_lane_mem(c, true, 0x15, reg_idx, base, disp, 0);
        return;
    }
    if (is_single == 4) {
        /* whole 512-bit vector parameter (SysV __m512 in a ZMM register) */
        x86_emit_v512_store(c, reg_idx, base, disp);
        return;
    }
    if (is_single == 3) {
        /* whole 256-bit vector parameter (SysV __m256 in a YMM register) */
        x86_emit_v256_store(c, reg_idx, base, disp);
        return;
    }
    if (is_single == 2) {
        /* whole 128-bit vector parameter (SysV __m128 in an XMM register) */
        x86_emit_vstore(c, reg_idx, base, disp);
        return;
    }
    if (is_single) {
        /* Sprint 115m: single-precision params are saved RAW - the low 32
         * bits of the incoming register ARE the ABI float pattern. x86 keeps
         * scalar floats as doubles in registers, so the old narrowing store
         * (vstoress = cvttsd2ss + movss) interpreted the low-32 float as a
         * model double and destroyed the value an external caller (glibc
         * csinf/sinf) placed in the register. */
        x86_emit_vstoress_raw(c, reg_idx, base, disp);
    } else {
        x86_emit_store_fp(c, reg_idx, base, disp);
    }
}

/* PARAM_SAVE_FP: save incoming FP parameter d0..d7 to -offset(%rbp) (or SP+delta) */
void x86_emit_param_save_fp_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single, FILE *out) {
    if (reg_idx >= 0 && reg_idx < 8) {
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
        int32_t disp = zero_cc_frame_disp(c, -offset);
        if (is_single == 5) {
            /* _Float16 parameter (gcc xmm ABI): low 16 bits of the XMM
             * register (the binary16 pattern) into the 2-byte slot. */
            fprintf(out, "\tpextrw\t$0,%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single == 4) {
            fprintf(out, "\tvmovups\t%%zmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single == 3) {
            fprintf(out, "\tvmovups\t%%ymm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single == 2) {
            fprintf(out, "\tmovups\t%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single) {
            /* Sprint 115m: raw low-32 store - the incoming register's low
             * 32 bits ARE the ABI float pattern (no cvtsd2ss narrow). */
            fprintf(out, "\tmovss\t%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else {
            fprintf(out, "\tmovsd\t%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        }
    }
}

/* Variadic spill: spill remaining integer registers for va_start */
void x86_emit_variadic_spill(ZeroCCCompiler *c, int param_count, int32_t base_offset) {
    (void)param_count;
    if (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count &&
        c->syms.functions[c->lowering.current_func_idx].is_ms_abi) {
        static const uint8_t ms_regs[4] = {1, 2, 8, 9}; /* rcx, rdx, r8, r9 */
        for (int i = 0; i < 4; i++) {
            x86_rm(c, 0x89, ms_regs[i], X86_RBP, 16 + i * 8);
        }
        return;
    }
    /* Save area (16 8-byte slots above the locals; see the variadic spill
     * reservation in zero_cc_lower_ast): slots 0..5 = rdi rsi rdx rcx r8
     * r9, slots 6..13 = lower 64 bits of xmm0..xmm7. All registers are
     * spilled unconditionally - va_start points the streams just past the
     * slots consumed by named parameters. The FP spill is what makes
     * va_arg(ap, float/double) work: without it the xmm arg regs were never
     * copied into the va area and va_arg read stale stack memory. */
    static const uint8_t arg_regs[6] = {7, 6, 2, 1, 8, 9}; /* rdi rsi rdx rcx r8 r9 */
    int base = zero_cc_frame_base_reg(c);
    int gp_regs = BE(c)->conv->int_arg_reg_count;
    int fp_regs = BE(c)->conv->fp_arg_reg_count;
    for (int i = 0; i < gp_regs; i++) {
        x86_rm(c, 0x89, arg_regs[i], base, zero_cc_frame_disp(c, -(base_offset + (int32_t)i * 8)));
    }
    for (int i = 0; i < fp_regs; i++) {
        x86_emit_store_fp(c, i, base, zero_cc_frame_disp(c, -(base_offset + (int32_t)(gp_regs + i) * 8)));
    }
    if (!c->is_win64_abi && fp_regs == 8) {
        /* Full 16-byte xmm copies for va_arg(ap, __m128): slot i lives at
         * fp_end - 16*(8-i), fp_end = -(base_offset + (gp_regs+fp_regs)*8). */
        for (int i = 0; i < fp_regs; i++) {
            x86_emit_vstore(c, i, base, zero_cc_frame_disp(c, -(base_offset + (gp_regs + fp_regs) * 8 + 16 * (8 - i))));
        }
    }
}

/* VARIADIC_SPILL: spill remaining integer registers for va_start */
void x86_emit_variadic_spill_asm(ZeroCCCompiler *c, int param_count, int32_t base_offset, FILE *out) {
    (void)param_count;
    if (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count &&
        c->syms.functions[c->lowering.current_func_idx].is_ms_abi) {
        static const char *ms_regs[4] = {"rcx", "rdx", "r8", "r9"};
        for (int i = 0; i < 4; i++) {
            fprintf(out, "\tmovq\t%%%s, %d(%%rbp)\n", ms_regs[i], 16 + i * 8);
        }
        return;
    }
    /* Mirror x86_emit_variadic_spill (MC path): spill ALL arg registers into
     * the 16-slot save area - integer regs first, then FP regs (lower 64
     * bits via movsd). va_start points the streams just past the named
     * params' slots, so the spill is unconditional. */
    static const char *arg_regs[6] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int base = zero_cc_frame_base_reg(c);
    int gp_regs = BE(c)->conv->int_arg_reg_count;
    int fp_regs = BE(c)->conv->fp_arg_reg_count;
    for (int i = 0; i < gp_regs; i++) {
        fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", arg_regs[i],
                (int)zero_cc_frame_disp(c, -(base_offset + (int32_t)i * 8)), base_name);
    }
    for (int i = 0; i < fp_regs; i++) {
        if (BE(c)->core.emit_store_fp_asm) {
            BE(c)->core.emit_store_fp_asm(c, i, base, zero_cc_frame_disp(c, -(base_offset + (int32_t)(gp_regs + i) * 8)), out);
        }
    }
    if (!c->is_win64_abi && fp_regs == 8) {
        for (int i = 0; i < fp_regs; i++) {
            x86_emit_vstore_asm(c, i, base, zero_cc_frame_disp(c, -(base_offset + (gp_regs + fp_regs) * 8 + 16 * (8 - i))), out);
        }
    }
}

/* Variadic AL setup: set %al to number of SSE registers used */
void x86_emit_variadic_al_setup(ZeroCCCompiler *c, int num_fp_args) {
    if (num_fp_args > 0) {
        zero_cc_emit_u8(&c->out.text_section, 0xB0);  /* mov al, imm8 */
        zero_cc_emit_u8(&c->out.text_section, (uint8_t)num_fp_args);
    }
}
