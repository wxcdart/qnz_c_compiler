/* Canonical zir 1.0 printer (M1 slice 2, Sprint 631).  See zir_print.h
 * for the input model and field conventions; docs/ir_text_format.md is
 * the normative spec and tools/verify/hosted_ir_registry.tsv fixes the
 * operand shape of every producer op printed here. */
#include "zero_cc/ir/zir_print.h"

#include <stdarg.h>
#include <string.h>

typedef struct {
    const ZcZirModule *module;
    const ZcZirDecl *decl;
    FILE *out;
    char *err;
    size_t err_cap;
    size_t instr_index; /* current body index, for diagnostics */
    bool failed;
} ZirPrinter;

static bool zir_fail(ZirPrinter *p, const char *fmt, ...) {
    if (!p->failed && p->err && p->err_cap > 0) {
        char detail[192];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(detail, sizeof(detail), fmt, ap);
        va_end(ap);
        if (p->decl && p->decl->kind == ZC_ZIR_DECL_FUNC) {
            snprintf(p->err, p->err_cap, "@%s instr %zu: %s",
                     p->decl->name ? p->decl->name : "?", p->instr_index, detail);
        } else if (p->decl) {
            snprintf(p->err, p->err_cap, "@%s: %s",
                     p->decl->name ? p->decl->name : "?", detail);
        } else {
            snprintf(p->err, p->err_cap, "%s", detail);
        }
    }
    p->failed = true;
    return false;
}

static bool zir_is_ident(const char *s) {
    if (!s || !*s) return false;
    for (const char *c = s; *c; c++) {
        bool alpha = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') ||
                     *c == '_' || *c == '.' || *c == '$';
        bool digit = *c >= '0' && *c <= '9';
        if (!alpha && !(digit && c != s)) return false;
    }
    return true;
}

static const char *zir_type_name(ZcZirType t) {
    switch (t) {
        case ZC_ZIR_VOID: return "void";
        case ZC_ZIR_I8: return "i8";
        case ZC_ZIR_I16: return "i16";
        case ZC_ZIR_I32: return "i32";
        case ZC_ZIR_I64: return "i64";
        case ZC_ZIR_F32: return "f32";
        case ZC_ZIR_F64: return "f64";
        case ZC_ZIR_PTR: return "ptr";
    }
    return NULL;
}

static void zir_print_escaped(ZirPrinter *p, const uint8_t *bytes, size_t n) {
    fputc('"', p->out);
    for (size_t i = 0; i < n; i++) {
        uint8_t b = bytes[i];
        switch (b) {
            case '"': fputs("\\\"", p->out); break;
            case '\\': fputs("\\\\", p->out); break;
            case '\n': fputs("\\n", p->out); break;
            case '\r': fputs("\\r", p->out); break;
            case '\t': fputs("\\t", p->out); break;
            case '\0': fputs("\\0", p->out); break;
            default:
                if (b >= 0x20 && b < 0x7f) {
                    fputc(b, p->out);
                } else {
                    fprintf(p->out, "\\x%02x", b);
                }
                break;
        }
    }
    fputc('"', p->out);
}

static bool zir_print_temp(ZirPrinter *p, uint32_t temp) {
    if (temp == TEMP_NONE) return zir_fail(p, "missing required temp operand");
    for (size_t i = 0; i < p->decl->param_count; i++) {
        if (p->decl->params[i].temp == temp) {
            fprintf(p->out, "%%%s", p->decl->params[i].name);
            return true;
        }
    }
    fprintf(p->out, "%%t%u", temp);
    return true;
}

static bool zir_print_dest(ZirPrinter *p, const Instr *in) {
    if (in->temp_dest == TEMP_NONE) return zir_fail(p, "%s requires a destination temp",
                                                    ir_opcode_name((Opcode)in->op));
    if (!zir_print_temp(p, in->temp_dest)) return false;
    fputs(" = ", p->out);
    return true;
}

static bool zir_print_width(ZirPrinter *p, const Instr *in) {
    switch (in->width) {
        case 0: return true; /* w64, omitted in canonical form */
        case 1: fputs(", w8", p->out); return true;
        case 2: fputs(", w16", p->out); return true;
        case 4: fputs(", w32", p->out); return true;
        case 9: fputs(", wu8", p->out); return true;
        case 10: fputs(", wu16", p->out); return true;
        case 12: fputs(", wu32", p->out); return true;
        default: return zir_fail(p, "%s carries out-of-range width mark %u",
                                 ir_opcode_name((Opcode)in->op), in->width);
    }
}

static bool zir_memory_op(uint16_t op) {
    switch (op) {
        case OP_DEREF: case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32:
        case OP_STORE_64: case OP_VLOADSS: case OP_VLOADSD:
        case OP_VSTORESS: case OP_VSTORESD:
            return true;
        default:
            return false;
    }
}

static bool zir_print_metadata(ZirPrinter *p, const Instr *in) {
    if (in->alias_group != 0 && !zir_memory_op(in->op)) {
        return zir_fail(p, "!noalias is only valid on a load/store instruction");
    }
    if (in->alias_group != 0) fprintf(p->out, " !noalias(%u)", in->alias_group);
    if (p->module->source_file && in->line != 0) {
        fputs(" !loc(", p->out);
        zir_print_escaped(p, (const uint8_t *)p->module->source_file,
                          strlen(p->module->source_file));
        fprintf(p->out, ", %u, %u)", in->line, in->col);
    }
    return true;
}

static const char *zir_symbol_name(ZirPrinter *p, const Instr *in) {
    const char *name = (const char *)(uintptr_t)in->imm64;
    if (!zir_is_ident(name)) {
        zir_fail(p, "%s carries an invalid symbol name", ir_opcode_name((Opcode)in->op));
        return NULL;
    }
    return name;
}

/* Producer-op shape classes, mirroring the registry operand column. */
typedef enum {
    ZS_NONE,        /* NOP, DEAD */
    ZS_IMM,         /* MOV_IMM */
    ZS_FIMM,        /* FMOV_IMM */
    ZS_SYMBOL,      /* LEA_RIP, MOV_GLOBAL */
    ZS_COPY,        /* MOV_REG, FMOV, extends, loads, converts: dest, src1 */
    ZS_BINOP_W,     /* ADD..SAR: dest, src1, src2, width */
    ZS_UNOP_W,      /* NEG, NOT: dest, src1, width */
    ZS_CMP,         /* CMP: src1, src2, width */
    ZS_CMP_ZERO,    /* CMP_ZERO: src1, width */
    ZS_COND_SET,    /* COND_SET: dest, cc */
    ZS_STORE,       /* STORE_*, VSTORE*: src1, src2 */
    ZS_LABEL,       /* LABEL: label definition */
    ZS_JMP,         /* JMP: label */
    ZS_BRANCH,      /* JE, JNE: src1, label */
    ZS_CALL,        /* CALL: symbol, callargs (CALL_ARG stream) */
    ZS_RET,         /* RET: src1 or nothing */
    ZS_INTERNAL,    /* loader-synthesized only: refuse */
    ZS_NOT_HOSTED   /* outside HOSTED_V1: refuse */
} ZirShape;

static ZirShape zir_shape_of(uint16_t op) {
    switch (op) {
        case OP_NOP: case OP_DEAD: return ZS_NONE;
        case OP_MOV_IMM: return ZS_IMM;
        case OP_FMOV_IMM: return ZS_FIMM;
        case OP_LEA_RIP: case OP_MOV_GLOBAL: return ZS_SYMBOL;
        case OP_MOV_REG: case OP_FMOV:
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
        case OP_DEREF: case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_CVTTSD2SI: case OP_CVTSI2SD:
        case OP_VLOADSS: case OP_VLOADSD:
        case OP_CVTSS2SD: case OP_CVTSD2SS: case OP_CVTTSD2SS:
            return ZS_COPY;
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
        case OP_AND: case OP_OR: case OP_XOR:
        case OP_SHL: case OP_SHR: case OP_SAR:
            return ZS_BINOP_W;
        case OP_NEG: case OP_NOT: return ZS_UNOP_W;
        case OP_CMP: return ZS_CMP;
        case OP_CMP_ZERO: return ZS_CMP_ZERO;
        case OP_COND_SET: return ZS_COND_SET;
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64:
        case OP_VSTORESS: case OP_VSTORESD:
            return ZS_STORE;
        case OP_LABEL: return ZS_LABEL;
        case OP_JMP: return ZS_JMP;
        case OP_JE: case OP_JNE: return ZS_BRANCH;
        case OP_CALL: return ZS_CALL;
        case OP_RET: return ZS_RET;
        case OP_ADD_IMM: case OP_SUB_IMM: return ZS_BINOP_W; /* special-cased below */
        case OP_FADD: case OP_FSUB: case OP_FMUL: case OP_FDIV: return ZS_BINOP_W;
        case OP_MOV_MEM: case OP_MOV: case OP_LEA:
        case OP_CALL_ARG: case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP:
        case OP_PARAM_LOAD: case OP_FLOAD: case OP_FSTORE:
            return ZS_INTERNAL;
        default: return ZS_NOT_HOSTED;
    }
}

static bool zir_is_fp_binop(uint16_t op) {
    return op == OP_FADD || op == OP_FSUB || op == OP_FMUL || op == OP_FDIV;
}

/* Print one instruction; returns the number of body entries consumed
 * (CALL also consumes its CALL_ARG stream), or 0 on refusal. */
static size_t zir_print_instr(ZirPrinter *p, size_t idx) {
    const Instr *in = &p->decl->body[idx];
    p->instr_index = idx;
    ZirShape shape = zir_shape_of(in->op);
    if (shape == ZS_INTERNAL) {
        zir_fail(p, "%s is loader-internal and has no producer text form",
                 ir_opcode_name((Opcode)in->op));
        return 0;
    }
    if (shape == ZS_NOT_HOSTED) {
        zir_fail(p, "%s is outside the HOSTED_V1 subset", ir_opcode_name((Opcode)in->op));
        return 0;
    }
    if (shape == ZS_LABEL) {
        fprintf(p->out, "L%u:\n", in->label_idx);
        return 1;
    }

    fputs("  ", p->out);
    bool has_dest = shape == ZS_IMM || shape == ZS_FIMM || shape == ZS_SYMBOL ||
                    shape == ZS_COPY || shape == ZS_BINOP_W || shape == ZS_UNOP_W ||
                    shape == ZS_COND_SET ||
                    (shape == ZS_CALL && in->temp_dest != TEMP_NONE);
    if (has_dest && !zir_print_dest(p, in)) return 0;
    fputs(ir_opcode_name((Opcode)in->op), p->out);

    size_t consumed = 1;
    switch (shape) {
        case ZS_NONE:
            break;
        case ZS_IMM:
            fprintf(p->out, " %lld", (long long)in->imm64);
            break;
        case ZS_FIMM:
            fprintf(p->out, " f64:0x%016llx", (unsigned long long)(uint64_t)in->imm64);
            break;
        case ZS_SYMBOL: {
            const char *name = zir_symbol_name(p, in);
            if (!name) return 0;
            fprintf(p->out, " @%s", name);
            break;
        }
        case ZS_COPY:
            fputc(' ', p->out);
            if (!zir_print_temp(p, in->temp_src1)) return 0;
            break;
        case ZS_BINOP_W:
            if (in->op == OP_ADD_IMM || in->op == OP_SUB_IMM) {
                if (in->temp_dest != in->temp_src1 || in->temp_dest != in->temp_src2) {
                    zir_fail(p, "%s must be in in-place form (dest, src1, src2 one temp)",
                             ir_opcode_name((Opcode)in->op));
                    return 0;
                }
                fputc(' ', p->out);
                if (!zir_print_temp(p, in->temp_src1)) return 0;
                fputs(", ", p->out);
                if (!zir_print_temp(p, in->temp_src2)) return 0;
                fprintf(p->out, ", %lld", (long long)in->imm64);
            } else {
                fputc(' ', p->out);
                if (!zir_print_temp(p, in->temp_src1)) return 0;
                fputs(", ", p->out);
                if (!zir_print_temp(p, in->temp_src2)) return 0;
                if (zir_is_fp_binop(in->op)) {
                    if (in->width != 0) {
                        zir_fail(p, "%s carries a width mark", ir_opcode_name((Opcode)in->op));
                        return 0;
                    }
                } else if (!zir_print_width(p, in)) {
                    return 0;
                }
            }
            break;
        case ZS_UNOP_W:
            fputc(' ', p->out);
            if (!zir_print_temp(p, in->temp_src1)) return 0;
            if (!zir_print_width(p, in)) return 0;
            break;
        case ZS_CMP:
            fputc(' ', p->out);
            if (!zir_print_temp(p, in->temp_src1)) return 0;
            fputs(", ", p->out);
            if (!zir_print_temp(p, in->temp_src2)) return 0;
            if (!zir_print_width(p, in)) return 0;
            break;
        case ZS_CMP_ZERO:
            fputc(' ', p->out);
            if (!zir_print_temp(p, in->temp_src1)) return 0;
            if (!zir_print_width(p, in)) return 0;
            break;
        case ZS_COND_SET: {
            static const char *const cc_names[] = {"lt", "le", "gt", "ge", "eq", "ne"};
            if (in->cond > CC_NE) {
                zir_fail(p, "COND_SET carries out-of-range condition %u", in->cond);
                return 0;
            }
            fprintf(p->out, " %s", cc_names[in->cond]);
            break;
        }
        case ZS_STORE:
            fputc(' ', p->out);
            if (!zir_print_temp(p, in->temp_src1)) return 0;
            fputs(", ", p->out);
            if (!zir_print_temp(p, in->temp_src2)) return 0;
            break;
        case ZS_JMP:
            fprintf(p->out, " L%u", in->label_idx);
            break;
        case ZS_BRANCH:
            fputc(' ', p->out);
            if (!zir_print_temp(p, in->temp_src1)) return 0;
            fprintf(p->out, ", L%u", in->label_idx);
            break;
        case ZS_RET:
            if (in->temp_src1 != TEMP_NONE) {
                fputc(' ', p->out);
                if (!zir_print_temp(p, in->temp_src1)) return 0;
            }
            break;
        case ZS_CALL: {
            const char *name = zir_symbol_name(p, in);
            if (!name) return 0;
            if (in->imm < 0) {
                zir_fail(p, "CALL carries a negative argument count");
                return 0;
            }
            size_t argc = (size_t)in->imm;
            size_t stream_args = 0;
            while (idx + 1 + stream_args < p->decl->body_count &&
                   p->decl->body[idx + 1 + stream_args].op == OP_CALL_ARG) {
                stream_args++;
            }
            size_t inline_args = argc < 2 ? argc : 2;
            if (stream_args != argc - inline_args) {
                zir_fail(p, "CALL argument count %zu disagrees with its CALL_ARG stream (%zu)",
                         argc, stream_args);
                return 0;
            }
            if ((argc >= 1 && in->temp_src1 == TEMP_NONE) ||
                (argc >= 2 && in->temp_src2 == TEMP_NONE)) {
                zir_fail(p, "CALL is missing an inline argument temp");
                return 0;
            }
            fprintf(p->out, " @%s(", name);
            for (size_t a = 0; a < argc; a++) {
                if (a > 0) fputs(", ", p->out);
                uint32_t arg = a == 0 ? in->temp_src1
                               : a == 1 ? in->temp_src2
                                        : p->decl->body[idx + 1 + (a - 2)].temp_src1;
                if (!zir_print_temp(p, arg)) return 0;
            }
            fputc(')', p->out);
            consumed = 1 + stream_args;
            break;
        }
        default:
            zir_fail(p, "unprintable shape");
            return 0;
    }
    if (!zir_print_metadata(p, in)) return 0;
    fputc('\n', p->out);
    return consumed;
}

static bool zir_print_params(ZirPrinter *p, bool with_names) {
    for (size_t i = 0; i < p->decl->param_count; i++) {
        const ZcZirParam *param = &p->decl->params[i];
        const char *type = zir_type_name(param->type);
        if (!type || param->type == ZC_ZIR_VOID) {
            return zir_fail(p, "parameter %zu has an invalid type", i);
        }
        if (i > 0) fputs(", ", p->out);
        fputs(type, p->out);
        if (with_names) {
            if (!zir_is_ident(param->name)) {
                return zir_fail(p, "parameter %zu has an invalid name", i);
            }
            fprintf(p->out, " %%%s", param->name);
            if (param->noalias_group != 0) {
                fprintf(p->out, " !noalias(%u)", param->noalias_group);
            }
        }
    }
    return true;
}

static bool zir_print_decl(ZirPrinter *p) {
    const ZcZirDecl *d = p->decl;
    if (!zir_is_ident(d->name)) return zir_fail(p, "invalid symbol name");
    if (d->is_private && d->binding == ZC_ZIR_BIND_WEAK) {
        return zir_fail(p, "declaration cannot be both private and weak");
    }
    ZcZirBinding bind = zc_zir_decl_binding(d);
    if (bind != ZC_ZIR_BIND_DEFAULT && bind != ZC_ZIR_BIND_PRIVATE &&
        bind != ZC_ZIR_BIND_WEAK) {
        return zir_fail(p, "invalid symbol binding");
    }
    if (d->visibility != ZC_ZIR_VIS_DEFAULT &&
        d->visibility != ZC_ZIR_VIS_HIDDEN &&
        d->visibility != ZC_ZIR_VIS_PROTECTED) {
        return zir_fail(p, "invalid symbol visibility");
    }
    if (bind == ZC_ZIR_BIND_PRIVATE && d->kind == ZC_ZIR_DECL_EXTERN) {
        return zir_fail(p, "extern declaration cannot be private");
    }
    if (bind == ZC_ZIR_BIND_PRIVATE && d->visibility != ZC_ZIR_VIS_DEFAULT) {
        return zir_fail(p, "private declaration cannot have non-default visibility");
    }
    if (bind == ZC_ZIR_BIND_PRIVATE) fputs("private ", p->out);
    else if (bind == ZC_ZIR_BIND_WEAK) fputs("weak ", p->out);
    if (d->visibility == ZC_ZIR_VIS_HIDDEN) fputs("hidden ", p->out);
    else if (d->visibility == ZC_ZIR_VIS_PROTECTED) fputs("protected ", p->out);
    switch (d->kind) {
        case ZC_ZIR_DECL_GLOBAL: {
            const char *type = zir_type_name(d->type);
            if (!type || d->type == ZC_ZIR_VOID) return zir_fail(p, "global has an invalid type");
            fprintf(p->out, "global @%s : %s", d->name, type);
            if (d->has_init) {
                if (d->type == ZC_ZIR_F64) {
                    fprintf(p->out, " = f64:0x%016llx", (unsigned long long)d->init_f64_bits);
                } else if (d->type == ZC_ZIR_F32) {
                    fprintf(p->out, " = f32:0x%08llx",
                            (unsigned long long)(uint32_t)d->init_f64_bits);
                } else {
                    fprintf(p->out, " = %lld", (long long)d->init_i64);
                }
            }
            if (d->align != 0) fprintf(p->out, " align %u", d->align);
            fputc('\n', p->out);
            return true;
        }
        case ZC_ZIR_DECL_RODATA:
            fprintf(p->out, "rodata @%s : bytes = ", d->name);
            zir_print_escaped(p, d->bytes, d->byte_count);
            if (d->align != 0) fprintf(p->out, " align %u", d->align);
            fputc('\n', p->out);
            return true;
        case ZC_ZIR_DECL_EXTERN: {
            const char *ret = zir_type_name(d->type);
            if (!ret) return zir_fail(p, "extern has an invalid return type");
            fprintf(p->out, "extern @%s : fn(", d->name);
            if (!zir_print_params(p, false)) return false;
            fprintf(p->out, ") -> %s\n", ret);
            return true;
        }
        case ZC_ZIR_DECL_FUNC: {
            const char *ret = zir_type_name(d->type);
            if (!ret) return zir_fail(p, "function has an invalid return type");
            fprintf(p->out, "func @%s(", d->name);
            if (!zir_print_params(p, true)) return false;
            fprintf(p->out, ") -> %s {\n", ret);
            for (size_t i = 0; i < d->body_count;) {
                /* CMP/CMP_ZERO flags are consumed by the immediately
                 * following COND_SET (spec section 5); a stream that
                 * breaks adjacency has no canonical text form. */
                if ((d->body[i].op == OP_CMP || d->body[i].op == OP_CMP_ZERO) &&
                    (i + 1 >= d->body_count || d->body[i + 1].op != OP_COND_SET)) {
                    p->instr_index = i;
                    return zir_fail(p, "%s is not immediately followed by COND_SET",
                                    ir_opcode_name((Opcode)d->body[i].op));
                }
                size_t consumed = zir_print_instr(p, i);
                if (consumed == 0) return false;
                i += consumed;
            }
            fputs("}\n", p->out);
            return true;
        }
    }
    return zir_fail(p, "invalid declaration kind");
}

bool zc_zir_print_module(const ZcZirModule *module, FILE *out,
                         char *err, size_t err_cap) {
    if (!module || !out) {
        if (err && err_cap > 0) snprintf(err, err_cap, "null module or output");
        return false;
    }
    ZirPrinter p = {module, NULL, out, err, err_cap, 0, false};
    fputs("zir 1.0\n", out);
    if (module->name) {
        fputs("module ", out);
        zir_print_escaped(&p, (const uint8_t *)module->name, strlen(module->name));
        fputc('\n', out);
    }
    if (module->target) {
        if (!zir_is_ident(module->target)) return zir_fail(&p, "invalid target name");
        fprintf(out, "target %s\n", module->target);
    }
    for (size_t i = 0; i < module->decl_count; i++) {
        p.decl = &module->decls[i];
        p.instr_index = 0;
        fputc('\n', out);
        if (!zir_print_decl(&p)) return false;
    }
    return !p.failed && ferror(out) == 0;
}
