#ifndef ZERO_CC_IR_LOWERING_ASM_TEMPLATE_H
#define ZERO_CC_IR_LOWERING_ASM_TEMPLATE_H

#include "zero_cc/ir/asm_named_slot.h"

static bool lower_asm_validate_template(ZeroCCCompiler *c, const ZeroCCAsmStmt *as,
                                        const IRAsmArgs *aa) {
    /* Validate the template's operand references (the text emitter cannot
     * report a clean diagnostic for a bad %N). */
    for (const char *tp = as->template_str; *tp; tp++) {
        if (*tp != '%' || !tp[1]) continue;
        if (tp[1] == '%') { tp++; continue; }
        const char *after_slot = tp + 1;
        int width = 0;
        int named_slot = zc_asm_decode_named_slot(&after_slot, &width);
        if (named_slot >= 0) {
            if (named_slot >= aa->op_count) {
                diag_report_error_at_token(c, "asm template references an out-of-range named operand");
                c->diag.had_error = 1;
                return false;
            }
            tp = after_slot - 1;
            continue;
        }
        if (tp[1] == 'l') {
            if (tp[2] >= '0' && tp[2] <= '9') {
                int n = tp[2] - '0';
                if (n >= aa->op_count + aa->goto_label_count && n >= aa->goto_label_count) {
                    diag_report_error_at_token(c, "asm template references an out-of-range label operand");
                    c->diag.had_error = 1;
                    return false;
                }
                tp += 2;
                continue;
            } else if (tp[2] == '[') {
                const char *close_b = strchr(tp + 3, ']');
                if (!close_b) {
                    diag_report_error_at_token(c, "asm template has unclosed '%l['");
                    c->diag.had_error = 1;
                    return false;
                }
                char lname[64];
                size_t llen = (size_t)(close_b - (tp + 3));
                if (llen >= sizeof(lname)) llen = sizeof(lname) - 1;
                memcpy(lname, tp + 3, llen);
                lname[llen] = '\0';
                bool found = false;
                for (int li = 0; li < aa->goto_label_count; li++) {
                    if (strcmp(aa->goto_label_names[li], lname) == 0) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    diag_report_error_at_token(c, "asm template references an unknown label operand '%s'", lname);
                    c->diag.had_error = 1;
                    return false;
                }
                tp = close_b;
                continue;
            }
        }
        if (tp[1] < '0' || tp[1] > '9') continue;
        int inout_cnt = 0;
        for (int oi = 0; oi < as->out_count; oi++) {
            if (as->out_constraints[oi][0] == '+') inout_cnt++;
        }
        if (tp[1] - '0' >= aa->op_count + inout_cnt + aa->goto_label_count) {
            diag_report_error_at_token(c, "asm template references an out-of-range operand");
            c->diag.had_error = 1;
            return false;
        }
    }
    return true;
}

#endif
