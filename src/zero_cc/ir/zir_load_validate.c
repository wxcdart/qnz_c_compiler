/* zir loader validation (Sprint 641 split from zir_load.c): symbol
 * existence/kind, call arity and per-argument/result classes against
 * declared signatures, and the HOSTED_V1 verifier run per function. */
#include "zero_cc/ir/zir_load_internal.h"

#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/ir/zir_ops.h"

static const ZirDeclImpl *zir_find_decl(ZirImpl *im, const char *name) {
    for (size_t i = 0; i < im->decl_count; i++)
        if (strcmp(im->decls[i].v.name, name) == 0) return &im->decls[i];
    return NULL;
}

bool zir_validate_refs(ZirParser *p) {
    ZirImpl *im = p->impl;
    for (size_t di = 0; di < im->decl_count; di++) {
        ZirDeclImpl *decl = &im->decls[di];
        if (decl->v.kind != ZC_ZIR_DECL_FUNC) continue;
        for (size_t i = 0; i < decl->v.body_count; i++) {
            const Instr *in = &decl->body[i];
            if (in->op != OP_LEA_RIP && in->op != OP_MOV_GLOBAL &&
                in->op != OP_CALL)
                continue;
            const char *name = (const char *)(uintptr_t)in->imm64;
            const ZirDeclImpl *target = zir_find_decl(im, name);
            uint32_t line = decl->body_lines[i];
            if (!target)
                return zir_fail_at(p, line, 1,
                                   "@%s references undeclared symbol '@%s' "
                                   "(no implicit declarations)",
                                   decl->v.name, name);
            if (in->op == OP_MOV_GLOBAL && target->v.kind != ZC_ZIR_DECL_GLOBAL)
                return zir_fail_at(p, line, 1,
                                   "MOV_GLOBAL target '@%s' is not a global", name);
            if (in->op == OP_MOV_GLOBAL &&
                target->v.type != ZC_ZIR_I64 && target->v.type != ZC_ZIR_PTR &&
                target->v.type != ZC_ZIR_F64)
                return zir_fail_at(p, line, 1,
                                   "MOV_GLOBAL target '@%s' is not an 8-byte global "
                                   "(use LEA_RIP plus a narrow load)", name);
            if (in->op != OP_CALL) continue;
            if (target->v.kind != ZC_ZIR_DECL_FUNC &&
                target->v.kind != ZC_ZIR_DECL_EXTERN)
                return zir_fail_at(p, line, 1,
                                   "CALL target '@%s' is not a function", name);
            size_t argc = (size_t)in->imm;
            if (argc != target->v.param_count)
                return zir_fail_at(p, line, 1,
                                   "CALL @%s takes %zu argument(s), got %zu",
                                   name, target->v.param_count, argc);
            bool void_ret = target->v.type == ZC_ZIR_VOID;
            if (void_ret && in->temp_dest != TEMP_NONE)
                return zir_fail_at(p, line, 1,
                                   "CALL @%s returns void but has a destination", name);
            if (!void_ret && in->temp_dest == TEMP_NONE)
                return zir_fail_at(p, line, 1,
                                   "CALL @%s returns a value but has no destination", name);
            if (!void_ret) {
                uint32_t dest = in->temp_dest;
                int want = zir_type_class(target->v.type);
                uint8_t have = dest < decl->temp_classes_cap
                                   ? decl->temp_classes[dest] : ZC_NONE;
                if (have != ZC_NONE && have != (uint8_t)want)
                    return zir_fail_at(p, line, 1,
                                       "CALL @%s result temp %%t%u has the wrong class",
                                       name, dest);
                if (dest < decl->temp_classes_cap)
                    decl->temp_classes[dest] = (uint8_t)want;
            }
            for (size_t a = 0; a < argc; a++) {
                uint32_t arg = a == 0 ? in->temp_src1
                               : a == 1 ? in->temp_src2
                                        : decl->body[i + 1 + (a - 2)].temp_src1;
                int want = zir_type_class(target->params[a].type);
                uint8_t have = arg < decl->temp_classes_cap
                                   ? decl->temp_classes[arg] : ZC_NONE;
                if (have != ZC_NONE && have != (uint8_t)want)
                    return zir_fail_at(p, line, 1,
                                       "CALL @%s argument %zu temp %%t%u has the wrong class",
                                       name, a, arg);
                if (arg < decl->temp_classes_cap && have == ZC_NONE)
                    decl->temp_classes[arg] = (uint8_t)want;
            }
        }
    }
    return true;
}

/* Run zc_ir_verify (HOSTED_V1) per function on a synthesized stream:
 * PARAM_LOAD definitions for parameters, CALL temp_dest packed with
 * the argument count (internal convention) plus a materialized result
 * definition after the CALL_ARG stream, RET value cleared (loader
 * already checked presence/class).  Diagnostics map back to source
 * lines through the index map. */
bool zir_verify_funcs(ZirParser *p) {
    ZirImpl *im = p->impl;
    for (size_t di = 0; di < im->decl_count; di++) {
        ZirDeclImpl *decl = &im->decls[di];
        if (decl->v.kind != ZC_ZIR_DECL_FUNC) continue;
        size_t cap = decl->v.param_count + decl->v.body_count * 2 + 4;
        Instr *buf = malloc(cap * sizeof *buf);
        size_t *index_map = malloc(cap * sizeof *index_map);
        if (!buf || !index_map) {
            free(buf);
            free(index_map);
            return zir_oom(p);
        }
        size_t n = 0;
        for (size_t i = 0; i < decl->v.param_count; i++) {
            Instr in = zir_instr(OP_PARAM_LOAD);
            in.temp_dest = decl->params[i].temp;
            in.imm = (int16_t)i;
            buf[n] = in;
            index_map[n] = 0;
            n++;
        }
        for (size_t i = 0; i < decl->v.body_count; i++) {
            Instr in = decl->body[i];
            uint32_t call_dest = TEMP_NONE;
            int call_dest_class = ZC_NONE;
            if (in.op == OP_CALL) {
                call_dest = in.temp_dest;
                if (call_dest != TEMP_NONE &&
                    call_dest < decl->temp_classes_cap)
                    call_dest_class = decl->temp_classes[call_dest];
                in.temp_dest = (uint32_t)in.imm; /* packed argc */
            }
            if (in.op == OP_RET && in.temp_src1 != TEMP_NONE) {
                /* Preserve the return-value read for definite
                 * assignment: RET's sig src1 slot is NONE. */
                Instr read = zir_instr(OP_MOV_REG);
                read.temp_dest = decl->max_temp_id + 1;
                read.temp_src1 = in.temp_src1;
                buf[n] = read;
                index_map[n] = i;
                n++;
                in.temp_src1 = TEMP_NONE;
            }
            buf[n] = in;
            index_map[n] = i;
            n++;
            if (in.op == OP_CALL && call_dest != TEMP_NONE) {
                /* Skip the CALL_ARG stream, then materialize result. */
                size_t stream = (size_t)in.imm > 2 ? (size_t)in.imm - 2 : 0;
                for (size_t s = 0; s < stream && i + 1 < decl->v.body_count; s++) {
                    i++;
                    buf[n] = decl->body[i];
                    index_map[n] = i;
                    n++;
                }
                Instr def = zir_instr(call_dest_class == ZC_FP
                                          ? OP_FMOV_IMM : OP_MOV_IMM);
                def.temp_dest = call_dest;
                buf[n] = def;
                index_map[n] = i;
                n++;
            }
        }
        ZcIrDiag diags[16];
        ZcIrDiagList list;
        memset(&list, 0, sizeof list);
        list.items = diags;
        list.cap = sizeof diags / sizeof diags[0];
        ZcIrVerifyOpts opts;
        memset(&opts, 0, sizeof opts);
        opts.next_temp_id = decl->max_temp_id + 2; /* + RET read scratch */
        opts.mode = ZC_VMODE_HOSTED_V1;
        opts.max_instrs = ZIR_MAX_INSTRS;
        opts.max_temps = ZIR_MAX_TEMP_ID;
        int rc = zc_ir_verify(buf, n, &opts, &list);
        if (rc != 0) {
            uint32_t line = decl->v.body_count ? decl->body_lines[0] : 1;
            const char *message = "verifier rejected the function";
            if (list.count > 0) {
                size_t at = list.items[0].instr_index;
                if (at < n) line = decl->body_lines[index_map[at]];
                message = list.items[0].message;
            }
            bool ok = zir_fail_at(p, line, 1, "@%s: %s", decl->v.name, message);
            free(buf);
            free(index_map);
            return ok;
        }
        free(buf);
        free(index_map);
    }
    return true;
}

