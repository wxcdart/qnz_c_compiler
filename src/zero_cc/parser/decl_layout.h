#ifndef ZERO_CC_PARSER_DECL_LAYOUT_H
#define ZERO_CC_PARSER_DECL_LAYOUT_H

/* Struct member layout helpers (split from decl_struct.c, Sprint 1440
 * SIZ001): GCC bit-field placement and packed re-layout. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "zero_cc/types/types.h"

/* Sprint 450: GCC bit-field layout.  Fields pack at the next free bit;
 * a field whose declared type is wider than its predecessors does NOT
 * start a new aligned allocation unit (`struct { unsigned a:3;
 * unsigned long long c:40; }` is 8 bytes with c at bit 8).  The one
 * placement constraint is the straddle rule: a field may not cross a
 * boundary of its declared type's size, so a field that would straddle
 * moves to the next such boundary.  Under __attribute__((packed)) or
 * any #pragma pack in effect the straddle rule is dropped and fields
 * pack bit-by-bit.  A zero-width field aligns the bit position to its
 * declared type's boundary in all modes.  An explicit aligned(N)
 * larger than the declared type aligns the field's container.
 *
 * The member records the container start (bit position rounded down
 * to the declared type's size) as its byte offset and the position
 * within the container as bit_offset, so bit_offset + bit_width never
 * exceeds the declared type's width outside packed layout. */
static inline void zc_bitfield_place(size_t *bit_pos, size_t type_size,
                              unsigned bit_width, bool packed_layout,
                              size_t member_align,
                              size_t *out_offset, uint8_t *out_bit_offset) {
    size_t unit_bits = type_size * 8;
    if (member_align > type_size && member_align > 0)
        *bit_pos = (*bit_pos + member_align * 8 - 1) & ~(member_align * 8 - 1);
    if (bit_width == 0) {
        if (unit_bits > 0)
            *bit_pos = (*bit_pos + unit_bits - 1) & ~(unit_bits - 1);
        *out_offset = *bit_pos / 8;
        *out_bit_offset = 0;
        return;
    }
    if (!packed_layout && unit_bits > 0 &&
        (*bit_pos % unit_bits) + bit_width > unit_bits)
        *bit_pos = (*bit_pos + unit_bits - 1) & ~(unit_bits - 1);
    size_t container = unit_bits ? (*bit_pos - (*bit_pos % unit_bits)) : *bit_pos;
    *out_offset = container / 8;
    *out_bit_offset = (uint8_t)(*bit_pos - container);
    *bit_pos += bit_width;
}

/* Sprint 450: __attribute__((packed)) after the closing brace is only
 * known once the body has been laid out with natural rules, so the
 * member offsets are recomputed with packed rules (bit-fields pack
 * bit-by-bit, other members at the next byte).  Anonymous groups move
 * as an opaque block (their inner layout is not redone) and unnamed
 * zero-width fields, which leave no member record, cannot be
 * replayed.  Returns the end bit position. */
static inline size_t zc_relayout_packed(ZeroCCType *st) {
    size_t bit_pos = 0;
    for (size_t i = 0; i < st->member_count; i++) {
        ZeroCCStructMember *m = &st->members[i];
        if (m->anon_depth > 0 && m->anon_lens[m->anon_depth - 1] > 1) {
            size_t glen = m->anon_lens[m->anon_depth - 1];
            if (i + glen > st->member_count) glen = st->member_count - i;
            size_t span = 0;
            for (size_t k = 0; k < glen; k++) {
                size_t end = st->members[i + k].offset + st->members[i + k].size;
                if (end > span) span = end;
            }
            size_t new_off = (bit_pos + 7) / 8;
            size_t delta = new_off - m->offset;
            for (size_t k = 0; k < glen; k++) st->members[i + k].offset += delta;
            bit_pos = (new_off + (span - m->offset + delta)) * 8;
            i += glen - 1;
            continue;
        }
        if (m->is_bitfield) {
            size_t off;
            uint8_t boff;
            zc_bitfield_place(&bit_pos, m->size, m->bit_width, true, 0,
                              &off, &boff);
            m->offset = off;
            m->bit_offset = boff;
        } else {
            m->offset = (bit_pos + 7) / 8;
            bit_pos = (m->offset + m->size) * 8;
        }
    }
    return bit_pos;
}

#endif /* ZERO_CC_PARSER_DECL_LAYOUT_H */
