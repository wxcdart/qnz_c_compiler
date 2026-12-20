#ifndef ZERO_CC_IR_ASM_NAMED_SLOT_H
#define ZERO_CC_IR_ASM_NAMED_SLOT_H

/* Canonical IR template reference, decoded just after '%': [N] or [Nw],
 * where N is 0..15 and w is a canonical register-size letter. Only the
 * named-operand normalizer produces this form. Brackets delimit the slot
 * and width so adjacent source text is never part of the reference. */
static inline int zc_asm_decode_named_slot(const char **cursor, int *width) {
    const char *p = *cursor;
    if (*p++ != '[' || *p < '0' || *p > '9') return -1;
    int slot = *p++ - '0';
    if (slot == 1 && *p >= '0' && *p <= '5') slot = 10 + (*p++ - '0');
    int bits = 0;
    switch (*p) {
        case 'b': bits = 8; p++; break;
        case 'w': bits = 16; p++; break;
        case 'l': bits = 32; p++; break;
        case 'q': bits = 64; p++; break;
    }
    if (*p != ']') return -1;
    *cursor = p + 1;
    *width = bits;
    return slot;
}

#endif
