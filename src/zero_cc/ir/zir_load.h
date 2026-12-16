#ifndef ZERO_CC_IR_ZIR_LOAD_H
#define ZERO_CC_IR_ZIR_LOAD_H

#include <stdbool.h>
#include <stddef.h>

#include "zero_cc/ir/zir_print.h"

/* Loader for the textual IR format (zir 1.0), M1 slice 3 (Sprint 634).
 * Normative spec: docs/ir_text_format.md; operand shapes:
 * tools/verify/hosted_ir_registry.tsv.
 *
 * zc_zir_load_text parses producer text into the hosted module model
 * (zir_print.h) with owned storage, enforcing the spec's exactness
 * rules beyond the internal signature table: every registry operand
 * required and no others, ADD_IMM/SUB_IMM in-place form, CMP/COND_SET
 * adjacency, call/return presence and temp classes against declared
 * signatures, declared-symbol references, duplicate symbols/labels,
 * and unknown metadata rejected.  Loader-internal opcodes in producer
 * text are rejected.  Each function body is then run through
 * zc_ir_verify in HOSTED_V1 mode on a synthesized stream (parameter
 * loads prepended, call results materialized) so definite assignment,
 * label, fall-off-end, and operand-shape checks are the verifier's.
 *
 * Temp ids: %t<digits> keeps its number (canonical round-trip);
 * parameters and other named temps allocate above the largest %t id
 * in the body and never below 16 (the physical VREG space); %t<16>
 * remaps to an allocated user id.  Label ids allocate in first-mention order, so named
 * labels canonicalize to L<idx> under the printer.
 *
 * Errors are error-returning, never aborts: on failure err holds
 * "<filename>:<line>:<col>: error: <message>" and *out is zeroed.
 * Resource limits (text size, declarations, instructions, temps,
 * labels) are diagnostics.  !drop points are accepted and counted
 * (drop_count) with no action, per spec section 8.
 */

typedef struct {
    ZcZirModule module; /* view into owned storage; valid until free */
    size_t drop_count;  /* !drop pseudo-instructions accepted */
    void *impl;         /* owned storage; pass to zc_zir_loaded_free */
} ZcZirLoadedModule;

/* Parse text[0..len) as a zir module.  filename is used only in
 * diagnostics (NULL means "<zir>").  Returns true on success. */
bool zc_zir_load_text(const char *text, size_t len, const char *filename,
                      ZcZirLoadedModule *out, char *err, size_t err_cap);

/* Release a loaded module (NULL-safe; zeroes the struct). */
void zc_zir_loaded_free(ZcZirLoadedModule *loaded);

#endif /* ZERO_CC_IR_ZIR_LOAD_H */
