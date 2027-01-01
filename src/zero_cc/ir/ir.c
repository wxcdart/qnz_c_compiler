#include "zero_cc/ir/ir.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/types/symbols.h"

/* Thread-reentrant compiler state: no g_compiler */

/* Frame slot addressing (Option 4: -fomit-frame-pointer).
 * Frame-slot IR operands are recorded FP-relative. When the frame pointer
 * is omitted for a fixed-frame function, slots are addressed from SP with a
 * constant delta (LoweringState.frame_delta). These accessors keep every
 * emission site uniform. */
int zero_cc_frame_base_reg(const ZeroCCCompiler *c) {
    return c->lowering.omit_frame_pointer ? c->tgt.isa_backend->sp_reg : c->tgt.isa_backend->fp_reg;
}

int32_t zero_cc_frame_disp_at(const ZeroCCCompiler *c, int32_t off, int32_t extra_sp) {
    return c->lowering.omit_frame_pointer ? (off + c->lowering.frame_delta + extra_sp) : off;
}

int32_t zero_cc_frame_disp(const ZeroCCCompiler *c, int32_t off) {
    return zero_cc_frame_disp_at(c, off, 0);
}



/* Get instruction buffer (for live range analysis) */
const Instr *ir_get_buffer(const ZeroCCCompiler *c) {
    return c ? c->ir.arena.buffer : NULL;
}

/* Sprint 523: whole-function temp use/definition counts (see ir.h). */
bool zero_cc_ir_temp_counts(const ZeroCCCompiler *c, ZeroCCIRTempCounts *out) {
    if (!out) return false;
    out->uses = NULL;
    out->defs = NULL;
    out->size = 0;
    if (!c) return false;
    const Instr *buf = ir_get_buffer(c);
    size_t n = ir_get_count(c);
    if (!buf && n > 0) return false;
    uint32_t max_temp = 0;
    for (size_t i = 0; i < n; i++) {
        const Instr *ins = &buf[i];
        if (ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        uint32_t fields[3] = { ins->temp_src1, ins->temp_src2, ins->temp_dest };
        for (int k = 0; k < 3; k++) {
            if (zc_temp_is_user(fields[k]) && fields[k] > max_temp) max_temp = fields[k];
        }
    }
    /* A churned id space can be sparse; refuse rather than allocate
     * unbounded arrays for a proof. 4M temps is far past any function
     * the renumbered post-regalloc sites see (<= 65534). */
    if (max_temp >= (1u << 22)) return false;
    uint32_t size = max_temp + 1;
    out->uses = calloc(size, sizeof(uint32_t));
    out->defs = calloc(size, sizeof(uint32_t));
    if (!out->uses || !out->defs) {
        zero_cc_ir_temp_counts_free(out);
        return false;
    }
    out->size = size;
    for (size_t i = 0; i < n; i++) {
        const Instr *ins = &buf[i];
        if (ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (zc_temp_is_user(ins->temp_src1) && ins->temp_src1 < size)
            out->uses[ins->temp_src1]++;
        if (zc_temp_is_user(ins->temp_src2) && ins->temp_src2 < size)
            out->uses[ins->temp_src2]++;
        /* Sprint 529: third operand temp in imm64 (cmpxchg/select). */
        if ((ins->op == OP_ATOMIC_CMPXCHG ||
             ins->op == OP_ATOMIC_CMPXCHG_BOOL ||
             ins->op == OP_V128_SELECT) &&
            zc_temp_is_user((uint32_t)ins->imm64) &&
            (uint32_t)ins->imm64 < size)
            out->uses[(uint32_t)ins->imm64]++;
        /* OP_OVF_TRAP checks temp_dest without defining it. Keep the
         * whole-function and CFG proofs in agreement on that read. */
        if (ins->op == OP_OVF_TRAP) {
            if (zc_temp_is_user(ins->temp_dest) && ins->temp_dest < size)
                out->uses[ins->temp_dest]++;
            continue;
        }
        /* Packed pseudo-op counts are not definitions (529:
         * OP_CALL_INDIRECT packs its arg count like OP_CALL). */
        if (ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT ||
            ins->op == OP_SYSCALL ||
            ins->op == OP_CLONE || ins->op == OP_ASM) continue;
        if (zc_temp_is_user(ins->temp_dest) && ins->temp_dest < size)
            out->defs[ins->temp_dest]++;
    }
    return true;
}

void zero_cc_ir_temp_counts_free(ZeroCCIRTempCounts *counts) {
    if (!counts) return;
    free(counts->uses);
    free(counts->defs);
    counts->uses = NULL;
    counts->defs = NULL;
    counts->size = 0;
}

/* Sprint 118: per-temp TypeRef table (indexed by temp id).
 * Sprint 1527: the table grows past the old 64 KiB cap. Capacity lives in
 * a header word before the tag bytes so the compiler state needs no new
 * field; c->ir.type_tags always points at the first tag byte, and only
 * zc_temp_tags_free may release the allocation. Invariant:
 * type_tags_hi <= capacity, and bytes at or past type_tags_hi are never
 * read (stale tags from a previous function cannot resurrect). */
#define ZC_TEMP_TAGS_MIN_CAP 65536u

typedef struct {
    uint32_t cap;
    uint32_t reserved;
} ZcTempTagsHeader;

static uint32_t zc_temp_tags_capacity(const ZeroCCCompiler *c) {
    if (!c || !c->ir.type_tags) return 0;
    const ZcTempTagsHeader *hdr =
        (const ZcTempTagsHeader *)(c->ir.type_tags - sizeof(ZcTempTagsHeader));
    return hdr->cap;
}

ZcTypeRef zc_temp_tag(const ZeroCCCompiler *c, uint32_t id) {
    if (!c || !c->ir.type_tags || id >= c->ir.type_tags_hi) return ZC_TAG_NONE;
    return c->ir.type_tags[id];
}

void zc_temp_tag_set(ZeroCCCompiler *c, uint32_t id, ZcTypeRef tag) {
    if (!c || id == UINT32_MAX) return;
    uint32_t cap = zc_temp_tags_capacity(c);
    if (id >= cap) {
        uint32_t want = cap ? cap : ZC_TEMP_TAGS_MIN_CAP;
        while (want <= id) {
            if (want > UINT32_MAX / 2u) return;  /* advisory; never fatal */
            want *= 2u;
        }
        ZcTempTagsHeader *hdr = (ZcTempTagsHeader *)realloc(
            c->ir.type_tags ? (void *)(c->ir.type_tags - sizeof(ZcTempTagsHeader))
                            : NULL,
            sizeof(ZcTempTagsHeader) + (size_t)want);
        if (!hdr) return;  /* table is advisory; never fatal */
        hdr->cap = want;
        hdr->reserved = 0;
        c->ir.type_tags = (uint8_t *)(hdr + 1);
        if (want > cap) memset(c->ir.type_tags + cap, 0, want - cap);
    }
    /* Zero any gap past the high-water mark: retained capacity may hold a
     * previous function's tags there. */
    if (id >= c->ir.type_tags_hi)
        memset(c->ir.type_tags + c->ir.type_tags_hi, 0,
               id - c->ir.type_tags_hi);
    c->ir.type_tags[id] = tag;
    if (id + 1 > c->ir.type_tags_hi) c->ir.type_tags_hi = id + 1;
}

void zc_temp_tags_reset(ZeroCCCompiler *c) {
    if (!c || !c->ir.type_tags) return;
    memset(c->ir.type_tags, 0, c->ir.type_tags_hi);
    c->ir.type_tags_hi = 0;
}

void zc_temp_tags_free(ZeroCCCompiler *c) {
    if (!c) return;
    if (c->ir.type_tags)
        free(c->ir.type_tags - sizeof(ZcTempTagsHeader));
    c->ir.type_tags = NULL;
    c->ir.type_tags_hi = 0;
}

/* Allocate the next function-local temp id, skipping the TEMP_NONE (0xFFFF)
 * sentinel so a churned 32-bit id space (Sprint 151) can never collide with
 * the "no temp" marker. */
int zc_alloc_temp(ZeroCCCompiler *c) {
    int t = c->ir.next_temp_id++;
    if (t == TEMP_NONE) t = c->ir.next_temp_id++;
    return t;
}

/* Reset IR buffer for next function - resets arena count (reuses memory) */
void ir_reset(ZeroCCCompiler *c) {
    if (!c) return;
    if (c->ir.arena.buffer) {
        c->ir.arena.count = 0;
    }

    /* Sprint 118: temp ids restart at VREG_USER_START; clear the tag table. */
    zc_temp_tags_reset(c);

    /* A new function's IR invalidates any cached CFG (Sprint 35 Phase 2). */
    c->ir.cfg_version++;
    c->ir.cfg.valid = false;
}

/* Get instruction count */
size_t ir_get_count(const ZeroCCCompiler *c) {
    return c ? c->ir.arena.count : 0;
}

/* Access instruction by index */
Instr* ir_get(ZeroCCCompiler *c, size_t idx) {
    if (!c || !c->ir.arena.buffer || idx >= c->ir.arena.count) return NULL;
    return &c->ir.arena.buffer[idx];
}

/* Insert instruction at specific index (shifts existing instructions) */
void ir_insert_at(ZeroCCCompiler *c, size_t idx, Instr instr) {
    if (!c || !c->ir.arena.buffer) {
        fprintf(stderr, "Error: IR arena not initialized for insertion\n");
        exit(1);
    }

    if (idx > c->ir.arena.count) {
        fprintf(stderr, "Error: IR insert index %zu out of bounds (count=%zu)\n", idx, c->ir.arena.count);
        exit(1);
    }

    Instr *ptr = ir_arena_insert(&c->ir.arena, idx, instr);
    if (!ptr) {
        fprintf(stderr, "Error: IR arena insertion failed\n");
        exit(1);
    }
}

/* Sprint 154: collect the payload of the OP_ASM at instr_index into `out`
 * (a stack IRAsmArgs) from the anchor + its OP_ASM_ARG/OP_ASM_LABEL
 * pseudo-run.  Returns `out` on success, NULL if not an OP_ASM anchor.
 * Replaces the former ir_asm_args_find side-table lookup. */
const IRAsmArgs *ir_asm_args_collect(const ZeroCCCompiler *c,
                                     size_t instr_index,
                                     IRAsmArgs *out) {
    if (!c || !out || !c->ir.arena.buffer ||
        instr_index >= c->ir.arena.count) return NULL;
    const Instr *anchor = &c->ir.arena.buffer[instr_index];
    if (anchor->op != OP_ASM) return NULL;

    memset(out, 0, sizeof(*out));
    out->template_str = (const char *)(uintptr_t)anchor->imm64;
    out->op_count = (int)anchor->temp_dest;
    out->clobber_mask = (uint32_t)(uint16_t)anchor->imm;
    out->has_memory = anchor->cond & 1;
    out->is_goto = (anchor->cond >> 1) & 1;
    out->goto_label_count = (int)anchor->width;
    if (out->op_count > IR_ASM_MAX_OPERANDS) out->op_count = IR_ASM_MAX_OPERANDS;
    if (out->goto_label_count > IR_ASM_MAX_LABELS) out->goto_label_count = IR_ASM_MAX_LABELS;

    size_t k = instr_index + 1;
    for (int o = 0; o < out->op_count; o++) {
        if (k >= c->ir.arena.count) break;
        const Instr *arg = &c->ir.arena.buffer[k++];
        if (arg->op != OP_ASM_ARG) break;
        out->ops[o].temp = (int32_t)arg->temp_src1;
        out->ops[o].kind = arg->cond;
        out->ops[o].width = arg->width;
        out->ops[o].digit = arg->imm;
        out->ops[o].fixed_reg = (int16_t)arg->imm64;
    }
    for (int g = 0; g < out->goto_label_count; g++) {
        if (k >= c->ir.arena.count) break;
        const Instr *lg = &c->ir.arena.buffer[k++];
        if (lg->op != OP_ASM_LABEL) break;
        out->goto_label_names[g] = (const char *)(uintptr_t)lg->imm64;
        out->goto_labels[g] = lg->label_idx;
    }
    return out;
}

/* IR Emitter Functions - Arena-based with compiler context */
void ir_emit(ZeroCCCompiler *c, Instr instr) {
    if (!c || !c->ir.arena.buffer) {
        fprintf(stderr, "Error: IR arena not initialized\n");
        exit(1);
    }

    if (instr.line == 0) {
        instr.line = c->lex.current_line;
        instr.col = c->lex.current_col;
    }

    /* restrict alias-group tagging: loads/stores inherit the group of their
     * address temp; pointer arithmetic propagates the group to its result.
     * Sprint 707: fill-only (an explicit producer !noalias wins) and FP
     * load/store forms tag like the integer forms. */
    uint8_t *tg = c->lowering.temp_alias_group;
    switch (instr.op) {
        case OP_DEREF: case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_VLOADSS: case OP_VLOADSD: case OP_VLOADSS_RAW:
        case OP_VSTORESS: case OP_VSTORESD:
        case OP_FLOAD:
            if (instr.alias_group == 0 && zc_temp_is_user(instr.temp_src1) && instr.temp_src1 < 256)
                instr.alias_group = tg[instr.temp_src1];
            break;
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64:
        case OP_FSTORE: case OP_VSTORESS_RAW:
            if (instr.alias_group == 0 && zc_temp_is_user(instr.temp_src2) && instr.temp_src2 < 256)
                instr.alias_group = tg[instr.temp_src2];
            break;
        case OP_MOV_REG: case OP_ADD_IMM: case OP_SUB_IMM:
            if (zc_temp_is_user(instr.temp_dest) && zc_temp_is_user(instr.temp_src1) &&
                instr.temp_dest < 256 && instr.temp_src1 < 256)
                tg[instr.temp_dest] = tg[instr.temp_src1];
            break;
        case OP_ADD: case OP_SUB:
            if (zc_temp_is_user(instr.temp_dest) && zc_temp_is_user(instr.temp_src1) && zc_temp_is_user(instr.temp_src2) &&
                instr.temp_dest < 256 && instr.temp_src1 < 256 && instr.temp_src2 < 256) {
                uint8_t g1 = tg[instr.temp_src1], g2 = tg[instr.temp_src2];
                tg[instr.temp_dest] = (g1 && g2 && g1 != g2) ? 0 : (g1 ? g1 : g2);
            }
            break;
        default:
            break;
    }

    Instr *ptr = ir_arena_emit(&c->ir.arena, instr);
    if (!ptr) {
        fprintf(stderr, "Error: IR arena allocation failed\n");
        exit(1);
    }
}

void ir_emit_asan_check(ZeroCCCompiler *c, uint32_t addr_temp, uint32_t size, int is_write) {
    if (!c || !c->opts.sanitize_address) return;
    ir_emit(c, (Instr){
        .op = OP_ASAN_CHECK,
        .temp_dest = TEMP_NONE,
        .temp_src1 = addr_temp,
        .temp_src2 = TEMP_NONE,
        .imm = size,
        .imm64 = is_write,
        .label_idx = 0,
        .width = (uint8_t)size
    });
}

void ir_emit_label(ZeroCCCompiler *c, uint16_t label_idx) {
    Instr instr = {.op = OP_LABEL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx};
    ir_emit(c, instr);
}

void ir_emit_jmp(ZeroCCCompiler *c, uint16_t label_idx) {
    Instr instr = {.op = OP_JMP, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx};
    ir_emit(c, instr);
}

void ir_emit_je(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx) {
    Instr instr = {.op = OP_JE, .temp_dest= TEMP_NONE, .temp_src1 = temp_cond, .temp_src2= TEMP_NONE, .cond = temp_cond, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx};
    ir_emit(c, instr);
}

void ir_emit_jcond(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx) {
    Instr instr = {.op = OP_JCOND, .temp_dest= TEMP_NONE, .temp_src1 = temp_cond, .temp_src2= TEMP_NONE, .cond = temp_cond, .flags_out = 0xFF, .flags_in = REG_FLAGS, .imm = 0, .imm64 = 0, .label_idx = label_idx};
    ir_emit(c, instr);
}

void ir_emit_jne(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx) {
    Instr instr = {.op = OP_JNE, .temp_dest= TEMP_NONE, .temp_src1 = temp_cond, .temp_src2= TEMP_NONE, .cond = temp_cond, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx};
    ir_emit(c, instr);
}

void ir_emit_jmp_label(ZeroCCCompiler *c, uint16_t label_idx) {
    Instr instr = {.op = OP_JMP_LABEL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx};
    ir_emit(c, instr);
}

/* Clear IR buffer for next function - resets arena count (reuses memory) */
void ir_clear(ZeroCCCompiler *c) {
    if (!c) return;
    if (c->ir.arena.buffer) {
        c->ir.arena.count = 0;
    }
}

/* Snapshot after temp compaction, while the original producer IDs are stable. */
void ir_dump_producer_tag_ids(const ZeroCCCompiler *c, const char *name, FILE *f) {
    if (!getenv("ZC_DUMP_TYPE_TAG_PROVENANCE")) return;
    fprintf(f, "# producer temp IDs for '%s':", name);
    for (uint32_t id = VREG_USER_START; id < c->ir.type_tags_hi; id++) {
        if (zc_temp_tag(c, id)) fprintf(f, " %u", (unsigned)id);
    }
    fputc('\n', f);
}

/* Debug: Dump IR to file */
void ir_dump(const ZeroCCCompiler *c, FILE *f) {
    if (!c || !c->ir.arena.buffer) return;

    size_t count = c->ir.arena.count;
    for (size_t i = 0; i < count; i++) {
        Instr *instr = &c->ir.arena.buffer[i];

        /* Print instruction index */
        fprintf(f, "%4zu: ", i);

        /* Print instruction */
        switch (instr->op) {
            case OP_MOV:
                         if (instr->temp_src1== TEMP_NONE) {
                             fprintf(f, "LOAD r%u, [fp%+lld]", instr->temp_dest, (long long)instr->imm64);
                         } else {
                             fprintf(f, "MOV r%u, ", instr->temp_dest);
                             if (instr->flags_in == REG_FLAGS) fprintf(f, "[flags] ");
                             fprintf(f, "r%u", instr->temp_src1);
                         }
                         break;
            case OP_MOV_IMM: fprintf(f, "MOV_IMM r%u, %lld", instr->temp_dest, (long long)instr->imm64);
                             break;
            case OP_MOV_MEM: fprintf(f, "MOV_MEM [fp%+lld], r%u", (long long)instr->imm64, instr->temp_src1);
                             break;
            case OP_X86_ROL64_IMM: fprintf(f, "X86_ROL64_IMM r%u, r%u, %u", instr->temp_dest, instr->temp_src1, (unsigned)instr->imm);
                break;
            case OP_X86_CMOV_GT: fprintf(f, "X86_CMOV_GT r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_X86_STMXCSR: fprintf(f, "X86_STMXCSR [r%u]", instr->temp_src1); break;
            case OP_X86_DUP_F64: fprintf(f, "X86_DUP_F64 xmm%u, xmm%u", instr->temp_dest, instr->temp_src1); break;
            case OP_AARCH64_LOOP_IDIOM:
                fprintf(f, "AARCH64_LOOP_IDIOM dst=r%u", instr->temp_src1);
                if (instr->temp_src2 != TEMP_NONE) fprintf(f, " src=r%u", instr->temp_src2);
                else fprintf(f, " fill=%u", (unsigned)(uint8_t)instr->imm);
                fprintf(f, " bytes=%lld", (long long)instr->imm64);
                break;
            case OP_AARCH64_READ_FPCR: fprintf(f, "AARCH64_READ_FPCR r%u", instr->temp_dest); break;
            case OP_AARCH64_LD1_F64X2: fprintf(f, "AARCH64_LD1_F64X2 v%u, [r%u], replicate=%d", instr->temp_dest, instr->temp_src1, instr->imm != 0); break;
            case OP_AARCH64_ST1_F64X2: fprintf(f, "AARCH64_ST1_F64X2 [r%u], v%u", instr->temp_src1, instr->temp_src2); break;
            case OP_ADD: fprintf(f, "ADD r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_SUB: fprintf(f, "SUB r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_MUL: fprintf(f, "MUL r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_OVF_TRAP: fprintf(f, "OVF_TRAP r%u [ovf=%d]", instr->temp_dest, (int)instr->imm);
                              break;
            case OP_ASAN_CHECK: fprintf(f, "ASAN_CHECK r%u [sz=%u, write=%d]", instr->temp_src1, (unsigned)instr->imm, (int)instr->imm64);
                                break;
            case OP_DIV: fprintf(f, "DIV r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_MOD: fprintf(f, "MOD r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_AND: fprintf(f, "AND r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_OR:  fprintf(f, "OR r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_XOR: fprintf(f, "XOR r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_SHL: fprintf(f, "SHL r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_SHR: fprintf(f, "SHR r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_SAR: fprintf(f, "SAR r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_ADD128: fprintf(f, "ADD128 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_SUB128: fprintf(f, "SUB128 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_MUL128: fprintf(f, "MUL128 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_AND128: fprintf(f, "AND128 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_OR128:  fprintf(f, "OR128 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_XOR128: fprintf(f, "XOR128 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_NOT128: fprintf(f, "NOT128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_NEG128: fprintf(f, "NEG128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_MOV128: fprintf(f, "MOV128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_MOV128_IMM: fprintf(f, "MOV128_IMM r%u, %lld", instr->temp_dest, (long long)instr->imm64); break;
            case OP_LOAD128: fprintf(f, "LOAD128 r%u, [r%u]", instr->temp_dest, instr->temp_src1); break;
            case OP_VOLATILE_LOAD128: fprintf(f, "VOLATILE_LOAD128 r%u, [r%u]", instr->temp_dest, instr->temp_src1); break;
            case OP_STORE128: fprintf(f, "STORE128 [r%u], r%u", instr->temp_src2, instr->temp_src1); break;
            case OP_ZEXT64_128: fprintf(f, "ZEXT64_128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_SEXT64_128: fprintf(f, "SEXT64_128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_TRUNC128_64: fprintf(f, "TRUNC128_64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_LO128: fprintf(f, "LO128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_HI128: fprintf(f, "HI128 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_MK128: fprintf(f, "MK128 r%u, r%u(lo), r%u(hi)", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            /* Sprint 170 (rv32 i64) */
            case OP_ADD64: fprintf(f, "ADD64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_SUB64: fprintf(f, "SUB64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_MUL64: fprintf(f, "MUL64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_AND64: fprintf(f, "AND64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_OR64:  fprintf(f, "OR64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_XOR64: fprintf(f, "XOR64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_NOT64: fprintf(f, "NOT64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_NEG64: fprintf(f, "NEG64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_SHL64: fprintf(f, "SHL64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_SHR64: fprintf(f, "SHR64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_SAR64: fprintf(f, "SAR64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_CMP64: fprintf(f, "CMP64 r%u, r%u", instr->temp_src1, instr->temp_src2); break;
            case OP_MOV64: fprintf(f, "MOV64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_LOAD64: fprintf(f, "LOAD64 r%u, [r%u+%d]", instr->temp_dest, instr->temp_src1, (int)instr->imm); break;
            case OP_STORE64: fprintf(f, "STORE64 [r%u+%d], r%u", instr->temp_src2, (int)instr->imm, instr->temp_src1); break;
            case OP_ZEXT32_64: fprintf(f, "ZEXT32_64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_SEXT32_64: fprintf(f, "SEXT32_64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_TRUNC64_32: fprintf(f, "TRUNC64_32 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_HI64: fprintf(f, "HI64 r%u, r%u", instr->temp_dest, instr->temp_src1); break;
            case OP_MK64: fprintf(f, "MK64 r%u, r%u(lo), r%u(hi)", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_MOV64_IMM: fprintf(f, "MOV64_IMM r%u, %lld", instr->temp_dest, (long long)instr->imm64); break;
            case OP_DIV64: fprintf(f, "DIV64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_MOD64: fprintf(f, "MOD64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_UDIV64: fprintf(f, "UDIV64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_UMOD64: fprintf(f, "UMOD64 r%u, r%u, r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2); break;
            case OP_NEG: fprintf(f, "NEG r%u, r%u", instr->temp_dest, instr->temp_src1);
                         break;
            case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
            case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
                fprintf(f, "%s r%u", ir_opcode_name(instr->op), instr->temp_src1);
                break;
            case OP_NOT: fprintf(f, "NOT r%u, r%u", instr->temp_dest, instr->temp_src1);
                         break;
            case OP_CMP: fprintf(f, "CMP r%u, ", instr->temp_src1);
                         if (instr->flags_in == REG_FLAGS) fprintf(f, "[flags] ");
                         fprintf(f, "r%u", instr->temp_src2);
                         break;
            case OP_COND_SET: fprintf(f, "COND_SET r%u, cc_%u", instr->temp_dest, instr->cond);
                              break;
            case OP_JCOND: fprintf(f, "JCOND cc_%u, L%u", instr->cond, instr->label_idx);
                           break;
            case OP_JMP: fprintf(f, "JMP L%u", instr->label_idx);
                         break;
            case OP_JE: fprintf(f, "JE r%u, L%u", instr->temp_src1, instr->label_idx);
                        break;
            case OP_JNE: fprintf(f, "JNE r%u, L%u", instr->temp_src1, instr->label_idx);
                         break;
            case OP_JL: fprintf(f, "JL r%u, L%u", instr->temp_src1, instr->label_idx);
                        break;
            case OP_JLE: fprintf(f, "JLE r%u, L%u", instr->temp_src1, instr->label_idx);
                         break;
            case OP_JG: fprintf(f, "JG r%u, L%u", instr->temp_src1, instr->label_idx);
                        break;
            case OP_RET: fprintf(f, "RET");
                         break;
            case OP_CALL: fprintf(f, "CALL fn_%u", (unsigned)instr->imm);
                          break;
            case OP_LEA: fprintf(f, "LEA r%u, [fp%+lld]", instr->temp_dest, (long long)instr->imm64);
                         break;
            case OP_FLOAD: fprintf(f, "FLOAD xmm%u, [fp%+lld]", instr->temp_dest, (long long)instr->imm64);
                           break;
            case OP_FSTORE: case OP_VSTORESS_RAW: fprintf(f, "FSTORE [fp%+lld], xmm%u", (long long)instr->imm64, instr->temp_src1);
                            break;
            case OP_FADD: fprintf(f, "FADD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_FSUB: fprintf(f, "FSUB xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_FMUL: fprintf(f, "FMUL xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_FDIV: fprintf(f, "FDIV xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_CVTSI2SD: fprintf(f, "CVTSI2SD xmm%u, r%u", instr->temp_dest, instr->temp_src1);
                              break;
            case OP_CVTTSD2SI: fprintf(f, "CVTTSD2SI r%u, xmm%u", instr->temp_dest, instr->temp_src1);
                               break;
            /* SIMD operations */
            case OP_VADDSS: fprintf(f, "VADDSS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VSUBSS: fprintf(f, "VSUBSS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VMULSS: fprintf(f, "VMULSS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VDIVSS: fprintf(f, "VDIVSS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VADDSD: fprintf(f, "VADDSD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VSUBSD: fprintf(f, "VSUBSD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VMULSD: fprintf(f, "VMULSD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VDIVSD: fprintf(f, "VDIVSD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VMOV: fprintf(f, "VMOV xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                          break;
            case OP_VMOVSS: fprintf(f, "VMOVSS xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                            break;
            case OP_VMOVSD: fprintf(f, "VMOVSD xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                            break;
            case OP_VLOAD: fprintf(f, "VLOAD xmm%u, [r%u]", instr->temp_dest, instr->temp_src1);
                           break;
            case OP_V256_LOAD: fprintf(f, "V256_LOAD ymm%u, [r%u]", instr->temp_dest, instr->temp_src1);
                               break;
            case OP_V512_LOAD: fprintf(f, "V512_LOAD zmm%u, [r%u]", instr->temp_dest, instr->temp_src1);
                               break;
            case OP_V512_MASK_LOAD: fprintf(f, "V512_MASK_LOAD zmm%u, [r%u]{k1}%s", instr->temp_dest, instr->temp_src1, instr->imm ? "{z}" : "");
                               break;
            case OP_VSTORE: fprintf(f, "VSTORE [r%u], xmm%u", instr->temp_src1, instr->temp_src2);
                            break;
            case OP_V256_STORE: fprintf(f, "V256_STORE [r%u], ymm%u", instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_STORE: fprintf(f, "V512_STORE [r%u], zmm%u", instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_MASK_STORE: fprintf(f, "V512_MASK_STORE [r%u], zmm%u{k1}", instr->temp_src1, instr->temp_src2);
                                break;
            case OP_KMOVW_TO_K1: fprintf(f, "KMOVW_TO_K1 k1, r%u", instr->temp_src1);
                                break;
            case OP_KMOVW_FROM_K1: fprintf(f, "KMOVW_FROM_K1 r%u, k1", instr->temp_dest);
                                  break;
            case OP_KMOVW_TO_K: fprintf(f, "KMOVW_TO_K k%u, r%u", (unsigned)(instr->imm & 7), instr->temp_src1);
                                break;
            case OP_KMOVW_FROM_K: fprintf(f, "KMOVW_FROM_K r%u, k%u", instr->temp_dest, (unsigned)(instr->imm & 7));
                                  break;
            case OP_KMOVW_KK: fprintf(f, "KMOVW_KK k%u, k%u", (unsigned)(instr->imm & 7), (unsigned)((instr->imm >> 4) & 7));
                              break;
            case OP_KANDW: fprintf(f, "KANDW k%u, k%u, k%u", (unsigned)(instr->imm & 7), (unsigned)((instr->imm >> 4) & 7), (unsigned)((instr->imm >> 8) & 7));
                           break;
            case OP_KORW: fprintf(f, "KORW k%u, k%u, k%u", (unsigned)(instr->imm & 7), (unsigned)((instr->imm >> 4) & 7), (unsigned)((instr->imm >> 8) & 7));
                          break;
            case OP_KXORW: fprintf(f, "KXORW k%u, k%u, k%u", (unsigned)(instr->imm & 7), (unsigned)((instr->imm >> 4) & 7), (unsigned)((instr->imm >> 8) & 7));
                           break;
            case OP_KNOTW: fprintf(f, "KNOTW k%u, k%u", (unsigned)(instr->imm & 7), (unsigned)((instr->imm >> 4) & 7));
                           break;
            case OP_KORTESTW: fprintf(f, "KORTESTW r%u, k%u, k%u, type=%u", instr->temp_dest, (unsigned)(instr->imm & 7), (unsigned)((instr->imm >> 4) & 7), (unsigned)((instr->imm >> 8) & 1));
                              break;
            case OP_V512_BLENDPS: fprintf(f, "V512_BLENDPS zmm%u, zmm%u, zmm%u{k%u}", instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->imm);
                                  break;
            case OP_V512_BLENDPD: fprintf(f, "V512_BLENDPD zmm%u, zmm%u, zmm%u{k%u}", instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->imm);
                                  break;
            case OP_V512_CMP_MASK: fprintf(f, "V512_CMP_MASK r%u, zmm%u, zmm%u, imm=%u", instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->imm);
                                  break;
            case OP_VLOADSS: fprintf(f, "VLOADSS xmm%u, [r%u]", instr->temp_dest, instr->temp_src1);
                             break;
            case OP_VLOADSD: fprintf(f, "VLOADSD xmm%u, [r%u]", instr->temp_dest, instr->temp_src1);
                             break;
            case OP_VSTORESS: fprintf(f, "VSTORESS [r%u], xmm%u", instr->temp_src1, instr->temp_src2);
                              break;
            case OP_VSTORESD: fprintf(f, "VSTORESD [r%u], xmm%u", instr->temp_src1, instr->temp_src2);
                              break;
            case OP_VCVT_SI2SS: fprintf(f, "VCVT_SI2SS xmm%u, r%u", instr->temp_dest, instr->temp_src1);
                                break;
            case OP_VCVT_SS2SI: fprintf(f, "VCVT_SS2SI r%u, xmm%u", instr->temp_dest, instr->temp_src1);
                                break;
            case OP_VCVT_SI2SD: fprintf(f, "VCVT_SI2SD xmm%u, r%u", instr->temp_dest, instr->temp_src1);
                                break;
            case OP_VCVT_SD2SI: fprintf(f, "VCVT_SD2SI r%u, xmm%u", instr->temp_dest, instr->temp_src1);
                                break;
            case OP_CVTSS2SD: fprintf(f, "CVTSS2SD xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                                break;
            case OP_CVTSD2SS: fprintf(f, "CVTSD2SS xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                                break;
            case OP_VCMPSS: fprintf(f, "VCMPSS xmm%u, xmm%u, cc=%u", instr->temp_src1, instr->temp_src2, instr->cond);
                            break;
            case OP_VCMPSD: fprintf(f, "VCMPSD xmm%u, xmm%u, cc=%u", instr->temp_src1, instr->temp_src2, instr->cond);
                            break;
            case OP_VAND: fprintf(f, "VAND xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_VOR: fprintf(f, "VOR xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                         break;
            case OP_VXOR: fprintf(f, "VXOR xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_VSHUF: fprintf(f, "VSHUF xmm%u, xmm%u, xmm%u, imm=%u", instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->imm);
                           break;
            case OP_VANDN: fprintf(f, "VANDN xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                          break;
            case OP_VORPS: fprintf(f, "VORPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                           break;
            case OP_VSUBPS: fprintf(f, "VSUBPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VMULPS: fprintf(f, "VMULPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VADDPS: fprintf(f, "VADDPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_V256_ADDPS: fprintf(f, "V256_ADDPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_SUBPS: fprintf(f, "V256_SUBPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_MULPS: fprintf(f, "V256_MULPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_DIVPS: fprintf(f, "V256_DIVPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_ADDPD: fprintf(f, "V256_ADDPD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_SUBPD: fprintf(f, "V256_SUBPD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_MULPD: fprintf(f, "V256_MULPD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_DIVPD: fprintf(f, "V256_DIVPD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_ANDPS: fprintf(f, "V256_ANDPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_VORPS: fprintf(f, "V256_VORPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_VXORPS: fprintf(f, "V256_VXORPS ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                 break;
            case OP_V256_ZEROUPPER: fprintf(f, "V256_ZEROUPPER");
                                    break;
            case OP_V256_PADDB: fprintf(f, "V256_PADDB ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PSUBB: fprintf(f, "V256_PSUBB ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PADDW: fprintf(f, "V256_PADDW ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PSUBW: fprintf(f, "V256_PSUBW ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PMULLW: fprintf(f, "V256_PMULLW ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                 break;
            case OP_V256_PADDD: fprintf(f, "V256_PADDD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PSUBD: fprintf(f, "V256_PSUBD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PMULLD: fprintf(f, "V256_PMULLD ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                 break;
            case OP_V256_PADDQ: fprintf(f, "V256_PADDQ ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PSUBQ: fprintf(f, "V256_PSUBQ ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V256_PAND: fprintf(f, "V256_PAND ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                               break;
            case OP_V256_POR: fprintf(f, "V256_POR ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                              break;
            case OP_V256_PXOR: fprintf(f, "V256_PXOR ymm%u, ymm%u, ymm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                               break;
            case OP_V512_ADDPS: fprintf(f, "V512_ADDPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_SUBPS: fprintf(f, "V512_SUBPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_MULPS: fprintf(f, "V512_MULPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_DIVPS: fprintf(f, "V512_DIVPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_ADDPD: fprintf(f, "V512_ADDPD zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_SUBPD: fprintf(f, "V512_SUBPD zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_MULPD: fprintf(f, "V512_MULPD zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_DIVPD: fprintf(f, "V512_DIVPD zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_ANDPS: fprintf(f, "V512_ANDPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_VORPS: fprintf(f, "V512_VORPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                break;
            case OP_V512_VXORPS: fprintf(f, "V512_VXORPS zmm%u, zmm%u, zmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                 break;
            case OP_V512_MASK_ADDPS: case OP_V512_MASK_SUBPS: case OP_V512_MASK_MULPS: case OP_V512_MASK_DIVPS:
            case OP_V512_MASK_ADDPD: case OP_V512_MASK_SUBPD: case OP_V512_MASK_MULPD: case OP_V512_MASK_DIVPD:
                fprintf(f, "%s zmm%u, zmm%u, zmm%u{k1}%s", ir_opcode_name(instr->op), instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->imm ? "{z}" : "");
                break;
            case OP_V512_PADDD: case OP_V512_PSUBD: case OP_V512_PMULLD:
            case OP_V512_PADDQ: case OP_V512_PSUBQ: case OP_V512_PMULLQ:
            case OP_V512_PANDD: case OP_V512_PORD: case OP_V512_PXORD: case OP_V512_PANDND:
            case OP_V512_PADDB: case OP_V512_PSUBB:
            case OP_V512_PADDW: case OP_V512_PSUBW: case OP_V512_PMULLW:
            case OP_V512_PMINSD:
            case OP_V512_PMAXSD:
            case OP_V512_PMINUD:
            case OP_V512_PMAXUD:
            case OP_V512_PMAXUB:
            case OP_V512_PERMD:
            case OP_V512_PERMPS:
            case OP_V512_MINPS: case OP_V512_MAXPS: case OP_V512_MINPD: case OP_V512_MAXPD:
            case OP_V512_PMINSQ: case OP_V512_PMAXSQ: case OP_V512_PMINUQ: case OP_V512_PMAXUQ:
            case OP_V512_PSLLVD: case OP_V512_PSRLVD: case OP_V512_PSRAVD: case OP_V512_PSLLVQ: case OP_V512_PSRLVQ: case OP_V512_PSRAVQ:
            case OP_V512_CVTNE2PS2BF16:
            case OP_V512_CVTNEPS2BF16:
            case OP_V512_DPBF16PS:
            case OP_V512_FMADD231PH:
            case OP_V512_COMIEQSH:
            case OP_V512_COMILTSH:
            case OP_V512_COMILESH:
            case OP_V512_COMIGTSH:
            case OP_V512_COMIGESH:
            case OP_V512_COMINEQSH:
            case OP_V512_CVTSI2SH:
            case OP_V512_CVTSI642SH:
            case OP_V512_CVTSH2SI:
            case OP_V512_CVTSH2SI64:
            case OP_V512_CVTTSH2SI:
            case OP_V512_CVTTSH2SI64:
            case OP_V512_ADDSH:
            case OP_V512_SUBSH:
            case OP_V512_MULSH:
            case OP_V512_DIVSH:
            case OP_V512_MINSH:
            case OP_V512_MAXSH:
            case OP_V512_SQRTSH:
            case OP_V512_CVTSS2SH:
            case OP_V512_CVTSH2SS:
            case OP_V512_CVTSD2SH:
            case OP_V512_CVTSH2SD:
            case OP_V512_FMADD132SH:
            case OP_V512_FMSUB132SH:
            case OP_V512_FNMADD132SH:
            case OP_V512_FNMSUB132SH:
            case OP_V512_FMADDCPH:
            case OP_V512_FCMADDCPH:
            case OP_V512_MULCPH:
            case OP_V512_CMULCPH:
            case OP_V512_MAXPH:
            case OP_V512_MINPH:
            case OP_V512_DIVPH:
            case OP_V512_MULPH:
            case OP_V512_SUBPH:
            case OP_V512_ADDPH:
            case OP_V512_MULTISHIFTQB:
            case OP_V512_PERMI2B:
            case OP_V512_PERMT2B:
            case OP_V512_PERMB:
            case OP_V512_DPWSSDS:
            case OP_V512_DPWSSD:
            case OP_V512_DPBUSDS:
            case OP_V512_DPBUSD:
            case OP_V512_MADD52LO:
                fprintf(f, "%s zmm%u, zmm%u, zmm%u%s", ir_opcode_name(instr->op), instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->cond == 2 ? "{k1}{z}" : (instr->cond == 1 ? "{k1}" : ""));
                break;
            case OP_V512_CONFLICTD: case OP_V512_CONFLICTQ:
            case OP_V512_POPCNTQ:
            case OP_V512_POPCNTD:
            case OP_V512_CVTDQ2PS: case OP_V512_CVTPS2DQ: case OP_V512_CVTTPS2DQ: case OP_V512_SQRTPS: case OP_V512_SQRTPD: case OP_V512_PABSD: case OP_V512_PABSQ:
            case OP_V512_SQRTPH:
            case OP_V512_CVTPS2PHX:
            case OP_V512_CVTPH2PSX:
            case OP_V512_CVTW2PH:
            case OP_V512_CVTPH2W:
            case OP_V512_CVTTPH2W:
            case OP_V512_EXPANDD: case OP_V512_EXPANDQ:
            case OP_V512_COMPRESSD: case OP_V512_COMPRESSQ:
            case OP_V512_COMPRESSW: case OP_V512_COMPRESSB:
            case OP_V512_EXPANDW: case OP_V512_EXPANDB:
                fprintf(f, "%s zmm%u, zmm%u%s", ir_opcode_name(instr->op), instr->temp_dest, instr->temp_src1, instr->cond == 2 ? "{k1}{z}" : (instr->cond == 1 ? "{k1}" : ""));
                break;
            case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT: case OP_SVE_CNT:
            case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ST1: case OP_SVE_ST1_NARROW: case OP_SVE_PSTORE: case OP_SVE_PLOAD: case OP_SVE_ADD: case OP_SVE_SUB:
            case OP_SVE_MUL: case OP_SVE_DIV: case OP_SVE_AND: case OP_SVE_ORR:
            case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP: case OP_SVE_CMP: case OP_SVE_ADDV: case OP_SVE_QADD: case OP_SVE_QSUB:
            case OP_SVE_SMINV: case OP_SVE_SMAXV: case OP_SVE_UMAXV: case OP_SVE_UMINV: case OP_SVE_FMINV: case OP_SVE_FMAXV:
            case OP_RVV_VSETVLI: case OP_RVV_VLE: case OP_RVV_VLE_WIDEN: case OP_RVV_VSE: case OP_RVV_VSE_NARROW:
            case OP_RVV_VADD: case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM:
            case OP_RVV_VAND: case OP_RVV_VOR: case OP_RVV_VXOR:
            case OP_RVV_VCMP: case OP_RVV_VREDSUM: case OP_RVV_VREDMIN: case OP_RVV_VREDMAX:
            case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S:
            case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI: case OP_RVV_VSUXEI:
            case OP_V128_HADD: case OP_V128_HMIN: case OP_V128_HMAX:
            case OP_V128_LOAD_STRIDED: case OP_V128_LOAD_WIDEN: case OP_V128_MULHI: case OP_V128_SHR_IMM: case OP_V128_STORE_STRIDED: case OP_V128_STORE_NARROW:
            case OP_V128_GATHER: case OP_V128_SCATTER:
            case OP_V512_GATHERDPS: case OP_V512_SCATTERDPS:
            case OP_V512_PGATHERDD: case OP_V512_PSCATTERDD:
            case OP_V512_GATHERQPD: case OP_V512_SCATTERQPD:
            case OP_V512_PGATHERQQ: case OP_V512_PSCATTERQQ:
            case OP_V512_BROADCASTSS: case OP_V512_BROADCASTSD:
            case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND:
            case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND:
            case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST:
            case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST:
            case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS:
            case OP_V128_MASK_ADDPD: case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD:
            case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS: case OP_V256_MASK_DIVPS:
            case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD:
            case OP_V128_MASK_PINT: case OP_V256_MASK_PINT:
            case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST:
            case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST:
            case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST:
            case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST:
            case OP_V128_CMP: case OP_V128_SELECT:
            case OP_VMINPS: case OP_VMAXPS: case OP_VMINPD: case OP_VMAXPD:
            case OP_VPMINSD: case OP_VPMAXSD:
                fprintf(f, "%s d=%u, s1=%u, s2=%u, imm=%u", ir_opcode_name(instr->op), instr->temp_dest, instr->temp_src1, instr->temp_src2, instr->imm);
                break;
            case OP_VDIVPS: fprintf(f, "VDIVPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VADDPD: fprintf(f, "VADDPD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VSUBPD: fprintf(f, "VSUBPD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VMULPD: fprintf(f, "VMULPD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VDIVPD: fprintf(f, "VDIVPD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VMOVAPS: fprintf(f, "VMOVAPS xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                             break;
            case OP_VMOVAPD: fprintf(f, "VMOVAPD xmm%u, xmm%u", instr->temp_dest, instr->temp_src1);
                             break;
            case OP_VANDPS: fprintf(f, "VANDPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VXORPS: fprintf(f, "VXORPS xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VSHUFPS: fprintf(f, "VSHUFPS xmm%u, xmm%u, xmm%u, imm=%d", instr->temp_dest, instr->temp_src1, instr->temp_src2, (int)instr->imm);
                             break;
            case OP_VPADDB: fprintf(f, "VPADDB xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_X86_SSE2_PAIR:
                fprintf(f, "X86_SSE2_PAIR xmm%u, xmm%u, xmm%u, op=%d", instr->temp_dest,
                        instr->temp_src1, instr->temp_src2, (int)instr->imm);
                break;
            case OP_X86_CRYPTO128:
                fprintf(f, "X86_CRYPTO128 xmm%u, xmm%u, xmm%u, op=%d, imm8=%d",
                        instr->temp_dest, instr->temp_src1, instr->temp_src2,
                        (int)(instr->imm & 0xf), (int)((instr->imm >> 4) & 0xff));
                break;
            case OP_VPSUBB: fprintf(f, "VPSUBB xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VPADDW: fprintf(f, "VPADDW xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VPSUBW: fprintf(f, "VPSUBW xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VPMULLW: fprintf(f, "VPMULLW xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                             break;
            case OP_VPADDD: fprintf(f, "VPADDD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VPSUBD: fprintf(f, "VPSUBD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_VPMULLD: fprintf(f, "VPMULLD xmm%u, xmm%u, xmm%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                            break;
            case OP_LABEL: fprintf(f, "L%u:", instr->label_idx);
                           break;
            case OP_JMP_INDIRECT: fprintf(f, "JMP_INDIRECT r%u", instr->temp_src1);
                                  break;
            case OP_LEA_LABEL: fprintf(f, "LEA_LABEL r%u, L%u", instr->temp_dest, instr->label_idx);
                               break;
            case OP_SETJMP: fprintf(f, "SETJMP [r%u], L%u", instr->temp_src1, instr->label_idx);
                            break;
            case OP_LONGJMP: fprintf(f, "LONGJMP [r%u], r%u", instr->temp_src1, instr->temp_src2);
                             break;
            case OP_NONLOCAL_GOTO: fprintf(f, "NONLOCAL_GOTO r%u, r%u -> fn%d:L%u",
                              instr->temp_src1, instr->temp_src2,
                              (int)instr->imm64, instr->label_idx);
                             break;
            case OP_PROLOGUE: fprintf(f, "PROLOGUE %lld", (long long)instr->imm64);
                              break;
            case OP_EPILOGUE: fprintf(f, "EPILOGUE");
                              break;
            case OP_NOP: fprintf(f, "NOP");
                         break;
            case OP_DEAD: fprintf(f, "DEAD");
                          break;
            case OP_MOV_REG: fprintf(f, "MOV_REG r%u, r%u", instr->temp_dest, instr->temp_src1);
                             break;
            case OP_MOV_GLOBAL: fprintf(f, "MOV_GLOBAL r%u, %s", instr->temp_dest, (char*)instr->imm64);
                                break;
            case OP_VLA_ALLOC: fprintf(f, "VLA_ALLOC r%u, r%u", instr->temp_dest, instr->temp_src1);
                               break;
            case OP_CALLEE_SAVE_STORES: fprintf(f, "CALLEE_SAVE_STORES mask=0x%llx", (unsigned long long)instr->imm64);
                                       break;
            case OP_CALLEE_SAVE_LOADS: fprintf(f, "CALLEE_SAVE_LOADS mask=0x%llx", (unsigned long long)instr->imm64);
                                       break;
            case OP_PARAM_SAVE_INT: fprintf(f, "PARAM_SAVE_INT reg=%d offset=%lld", (int)instr->imm, (long long)instr->imm64);
                                    break;
            case OP_PARAM_SAVE_FP: fprintf(f, "PARAM_SAVE_FP reg=%d offset=%lld", (int)instr->imm, (long long)instr->imm64);
                                   break;
            case OP_PARAM_LOAD: fprintf(f, "PARAM_LOAD r%u, %s_arg=%d", instr->temp_dest, instr->cond ? "fp" : "int", (int)instr->imm);
                                break;
            case OP_VARIADIC_SPILL: fprintf(f, "VARIADIC_SPILL param_count=%d base_offset=%lld", (int)instr->imm, (long long)instr->imm64);
                                    break;
            case OP_ATOMIC_XADD: fprintf(f, "ATOMIC_XADD r%u, [r%u], r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                 break;
            case OP_ATOMIC_XCHG: fprintf(f, "ATOMIC_XCHG r%u, [r%u], r%u", instr->temp_dest, instr->temp_src1, instr->temp_src2);
                                 break;
            case OP_SYSCALL: fprintf(f, "SYSCALL args=%u", instr->temp_dest);
                             break;
            case OP_CLONE: fprintf(f, "CLONE args=%u", instr->temp_dest);
                           break;
            case OP_CALL_ARG: fprintf(f, "CALL_ARG r%u (is_fp=%u, stack_pos=%u)", instr->temp_src1, instr->cond, instr->width);
                              break;
            case OP_CALL_FPSLOT: fprintf(f, "CALL_FPSLOT kind=%u off=%lld", instr->cond, (long long)instr->imm64);
                                 break;
            case OP_CALL_RANGE: fprintf(f, "CALL_RANGE pos=%u count=%d off=%lld", instr->width, (int)instr->imm, (long long)instr->imm64);
                                break;
            case OP_STORE_BYTE: fprintf(f, "STORE_BYTE [fp%+d], r%u", (int)instr->imm, instr->temp_src1);
                                break;
            case OP_STORE_16: fprintf(f, "STORE_16 [fp%+d], r%u", (int)instr->imm, instr->temp_src1);
                              break;
            case OP_LOAD_BYTE: fprintf(f, "LOAD_BYTE r%u, [r%d+fp%+d]", instr->temp_dest, (int)instr->temp_src1, (int)instr->imm);
                               break;
            case OP_LOAD_16: fprintf(f, "LOAD_16 r%u, [r%d+fp%+d]", instr->temp_dest, (int)instr->temp_src1, (int)instr->imm);
                             break;
            case OP_CMP_ZERO: fprintf(f, "CMP_ZERO r%u", instr->temp_src1);
                              break;
            case OP_LOAD_32: fprintf(f, "LOAD_32 r%u, [r%u]", instr->temp_dest, instr->temp_src1);
                             break;
            case OP_STORE_32: fprintf(f, "STORE_32 [r%u], r%u", instr->temp_src2, instr->temp_src1);
                              break;
            case OP_STORE_64: fprintf(f, "STORE_64 [r%u], r%u", instr->temp_src2, instr->temp_src1);
                              break;
            case OP_DEREF: fprintf(f, "DEREF r%u, r%u", instr->temp_dest, instr->temp_src1);
                           break;
            default: fprintf(f, "OP_%u", instr->op);
                     break;
        }

        /* Print flag annotations */
        fprintf(f, " [flags_out=");
        if (instr->flags_out == REG_FLAGS) fprintf(f, "r0");
        else fprintf(f, "r%u", instr->flags_out);
        fprintf(f, "] [flags_in=");
        if (instr->flags_in == REG_FLAGS) fprintf(f, "r0");
        else fprintf(f, "r%u", instr->flags_in);
        fprintf(f, "]");

        /* Sprint 118: C99 width mark (type-tag verifier input). The mark's
         * logical width is `w` (signed, w in {1,2,4,8}) or `w-8` (unsigned,
         * w in {9,10,12}); exotic bit-field marks (e.g. 40/48) are printed
         * raw. OP_OVF_TRAP reuses the field as CHECK metadata. Ops that
         * reuse .width for call/asm payload metadata are excluded. */
        if (instr->width != 0 && instr->op != OP_CALL && instr->op != OP_CALL_ARG &&
            instr->op != OP_CALL_FPSLOT && instr->op != OP_CALL_RANGE &&
            instr->op != OP_ASM && instr->op != OP_ASM_ARG) {
            fprintf(f, " [w=%u]", instr->width);
        }
        if ((instr->op == OP_DIV || instr->op == OP_MOD) && instr->cond != 0)
            fprintf(f, " [u]");
        fprintf(f, "\n");
    }

    /* Sprint 118: per-temp value-type tag table (type-tag verifier input).
     * Only tagged temps are listed; NONE (0) is omitted. */
    if (c->ir.type_tags && c->ir.type_tags_hi > 0) {
        fprintf(f, "# temp tags:");
        for (uint32_t id = 0; id < c->ir.type_tags_hi; id++) {
            ZcTypeRef tag = c->ir.type_tags[id];
            if (tag == 0) continue;
            const char *cls = zc_tag_class(tag) == ZC_TAGCLS_INT ? "int" :
                              zc_tag_class(tag) == ZC_TAGCLS_UINT ? "uint" :
                              zc_tag_class(tag) == ZC_TAGCLS_FLOAT ? "float" :
                              zc_tag_class(tag) == ZC_TAGCLS_INT128 ? "int128" :
                              zc_tag_class(tag) == ZC_TAGCLS_UINT128 ? "uint128" :
                              zc_tag_class(tag) == ZC_TAGCLS_COMPLEX ? "complex" :
                              zc_tag_class(tag) == ZC_TAGCLS_VECTOR ? "vector" :
                              zc_tag_class(tag) == ZC_TAGCLS_PTR ? "ptr" : "?";
            if (zc_tag_class(tag) == ZC_TAGCLS_PTR)
                fprintf(f, " r%u=%s", (unsigned)id, cls);
            else
                fprintf(f, " r%u=%s,%d", (unsigned)id, cls, zc_tag_width_bytes(tag));
        }
        fprintf(f, "\n");
    }
}

void ir_call_meta_collect(const ZeroCCCompiler *c, size_t call_idx, IRCallMeta *out) {
    memset(out, 0, sizeof(*out));
    if (!c) return;
    const Instr *buf = ir_get_buffer(c);
    if (!buf) return;
    size_t n = ir_get_count(c);
    size_t k = call_idx + 1;
    while (k < n && buf[k].op == OP_CALL_ARG) {
        k++;
    }
    while (k < n) {
        const Instr *in = &buf[k];
        if (in->op == OP_CALL_FPSLOT) {
            if (out->fp_count < IR_CALL_MAX_ARGS) {
                out->fp_offsets[out->fp_count] = (int32_t)in->imm64;
                out->fp_kinds[out->fp_count] = in->cond;
                out->fp_count++;
            }
            k++;
        } else if (in->op == OP_CALL_RANGE) {
            out->range_pos = (int)in->width;
            out->range_count = (int)in->imm;
            out->range_off = (int32_t)in->imm64;
            k++;
        } else {
            break;
        }
    }
}
