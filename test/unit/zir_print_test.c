/* Canonical zir printer golden test (M1 slice 2, Sprint 631).
 *
 * Builds a hosted module model covering every producer op in
 * tools/verify/hosted_ir_registry.tsv (the registry checker asserts
 * each producer op is named below) and compares the printed text
 * byte-for-byte with the golden canonical form.  Refusal cases cover
 * loader-internal and non-hosted opcodes, broken CMP/COND_SET
 * adjacency, non-in-place ADD_IMM, call-stream mismatch, and
 * out-of-range width/cond marks. */
#include <stdio.h>
#include <string.h>
#include "zero_cc/ir/zir_print.h"

static int failures = 0;

static void check(const char *name, int ok) {
    if (!ok) { printf("  FAIL %s\n", name); failures++; }
    else printf("  ok %s\n", name);
}

static Instr mk(uint16_t op, uint32_t d, uint32_t s1, uint32_t s2) {
    Instr in;
    memset(&in, 0, sizeof in);
    in.op = op;
    in.temp_dest = d;
    in.temp_src1 = s1;
    in.temp_src2 = s2;
    in.flags_out = 0xFF;
    in.flags_in = 0xFF;
    return in;
}

static Instr mk_imm(uint16_t op, uint32_t d, int64_t imm64) {
    Instr in = mk(op, d, TEMP_NONE, TEMP_NONE);
    in.imm64 = imm64;
    return in;
}

static Instr mk_sym(uint16_t op, uint32_t d, const char *name) {
    return mk_imm(op, d, (int64_t)(uintptr_t)name);
}

static Instr mk_w(uint16_t op, uint32_t d, uint32_t s1, uint32_t s2, uint8_t w) {
    Instr in = mk(op, d, s1, s2);
    in.width = w;
    return in;
}

static Instr mk_label(uint16_t op, uint32_t s1, uint16_t lbl) {
    Instr in = mk(op, TEMP_NONE, s1, TEMP_NONE);
    in.label_idx = lbl;
    return in;
}

/* Every producer op, in registry order groups.  Params: %n = t16,
 * %p = t17, %x = t18.  Semantics are not executed; shapes are. */
static size_t build_body(Instr *b) {
    size_t i = 0;
    b[i++] = mk_label(OP_LABEL, TEMP_NONE, 0);
    b[i++] = mk(OP_NOP, TEMP_NONE, TEMP_NONE, TEMP_NONE);
    b[i++] = mk_imm(OP_MOV_IMM, 20, -42);
    b[i++] = mk(OP_MOV_REG, 21, 16, TEMP_NONE);
    b[i++] = mk_sym(OP_LEA_RIP, 22, "msg");
    b[i++] = mk_sym(OP_MOV_GLOBAL, 23, "counter");
    b[i] = mk(OP_ADD_IMM, 21, 21, 21); b[i++].imm64 = 1;
    b[i] = mk(OP_SUB_IMM, 21, 21, 21); b[i++].imm64 = 2;
    b[i++] = mk_w(OP_ADD, 24, 21, 20, 4);
    b[i++] = mk_w(OP_SUB, 24, 24, 20, 0);
    b[i++] = mk_w(OP_MUL, 24, 24, 20, 12);
    b[i++] = mk_w(OP_DIV, 24, 24, 20, 0);
    b[i++] = mk_w(OP_MOD, 24, 24, 20, 0);
    b[i++] = mk_w(OP_NEG, 24, 24, TEMP_NONE, 1);
    b[i++] = mk_w(OP_AND, 24, 24, 20, 9);
    b[i++] = mk_w(OP_OR, 24, 24, 20, 0);
    b[i++] = mk_w(OP_XOR, 24, 24, 20, 2);
    b[i++] = mk_w(OP_NOT, 24, 24, TEMP_NONE, 0);
    b[i++] = mk_w(OP_SHL, 24, 24, 20, 0);
    b[i++] = mk_w(OP_SHR, 24, 24, 20, 10);
    b[i++] = mk_w(OP_SAR, 24, 24, 20, 0);
    b[i++] = mk_w(OP_CMP, TEMP_NONE, 24, 20, 4);
    b[i] = mk(OP_COND_SET, 25, TEMP_NONE, TEMP_NONE); b[i++].cond = CC_LT;
    b[i++] = mk_w(OP_CMP_ZERO, TEMP_NONE, 25, TEMP_NONE, 0);
    b[i] = mk(OP_COND_SET, 25, TEMP_NONE, TEMP_NONE); b[i++].cond = CC_NE;
    b[i++] = mk(OP_SEXT8, 26, 24, TEMP_NONE);
    b[i++] = mk(OP_SEXT16, 26, 26, TEMP_NONE);
    b[i++] = mk(OP_SEXT32, 26, 26, TEMP_NONE);
    b[i++] = mk(OP_ZEXT8, 26, 26, TEMP_NONE);
    b[i++] = mk(OP_ZEXT16, 26, 26, TEMP_NONE);
    b[i++] = mk(OP_ZEXT32, 26, 26, TEMP_NONE);
    b[i++] = mk(OP_DEREF, 27, 17, TEMP_NONE);
    b[i++] = mk(OP_LOAD_BYTE, 27, 17, TEMP_NONE);
    b[i++] = mk(OP_LOAD_16, 27, 17, TEMP_NONE);
    b[i++] = mk(OP_LOAD_32, 27, 17, TEMP_NONE);
    b[i++] = mk(OP_STORE_BYTE, TEMP_NONE, 17, 26);
    b[i++] = mk(OP_STORE_16, TEMP_NONE, 17, 26);
    b[i++] = mk(OP_STORE_32, TEMP_NONE, 17, 26);
    b[i++] = mk(OP_STORE_64, TEMP_NONE, 17, 26);
    b[i++] = mk_label(OP_JE, 25, 1);
    b[i++] = mk_label(OP_JNE, 25, 2);
    b[i++] = mk_label(OP_JMP, TEMP_NONE, 2);
    b[i++] = mk_label(OP_LABEL, TEMP_NONE, 1);
    b[i] = mk_sym(OP_CALL, 28, "helper"); b[i].imm = 3;
    b[i].temp_src1 = 24; b[i].temp_src2 = 26; i++;
    b[i++] = mk(OP_CALL_ARG, TEMP_NONE, 27, TEMP_NONE);
    b[i] = mk_sym(OP_CALL, TEMP_NONE, "sink"); b[i].imm = 1;
    b[i].temp_src1 = 28; i++;
    b[i++] = mk_label(OP_LABEL, TEMP_NONE, 2);
    b[i++] = mk(OP_DEAD, TEMP_NONE, TEMP_NONE, TEMP_NONE);
    b[i++] = mk_imm(OP_FMOV_IMM, 30, (int64_t)0x3FF8000000000000ULL); /* 1.5 */
    b[i++] = mk(OP_FMOV, 31, 18, TEMP_NONE);
    b[i++] = mk(OP_FADD, 31, 31, 30);
    b[i++] = mk(OP_FSUB, 31, 31, 30);
    b[i++] = mk(OP_FMUL, 31, 31, 30);
    b[i++] = mk(OP_FDIV, 31, 31, 30);
    b[i++] = mk(OP_CVTTSD2SI, 29, 31, TEMP_NONE);
    b[i++] = mk(OP_CVTSI2SD, 31, 29, TEMP_NONE);
    b[i++] = mk(OP_VLOADSS, 32, 17, TEMP_NONE);
    b[i++] = mk(OP_VLOADSD, 32, 17, TEMP_NONE);
    b[i++] = mk(OP_VSTORESS, TEMP_NONE, 17, 32);
    b[i++] = mk(OP_VSTORESD, TEMP_NONE, 17, 32);
    b[i++] = mk(OP_CVTSS2SD, 32, 32, TEMP_NONE);
    b[i++] = mk(OP_CVTSD2SS, 32, 32, TEMP_NONE);
    b[i++] = mk(OP_CVTTSD2SS, 32, 32, TEMP_NONE);
    b[i - 6].alias_group = 3; /* !noalias on the VLOADSD line */
    b[i - 2].line = 7; b[i - 2].col = 3;
    b[i++] = mk(OP_RET, TEMP_NONE, 29, TEMP_NONE);
    return i;
}

static const char *const GOLDEN =
    "zir 1.0\n"
    "module \"golden\"\n"
    "\n"
    "extern @puts : fn(ptr) -> i32\n"
    "\n"
    "rodata @msg : bytes = \"hi\\n\\x01\" align 1\n"
    "\n"
    "global @counter : i64 = 0\n"
    "\n"
    "private global @scale : f64 = f64:0x3ff8000000000000 align 8\n"
    "\n"
    "func @all(i64 %n, ptr %p !noalias(1), f64 %x) -> i64 {\n"
    "L0:\n"
    "  NOP\n"
    "  %t20 = MOV_IMM -42\n"
    "  %t21 = MOV_REG %n\n"
    "  %t22 = LEA_RIP @msg\n"
    "  %t23 = MOV_GLOBAL @counter\n"
    "  %t21 = ADD_IMM %t21, %t21, 1\n"
    "  %t21 = SUB_IMM %t21, %t21, 2\n"
    "  %t24 = ADD %t21, %t20, w32\n"
    "  %t24 = SUB %t24, %t20\n"
    "  %t24 = MUL %t24, %t20, wu32\n"
    "  %t24 = DIV %t24, %t20\n"
    "  %t24 = MOD %t24, %t20\n"
    "  %t24 = NEG %t24, w8\n"
    "  %t24 = AND %t24, %t20, wu8\n"
    "  %t24 = OR %t24, %t20\n"
    "  %t24 = XOR %t24, %t20, w16\n"
    "  %t24 = NOT %t24\n"
    "  %t24 = SHL %t24, %t20\n"
    "  %t24 = SHR %t24, %t20, wu16\n"
    "  %t24 = SAR %t24, %t20\n"
    "  CMP %t24, %t20, w32\n"
    "  %t25 = COND_SET lt\n"
    "  CMP_ZERO %t25\n"
    "  %t25 = COND_SET ne\n"
    "  %t26 = SEXT8 %t24\n"
    "  %t26 = SEXT16 %t26\n"
    "  %t26 = SEXT32 %t26\n"
    "  %t26 = ZEXT8 %t26\n"
    "  %t26 = ZEXT16 %t26\n"
    "  %t26 = ZEXT32 %t26\n"
    "  %t27 = DEREF %p\n"
    "  %t27 = LOAD_BYTE %p\n"
    "  %t27 = LOAD_16 %p\n"
    "  %t27 = LOAD_32 %p\n"
    "  STORE_BYTE %p, %t26\n"
    "  STORE_16 %p, %t26\n"
    "  STORE_32 %p, %t26\n"
    "  STORE_64 %p, %t26\n"
    "  JE %t25, L1\n"
    "  JNE %t25, L2\n"
    "  JMP L2\n"
    "L1:\n"
    "  %t28 = CALL @helper(%t24, %t26, %t27)\n"
    "  CALL @sink(%t28)\n"
    "L2:\n"
    "  DEAD\n"
    "  %t30 = FMOV_IMM f64:0x3ff8000000000000\n"
    "  %t31 = FMOV %x\n"
    "  %t31 = FADD %t31, %t30\n"
    "  %t31 = FSUB %t31, %t30\n"
    "  %t31 = FMUL %t31, %t30\n"
    "  %t31 = FDIV %t31, %t30\n"
    "  %t29 = CVTTSD2SI %t31\n"
    "  %t31 = CVTSI2SD %t29\n"
    "  %t32 = VLOADSS %p\n"
    "  %t32 = VLOADSD %p !noalias(3)\n"
    "  VSTORESS %p, %t32\n"
    "  VSTORESD %p, %t32\n"
    "  %t32 = CVTSS2SD %t32\n"
    "  %t32 = CVTSD2SS %t32 !loc(\"golden.c\", 7, 3)\n"
    "  %t32 = CVTTSD2SS %t32\n"
    "  RET %t29\n"
    "}\n"
    "\n"
    "func @noop() -> void {\n"
    "  RET\n"
    "}\n";

static bool print_to_string(const ZcZirModule *m, char *buf, size_t cap, char *err) {
    FILE *f = tmpfile();
    if (!f) return false;
    bool ok = zc_zir_print_module(m, f, err, 256);
    long n = ftell(f);
    rewind(f);
    if (n < 0 || (size_t)n >= cap) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    return ok;
}

static void refusal(const char *name, Instr *body, size_t n) {
    static const ZcZirParam params[] = {{"n", ZC_ZIR_I64, 16, 0}};
    ZcZirDecl decl = {0};
    decl.kind = ZC_ZIR_DECL_FUNC;
    decl.name = "f";
    decl.type = ZC_ZIR_I64;
    decl.params = params;
    decl.param_count = 1;
    decl.body = body;
    decl.body_count = n;
    ZcZirModule m = {0};
    m.decls = &decl;
    m.decl_count = 1;
    char buf[4096];
    char err[256] = "";
    bool ok = print_to_string(&m, buf, sizeof buf, err);
    if (ok) printf("  (%s unexpectedly printed)\n", name);
    else printf("  (%s refused: %s)\n", name, err);
    check(name, !ok && err[0] != '\0');
}

int main(void) {
    printf("Testing canonical zir printer...\n");
    Instr body[96];
    size_t body_count = build_body(body);
    Instr noop_body[] = {mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE)};
    static const ZcZirParam puts_params[] = {{NULL, ZC_ZIR_PTR, TEMP_NONE, 0}};
    static const ZcZirParam all_params[] = {
        {"n", ZC_ZIR_I64, 16, 0},
        {"p", ZC_ZIR_PTR, 17, 1},
        {"x", ZC_ZIR_F64, 18, 0},
    };
    static const uint8_t msg_bytes[] = {'h', 'i', '\n', 0x01};
    ZcZirDecl decls[6];
    memset(decls, 0, sizeof decls);
    decls[0].kind = ZC_ZIR_DECL_EXTERN;
    decls[0].name = "puts";
    decls[0].type = ZC_ZIR_I32;
    decls[0].params = puts_params;
    decls[0].param_count = 1;
    decls[1].kind = ZC_ZIR_DECL_RODATA;
    decls[1].name = "msg";
    decls[1].bytes = msg_bytes;
    decls[1].byte_count = sizeof msg_bytes;
    decls[1].align = 1;
    decls[2].kind = ZC_ZIR_DECL_GLOBAL;
    decls[2].name = "counter";
    decls[2].type = ZC_ZIR_I64;
    decls[2].has_init = true;
    decls[3].kind = ZC_ZIR_DECL_GLOBAL;
    decls[3].name = "scale";
    decls[3].is_private = true;
    decls[3].type = ZC_ZIR_F64;
    decls[3].has_init = true;
    decls[3].init_f64_bits = 0x3FF8000000000000ULL;
    decls[3].align = 8;
    decls[4].kind = ZC_ZIR_DECL_FUNC;
    decls[4].name = "all";
    decls[4].type = ZC_ZIR_I64;
    decls[4].params = all_params;
    decls[4].param_count = 3;
    decls[4].body = body;
    decls[4].body_count = body_count;
    decls[5].kind = ZC_ZIR_DECL_FUNC;
    decls[5].name = "noop";
    decls[5].type = ZC_ZIR_VOID;
    decls[5].body = noop_body;
    decls[5].body_count = 1;

    ZcZirModule m = {0};
    m.name = "golden";
    m.source_file = "golden.c";
    m.decls = decls;
    m.decl_count = 6;
    static char buf[16384];
    char err[256] = "";
    bool ok = print_to_string(&m, buf, sizeof buf, err);
    check("golden module prints", ok);
    if (!ok) printf("  err: %s\n", err);
    int same = strcmp(buf, GOLDEN) == 0;
    check("golden text byte-identical", same);
    if (!same) {
        printf("---- got ----\n%s---- want ----\n%s----\n", buf, GOLDEN);
    }
    /* Determinism: a second print is byte-identical. */
    static char buf2[16384];
    ok = print_to_string(&m, buf2, sizeof buf2, err);
    check("printer deterministic", ok && strcmp(buf, buf2) == 0);

    Instr internal[] = {mk(OP_PARAM_SAVE_INT, TEMP_NONE, TEMP_NONE, TEMP_NONE)};
    refusal("loader-internal op refused", internal, 1);
    Instr call_arg[] = {mk(OP_CALL_ARG, TEMP_NONE, 16, TEMP_NONE)};
    refusal("orphan CALL_ARG refused", call_arg, 1);
    Instr non_hosted[] = {mk(OP_PUSH, TEMP_NONE, 16, TEMP_NONE)};
    refusal("non-hosted op refused", non_hosted, 1);
    Instr bad_adj[] = {
        mk_w(OP_CMP, TEMP_NONE, 16, 16, 0),
        mk(OP_NOP, TEMP_NONE, TEMP_NONE, TEMP_NONE),
    };
    refusal("CMP without COND_SET refused", bad_adj, 2);
    Instr bad_inplace[] = {mk(OP_ADD_IMM, 20, 16, 16)};
    refusal("non-in-place ADD_IMM refused", bad_inplace, 1);
    Instr bad_call[] = {mk_sym(OP_CALL, 20, "g")};
    bad_call[0].imm = 3;
    bad_call[0].temp_src1 = 16;
    bad_call[0].temp_src2 = 16;
    refusal("call stream mismatch refused", bad_call, 1);
    Instr bad_width[] = {mk_w(OP_ADD, 20, 16, 16, 3)};
    refusal("out-of-range width refused", bad_width, 1);
    Instr bad_cond[] = {
        mk_w(OP_CMP_ZERO, TEMP_NONE, 16, TEMP_NONE, 0),
        mk(OP_COND_SET, 20, TEMP_NONE, TEMP_NONE),
    };
    bad_cond[1].cond = 9;
    refusal("out-of-range cond refused", bad_cond, 2);
    Instr missing[] = {mk(OP_ADD, 20, TEMP_NONE, 16)};
    refusal("missing temp refused", missing, 1);

    /* Sprint 1505 (Joint 6.1): symbol binding and visibility printing & refusals. */
    {
        ZcZirDecl qdecls[5];
        memset(qdecls, 0, sizeof qdecls);
        qdecls[0].kind = ZC_ZIR_DECL_EXTERN;
        qdecls[0].name = "ext_w";
        qdecls[0].binding = ZC_ZIR_BIND_WEAK;
        qdecls[0].visibility = ZC_ZIR_VIS_PROTECTED;
        qdecls[0].type = ZC_ZIR_VOID;
        qdecls[1].kind = ZC_ZIR_DECL_GLOBAL;
        qdecls[1].name = "g_wh";
        qdecls[1].binding = ZC_ZIR_BIND_WEAK;
        qdecls[1].visibility = ZC_ZIR_VIS_HIDDEN;
        qdecls[1].type = ZC_ZIR_I64;
        qdecls[1].has_init = true;
        qdecls[1].init_i64 = 7;
        qdecls[2].kind = ZC_ZIR_DECL_RODATA;
        qdecls[2].name = "r_p";
        qdecls[2].visibility = ZC_ZIR_VIS_PROTECTED;
        qdecls[2].bytes = msg_bytes;
        qdecls[2].byte_count = 2;
        qdecls[3].kind = ZC_ZIR_DECL_FUNC;
        qdecls[3].name = "f_h";
        qdecls[3].visibility = ZC_ZIR_VIS_HIDDEN;
        qdecls[3].type = ZC_ZIR_VOID;
        qdecls[3].body = noop_body;
        qdecls[3].body_count = 1;
        qdecls[4].kind = ZC_ZIR_DECL_FUNC;
        qdecls[4].name = "f_wh";
        qdecls[4].binding = ZC_ZIR_BIND_WEAK;
        qdecls[4].visibility = ZC_ZIR_VIS_HIDDEN;
        qdecls[4].type = ZC_ZIR_VOID;
        qdecls[4].body = noop_body;
        qdecls[4].body_count = 1;
        ZcZirModule qm = {0};
        qm.decls = qdecls;
        qm.decl_count = 5;
        char qbuf[4096];
        char qerr[256] = "";
        bool qok = print_to_string(&qm, qbuf, sizeof qbuf, qerr);
        const char *qwant =
            "zir 1.0\n"
            "\nweak protected extern @ext_w : fn() -> void\n"
            "\nweak hidden global @g_wh : i64 = 7\n"
            "\nprotected rodata @r_p : bytes = \"hi\"\n"
            "\nhidden func @f_h() -> void {\n  RET\n}\n"
            "\nweak hidden func @f_wh() -> void {\n  RET\n}\n";
        check("binding/visibility canonical print", qok && strcmp(qbuf, qwant) == 0);
        if (!qok || strcmp(qbuf, qwant) != 0)
            printf("  got:\n%s  err: %s\n", qbuf, qerr);

        ZcZirDecl bad_decl = {0};
        ZcZirModule bm = {0};
        bm.decls = &bad_decl;
        bm.decl_count = 1;
        bad_decl.kind = ZC_ZIR_DECL_FUNC;
        bad_decl.name = "bad_pw";
        bad_decl.is_private = true;
        bad_decl.binding = ZC_ZIR_BIND_WEAK;
        bad_decl.type = ZC_ZIR_VOID;
        bad_decl.body = noop_body;
        bad_decl.body_count = 1;
        check("private+weak refused", !print_to_string(&bm, qbuf, sizeof qbuf, qerr));

        bad_decl.is_private = false;
        bad_decl.binding = ZC_ZIR_BIND_PRIVATE;
        bad_decl.visibility = ZC_ZIR_VIS_HIDDEN;
        check("private+hidden refused", !print_to_string(&bm, qbuf, sizeof qbuf, qerr));

        bad_decl.kind = ZC_ZIR_DECL_EXTERN;
        bad_decl.visibility = ZC_ZIR_VIS_DEFAULT;
        bad_decl.body = NULL;
        bad_decl.body_count = 0;
        check("private extern refused", !print_to_string(&bm, qbuf, sizeof qbuf, qerr));
    }

    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
