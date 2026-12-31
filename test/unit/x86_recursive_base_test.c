/* Sprint 654: fail-closed proof and exact raw fast-entry encodings. */
#include <stdio.h>
#include <string.h>
#include "zero_cc.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/ir/lowering/x86_recursive_base.h"

static ZeroCCCompiler c;
static ZeroCCISABackend be;
static ISACallingConvention conv;
static ZeroCCFunction fn;
static ZeroCCType param;
static const int arg_regs[] = {7};
static const char recursive_name[] = "recursive";
static const char external_name[] = "other";
static uint8_t code[16];

static void emit(Opcode op, uint32_t d, uint32_t a, int64_t imm, uint16_t label) {
    Instr x = {.op = op, .temp_dest = d, .temp_src1 = a, .temp_src2 = TEMP_NONE,
               .flags_in = (op == OP_JCOND || op == OP_COND_SET) ? REG_FLAGS : FLAGS_NONE,
               .flags_out = (op == OP_CMP || op == OP_CMP_ZERO) ? REG_FLAGS : FLAGS_NONE,
               .cond = CC_GE,
               .imm64 = imm, .label_idx = label};
    ir_arena_emit(&c.ir.arena, x);
}

static int check(const char *name, int fault, int32_t imm, bool fallthrough) {
    const uint32_t no = TEMP_NONE;
    c.tgt.isa = fault == 1 ? ISA_AARCH64 : ISA_X86_64;
    c.opts.opt_level = fault == 2 ? OPT_LEVEL_O1 : OPT_LEVEL_O2;
    c.opts.omit_frame_pointer = fault == 3 ? 0 : -1;
    c.opts.profile_generate = fault == 4;
    c.opts.sanitize_address = fault == 5;
    c.lowering.has_stack_protector = fault == 6;
    c.lowering.omit_frame_pointer = true;
    c.lowering.epilogue_label = 0;
    c.tgt.isa_backend = &be;
    be.conv = &conv;
    conv.int_arg_regs = arg_regs;
    conv.int_arg_reg_count = 1;
    fn.param_count = 1;
    fn.param_types = &param;
    fn.return_type.tag = TYPE_INT64;
    fn.return_type.size = 8;
    param.tag = fault == 7 ? TYPE_UINT32 : TYPE_INT32;
    param.size = 4;
    param.is_volatile = fault == 8;
    strcpy(fn.name, recursive_name);
    if (!ir_arena_init(&c.ir.arena, 20)) return 0;
    emit(OP_PARAM_SAVE_INT, no, no, 56, 0);
    emit(OP_LABEL, no, no, 0, 1);
    if (fault == 9) emit(OP_MOV_MEM, no, 16, -56, 0);
    emit(OP_MOV, 16, no, -56, 0);
    emit(OP_SEXT32, 16, 16, 0, 0);
    emit(OP_CMP, no, 16, imm, 0);
    emit(OP_JCOND, no, no, 0, 2);
    if (fault == 10) ir_get(&c, ir_get_count(&c) - 1)->cond = CC_GT;
    emit(OP_MOV, 16, no, fault == 11 ? -64 : -56, 0);
    emit(OP_SEXT32, 16, 16, 0, 0);
    emit(OP_MOV_REG, 18, 16, 0, 0);
    emit(OP_JMP, no, no, 0, 3);
    emit(OP_LABEL, no, no, 0, 2);
    emit(OP_CALL, 1, 16, (intptr_t)recursive_name, 0);
    emit(OP_CALL, 1, 16, (intptr_t)(fault == 12 ? external_name : recursive_name), 0);
    emit(OP_LABEL, no, no, 0, 3);
    emit(OP_MOV_REG, VREG_0, fault == 13 ? 19 : 18, 0, 0);
    if (!fallthrough) emit(OP_JMP, no, no, 0, 0);
    emit(OP_LABEL, no, no, 0, 0);
    if (fault == 14) emit(OP_MOV_MEM, no, 16, -56, 0);
    emit(OP_CALLEE_SAVE_LOADS, no, no, 0, 0);
    int32_t bound = 0;
    bool matched = x86_recursive_base_guard(&c, &fn, fault == 15, &bound);
    int ok = matched == (fault == 0) && (!matched || bound == imm);
    if (matched) {
        const uint8_t small[] = {0x83, 0xff, 0x02, 0x7d, 4, 0x48, 0x63, 0xc7, 0xc3};
        const uint8_t wide[] = {0x81, 0xff, 0xe8, 0x03, 0x00, 0x00, 0x7d, 4, 0x48, 0x63, 0xc7, 0xc3};
        const uint8_t *want = fallthrough ? wide : small;
        size_t n = fallthrough ? sizeof(wide) : sizeof(small);
        c.out.text_section.data = code;
        c.out.text_section.capacity = sizeof(code);
        c.out.text_section.length = 0;
        x86_emit_recursive_base(&c, bound);
        ok = ok && c.out.text_section.length == n && memcmp(code, want, n) == 0;
    }
    ir_arena_free(&c.ir.arena);
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    return ok;
}

int main(void) {
    int ok = check("explicit jump to frame exit and imm8", 0, 2, false);
    ok &= check("fallthrough to frame exit and imm32", 0, 1000, true);
    const char *reject[] = {"other ISA", "lower opt", "keep frame", "profile", "sanitize",
        "stack protector", "unsigned parameter", "volatile parameter", "entry side effect",
        "other predicate", "different slot", "other callee", "different return", "exit side effect", "Microsoft ABI"};
    for (size_t i = 0; i < sizeof(reject) / sizeof(reject[0]); ++i)
        ok &= check(reject[i], (int)i + 1, 2, false);
    return !ok;
}
