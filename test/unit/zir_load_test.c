/* zir loader test (M1 slice 3, Sprint 634): parse the all-producer-op
 * golden corpus and the spec fib example, printer round-trip byte
 * stability, negative corpus with file/line diagnostics, and a
 * deterministic mutation fuzz (never crash; successes round-trip). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/zir_load.h"

static int failures = 0;

static void check(const char *name, int ok) {
    if (!ok) { printf("  FAIL %s\n", name); failures++; }
    else printf("  ok %s\n", name);
}

static bool print_loaded(const ZcZirLoadedModule *loaded, char *buf, size_t cap) {
    FILE *f = tmpfile();
    if (!f) return false;
    char err[256] = "";
    bool ok = zc_zir_print_module(&loaded->module, f, err, sizeof err);
    long n = ftell(f);
    rewind(f);
    if (n < 0 || (size_t)n >= cap) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    if (!ok) printf("  (print failed: %s)\n", err);
    return ok;
}

/* Parse, print, re-parse, re-print: both prints byte-identical.
 * When expected is non-NULL the first print must equal it exactly. */
static void round_trip(const char *name, const char *text, const char *expected) {
    static char buf1[32768], buf2[32768];
    char err[512] = "";
    ZcZirLoadedModule loaded;
    bool ok = zc_zir_load_text(text, strlen(text), "case.zir", &loaded,
                               err, sizeof err);
    check(name, ok);
    if (!ok) { printf("  err: %s\n", err); return; }
    ok = print_loaded(&loaded, buf1, sizeof buf1);
    check("  prints", ok);
    if (expected) {
        int same = strcmp(buf1, expected) == 0;
        check("  canonical text byte-identical", same);
        if (!same) printf("---- got ----\n%s---- want ----\n%s----\n", buf1, expected);
    }
    zc_zir_loaded_free(&loaded);
    if (!ok) return;
    ok = zc_zir_load_text(buf1, strlen(buf1), "case.zir", &loaded,
                          err, sizeof err);
    check("  re-parses", ok);
    if (!ok) { printf("  err: %s\n", err); return; }
    ok = print_loaded(&loaded, buf2, sizeof buf2);
    check("  round-trip stable", ok && strcmp(buf1, buf2) == 0);
    zc_zir_loaded_free(&loaded);
}

static void negative(const char *name, const char *text) {
    char err[512] = "";
    ZcZirLoadedModule loaded;
    bool ok = zc_zir_load_text(text, strlen(text), "neg.zir", &loaded,
                               err, sizeof err);
    if (ok) {
        printf("  (%s unexpectedly loaded)\n", name);
        zc_zir_loaded_free(&loaded);
    } else {
        printf("  (%s rejected: %s)\n", name, err);
    }
    check(name, !ok && strncmp(err, "neg.zir:", 8) == 0);
}

static const char *const FIB =
    "zir 1.0\n"
    "module \"fib\"\n"
    "extern @puts : fn(ptr) -> i32\n"
    "rodata @msg : bytes = \"fib(20) = 6765\\n\" align 1\n"
    "global @counter : i64 = 0\n"
    "\n"
    "func @fib(i64 %n) -> i64 {\n"
    "entry:\n"
    "  CMP_ZERO %n\n"
    "  %c = COND_SET lt\n"
    "  JNE %c, base\n"
    "  %one = MOV_IMM 1\n"
    "  %d = SUB %n, %one\n"
    "  CMP_ZERO %d\n"
    "  %c = COND_SET le\n"
    "  JNE %c, base\n"
    "  %a = SUB %n, %one\n"
    "  %x = CALL @fib(%a)\n"
    "  %two = MOV_IMM 2\n"
    "  %b = SUB %n, %two\n"
    "  %y = CALL @fib(%b)\n"
    "  %r = ADD %x, %y\n"
    "  RET %r\n"
    "base:\n"
    "  RET %n\n"
    "}\n"
    "\n"
    "func @main() -> i32 {\n"
    "entry:\n"
    "  %p = LEA_RIP @msg\n"
    "  %ignored = CALL @puts(%p)\n"
    "  %z = MOV_IMM 0\n"
    "  RET %z\n"
    "}\n";

static const char *const GOLDEN_TEXT =
    "zir 1.0\n"
    "module \"golden\"\n"
    "\n"
    "extern @puts : fn(ptr) -> i32\n"
    "\n"
    "extern @helper : fn(i64, i64, i64) -> i64\n"
    "\n"
    "extern @sink : fn(i64) -> void\n"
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


static uint64_t rng_state = 0x634634634634634ULL;
static uint64_t rng_next(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

/* Deterministic mutation fuzz: mutated corpus text must never crash
 * the loader; anything that loads must print and round-trip. */
static void mutation_fuzz(void) {
    static char mutated[32768];
    static char printed[32768], reprinted[32768];
    const char *seeds[2] = {GOLDEN_TEXT, FIB};
    int loaded_ok = 0, rejected = 0, bad = 0;
    for (int iter = 0; iter < 6000; iter++) {
        const char *seed = seeds[iter % 2];
        size_t len = strlen(seed);
        memcpy(mutated, seed, len + 1);
        int mutations = 1 + (int)(rng_next() % 4);
        for (int m = 0; m < mutations && len > 0; m++) {
            size_t at = (size_t)(rng_next() % len);
            unsigned kind = (unsigned)(rng_next() % 3);
            if (kind == 0) {
                mutated[at] = (char)(32 + rng_next() % 95);
            } else if (kind == 1 && len > 1) {
                memmove(mutated + at, mutated + at + 1, len - at);
                len--;
            } else if (len + 2 < sizeof mutated) {
                memmove(mutated + at + 1, mutated + at, len - at + 1);
                mutated[at] = (char)(32 + rng_next() % 95);
                len++;
            }
        }
        char err[512] = "";
        ZcZirLoadedModule loaded;
        if (!zc_zir_load_text(mutated, len, "fuzz.zir", &loaded,
                              err, sizeof err)) {
            rejected++;
            continue;
        }
        loaded_ok++;
        bool ok = print_loaded(&loaded, printed, sizeof printed);
        zc_zir_loaded_free(&loaded);
        if (ok) {
            ok = zc_zir_load_text(printed, strlen(printed), "fuzz.zir",
                                  &loaded, err, sizeof err);
            if (ok) {
                ok = print_loaded(&loaded, reprinted, sizeof reprinted) &&
                     strcmp(printed, reprinted) == 0;
                zc_zir_loaded_free(&loaded);
            }
        }
        if (!ok) {
            bad++;
            printf("  fuzz iter %d loaded but did not round-trip: %s\n", iter, err);
            if (bad > 3) break;
        }
    }
    printf("  fuzz: %d loaded, %d rejected, %d bad\n", loaded_ok, rejected, bad);
    check("mutation fuzz round-trips", bad == 0 && loaded_ok > 0);
}

int main(void) {
    printf("Testing zir loader...\n");
    round_trip("golden all-producer-op corpus loads", GOLDEN_TEXT, GOLDEN_TEXT);
    round_trip("spec fib example loads", FIB, NULL);
    round_trip("metadata/target/drop module loads",
               "zir 1.9\n"
               "module \"meta\"\n"
               "target riscv64\n"
               "private rodata @s : bytes = \"a\\x00b\" align 4\n"
               "global @pi : f32 = 1.5 align 4\n"
               "func @id(ptr %p !noalias(2)) -> ptr {\n"
               "  !drop(%p)\n"
               "  RET %p !loc(\"meta.py\", 12, 4)\n"
               "}\n",
               NULL);
    round_trip("binding and visibility qualifiers round-trip",
               "zir 1.0\n"
               "\nweak protected extern @ext_fn : fn(i64) -> i64\n"
               "\nhidden global @g_hid : i64 = 11\n"
               "\nweak hidden global @g_wh : i64 = 22\n"
               "\nprotected rodata @r_prot : bytes = \"ok\"\n"
               "\nhidden func @f_hid() -> i64 {\n"
               "  %t16 = MOV_IMM 1\n"
               "  RET %t16\n"
               "}\n"
               "\nweak protected func @f_wp() -> i64 {\n"
               "  %t16 = MOV_IMM 2\n"
               "  RET %t16\n"
               "}\n",
               "zir 1.0\n"
               "\nweak protected extern @ext_fn : fn(i64) -> i64\n"
               "\nhidden global @g_hid : i64 = 11\n"
               "\nweak hidden global @g_wh : i64 = 22\n"
               "\nprotected rodata @r_prot : bytes = \"ok\"\n"
               "\nhidden func @f_hid() -> i64 {\n"
               "  %t16 = MOV_IMM 1\n"
               "  RET %t16\n"
               "}\n"
               "\nweak protected func @f_wp() -> i64 {\n"
               "  %t16 = MOV_IMM 2\n"
               "  RET %t16\n"
               "}\n");
    round_trip("reversed visibility+binding canonicalizes",
               "zir 1.0\nhidden weak func @rev() -> void {\n  RET\n}\n",
               "zir 1.0\n\nweak hidden func @rev() -> void {\n  RET\n}\n");

    negative("missing header",
             "func @f() -> void {\n  RET\n}\n");
    negative("unsupported major",
             "zir 2.0\nfunc @f() -> void {\n  RET\n}\n");
    negative("loader-internal opcode",
             "zir 1.0\nfunc @f(i64 %n) -> void {\n  PARAM_SAVE_INT 0\n  RET\n}\n");
    negative("unknown opcode",
             "zir 1.0\nfunc @f() -> void {\n  FROB\n  RET\n}\n");
    negative("non-hosted opcode",
             "zir 1.0\nfunc @f() -> void {\n  PUSH\n  RET\n}\n");
    negative("duplicate symbol",
             "zir 1.0\nglobal @g : i64\nglobal @g : i32\n");
    negative("undeclared symbol",
             "zir 1.0\nfunc @f() -> i64 {\n  %p = LEA_RIP @missing\n  RET %p\n}\n");
    negative("call arity mismatch",
             "zir 1.0\nextern @g : fn(i64) -> void\n"
             "func @f() -> void {\n  CALL @g()\n  RET\n}\n");
    negative("call dest on void callee",
             "zir 1.0\nextern @g : fn() -> void\n"
             "func @f() -> void {\n  %r = CALL @g()\n  RET\n}\n");
    negative("call missing dest",
             "zir 1.0\nextern @g : fn() -> i64\n"
             "func @f() -> void {\n  CALL @g()\n  RET\n}\n");
    negative("call arg class mismatch",
             "zir 1.0\nextern @g : fn(f64) -> void\n"
             "func @f(i64 %n) -> void {\n  CALL @g(%n)\n  RET\n}\n");
    negative("ret value in void function",
             "zir 1.0\nfunc @f(i64 %n) -> void {\n  RET %n\n}\n");
    negative("ret missing value",
             "zir 1.0\nfunc @f() -> i64 {\n  RET\n}\n");
    negative("ret class mismatch",
             "zir 1.0\nfunc @f(f64 %x) -> i64 {\n  RET %x\n}\n");
    negative("cmp without cond_set",
             "zir 1.0\nfunc @f(i64 %n) -> void {\n  CMP_ZERO %n\n  RET\n}\n");
    negative("cond_set without cmp",
             "zir 1.0\nfunc @f() -> i64 {\n  %c = COND_SET eq\n  RET %c\n}\n");
    negative("non-in-place add_imm",
             "zir 1.0\nfunc @f(i64 %n) -> i64 {\n"
             "  %r = ADD_IMM %n, %n, 1\n  RET %r\n}\n");
    negative("undefined label",
             "zir 1.0\nfunc @f() -> void {\n  JMP nowhere\n}\n");
    negative("duplicate label",
             "zir 1.0\nfunc @f() -> void {\nL0:\nL0:\n  RET\n}\n");
    negative("use before definite assignment",
             "zir 1.0\nfunc @f(i64 %n) -> i64 {\n"
             "  CMP_ZERO %n\n  %c = COND_SET eq\n  JNE %c, join\n"
             "  %r = MOV_IMM 1\njoin:\n  RET %r\n}\n");
    negative("falls off end",
             "zir 1.0\nfunc @f() -> void {\n  NOP\n}\n");
    negative("unknown metadata",
             "zir 1.0\nfunc @f() -> void {\n  NOP !bogus(1)\n  RET\n}\n");
    negative("bad width",
             "zir 1.0\nfunc @f(i64 %n) -> i64 {\n"
             "  %r = ADD %n, %n, w7\n  RET %r\n}\n");
    negative("bad condition",
             "zir 1.0\nfunc @f(i64 %n) -> i64 {\n"
             "  CMP_ZERO %n\n  %c = COND_SET hs\n  RET %c\n}\n");
    negative("dest on store",
             "zir 1.0\nfunc @f(ptr %p, i64 %n) -> void {\n"
             "  %r = STORE_64 %p, %n\n  RET\n}\n");
    negative("missing dest",
             "zir 1.0\nfunc @f(i64 %n) -> i64 {\n"
             "  ADD %n, %n\n  RET %n\n}\n");
    negative("fp operand in integer op",
             "zir 1.0\nfunc @f(f64 %x, i64 %n) -> i64 {\n"
             "  %r = ADD %x, %n\n  RET %r\n}\n");
    negative("global initializer out of range",
             "zir 1.0\nglobal @g : i8 = 1000\n");
    negative("bad align",
             "zir 1.0\nglobal @g : i64 align 3\n");
    negative("unterminated string",
             "zir 1.0\nrodata @s : bytes = \"abc\n");
    negative("trailing input",
             "zir 1.0\nfunc @f() -> void {\n  RET RET\n}\n");
    negative("integer literal overflow",
             "zir 1.0\nfunc @f() -> i64 {\n"
             "  %r = MOV_IMM 99999999999999999999\n  RET %r\n}\n");
    negative("noalias on call",
             "zir 1.0\nextern @g : fn(ptr) -> i64\n"
             "func @f(ptr %p) -> i64 {\n  %r = CALL @g(%p) !noalias(1)\n  RET %r\n}\n");
    negative("noalias on arithmetic",
             "zir 1.0\nfunc @f(i64 %n) -> i64 {\n"
             "  %r = ADD %n, %n !noalias(2)\n  RET %r\n}\n");
    negative("duplicate metadata",
             "zir 1.0\nfunc @f() -> void {\n"
             "  NOP !loc(\"a.c\", 1, 1) !loc(\"a.c\", 2, 2)\n  RET\n}\n");
    negative("mov_global narrow global",
             "zir 1.0\nglobal @g : i8 = 7\n"
             "func @f() -> i64 {\n  %r = MOV_GLOBAL @g\n  RET %r\n}\n");
    negative("drop undefined temp",
             "zir 1.0\nfunc @f() -> void {\n  !drop(%ghost)\n  RET\n}\n");
    negative("drop twice",
             "zir 1.0\nfunc @f(ptr %p) -> void {\n"
             "  !drop(%p)\n  !drop(%p)\n  RET\n}\n");
    negative("private extern",
             "zir 1.0\nprivate extern @g : fn() -> void\n");
    negative("ptr global nonzero initializer",
             "zir 1.0\nglobal @g : ptr = 12345\n");
    negative("global align below type size",
             "zir 1.0\nglobal @g : i64 align 1\n");
    negative("fp literal overflow",
             "zir 1.0\nfunc @f() -> void {\n  %x = FMOV_IMM 1e9999\n  RET\n}\n");
    negative("temp id over limit",
             "zir 1.0\nfunc @f() -> i64 {\n"
             "  %t1048577 = MOV_IMM 1\n  RET %t1048577\n}\n");
    negative("unknown target",
             "zir 1.0\ntarget sparc\nfunc @f() -> void {\n  RET\n}\n");
    negative("private weak conflict",
             "zir 1.0\nprivate weak func @f() -> void {\n  RET\n}\n");
    negative("weak private conflict",
             "zir 1.0\nweak private func @f() -> void {\n  RET\n}\n");
    negative("private hidden conflict",
             "zir 1.0\nprivate hidden func @f() -> void {\n  RET\n}\n");
    negative("private protected conflict",
             "zir 1.0\nprivate protected global @g : i64\n");
    negative("duplicate visibility conflict",
             "zir 1.0\nhidden protected func @f() -> void {\n  RET\n}\n");
    negative("qualifier on module",
             "zir 1.0\nhidden module \"m\"\n");
    negative("qualifier on target",
             "zir 1.0\nweak target x86_64\n");

    mutation_fuzz();

    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
