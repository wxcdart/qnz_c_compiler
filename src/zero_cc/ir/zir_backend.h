#ifndef ZERO_CC_IR_ZIR_BACKEND_H
#define ZERO_CC_IR_ZIR_BACKEND_H

#include <stdbool.h>
#include <stddef.h>

#include "zero_cc/ir/zir_print.h"
#include "zero_cc/driver/driver_opts.h"

struct ZeroCCCompiler;

/* Backend entry for the textual IR format (zir 1.0), M1 slice 4
 * (Sprint 636).  Normative spec: docs/ir_text_format.md section 4.
 *
 * zc_zir_compile_module consumes a loaded hosted module model
 * (zir_print.h, built by zc_zir_load_text or by hand) and emits it
 * into the compiler's output sections exactly as a C translation
 * unit would: globals and rodata are laid out in .data/.rodata and
 * registered as symbols, externs and functions are registered in
 * the function table, and each function body is translated to the
 * internal Instr stream with the frame model synthesized from the
 * declared signature -- parameter saves into frame slots, the
 * CALL_ARG/FPSLOT call stream with per-argument class and caller
 * stack position, and RET staged to the return convention -- then
 * run through the shared backend tail (optimization, register
 * allocation, machine-code or assembly emission).  Producer text
 * never names a frame offset; that synthesis is this file's job.
 *
 * The compiler must already be initialized for the target
 * (zero_cc_init_compiler_with_target) with options set, as in
 * compile_object_single.  64-bit targets only in this slice:
 * aarch32/riscv32 modules are refused with a diagnostic (their
 * scalar ABI word streams are not yet synthesized here), as is a
 * module whose `target` constraint names another ISA.  Errors are
 * error-returning, never aborts: on failure err holds a one-line
 * diagnostic and the compiler may hold partial output, so callers
 * discard it.  Symbol name pointers in the emitted stream borrow
 * the module's storage, which must outlive emission (it does: the
 * whole module compiles inside this call).
 */
bool zc_zir_compile_module(struct ZeroCCCompiler *c,
                           const ZcZirModule *module,
                           char *err, size_t err_cap);

/* Driver entry: load+compile one .zir input, write object/asm; frees source and comp. */
typedef int (*ZcZirWriteFn)(struct ZeroCCCompiler *, CompileOptions *,
                            const char *, const char *);
int zc_zir_compile_input(struct ZeroCCCompiler *comp, CompileOptions *opts,
                         const char *input, const char *asm_path,
                         const char *output_path, char *source, ZcZirWriteFn write_fn);

/* Driver entry for JIT (--run, Sprint 702): if input is .zir,
 * load+compile it into comp with jit.mode set (host x86-64 only).
 * Returns 1 handled (caller executes+frees comp), 0 not .zir
 * (source untouched), -1 error (source and comp freed). */
int zc_zir_try_jit_tu(struct ZeroCCCompiler *comp, CompileOptions *opts,
                      const char *input, char *source);

/* Driver entry for --emit-zir: load one .zir input and print its
 * canonical printer form to opts->output_file (or stdout).  This is
 * the external round-trip surface used by the M1 parity gate; C
 * inputs are rejected because C lowering is not a zir producer. */
int zc_zir_emit_canonical(CompileOptions *opts);

#endif /* ZERO_CC_IR_ZIR_BACKEND_H */
