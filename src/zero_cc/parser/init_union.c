/* Union active-member tracking for brace initializers (Sprint 932):
 * split from init_common.c, whose size baseline it would have grown.
 * See ZcUnionCrossing in init_common.h for the semantics. */

#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/init_common.h"

/* ---- Sprint 932: union active-member tracking (C11 6.7.9p19) ---- */

static void zc_init_add_crossing(ZcInitTarget *tgt, const void *id,
                                 size_t off, size_t size, int64_t child) {
    if (!tgt || tgt->union_count >= 16 || size == 0) return;
    ZcUnionCrossing *x = &tgt->unions[tgt->union_count++];
    x->id = id;
    x->off = off;
    x->size = size;
    x->child = child;
}

/* Byte extent of the flattened members [start, start+len), rounded up
 * to their largest alignment: the size of an anonymous group. */
static size_t zc_init_group_extent(const ZeroCCType *t, size_t start, size_t len) {
    size_t base = t->members[start].offset;
    size_t end = base;
    size_t align = 1;
    for (size_t i = start; i < start + len && i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->offset + m->size > end) end = m->offset + m->size;
        if (m->align > align) align = m->align;
    }
    size_t extent = end - base;
    return (extent + align - 1) / align * align;
}

/* Partition the flattened members [start, start+len) into top-level
 * children (single members and anonymous groups).  `entered` counts
 * anonymous groups starting at `start` that an outer level already
 * accounted for.  Returns the child index containing member `mi`, or
 * -1; when span_out is non-NULL it receives that child's span. */
static int64_t zc_init_child_index(const ZeroCCType *t, size_t start, size_t len,
                                   uint8_t entered, size_t mi,
                                   size_t *span_start, size_t *span_len,
                                   bool *span_union) {
    size_t i = start;
    int64_t child = 0;
    while (i < start + len && i < t->member_count) {
        const ZeroCCStructMember *m = &t->members[i];
        uint8_t skip = (i == start) ? entered : 0;
        uint8_t depth = (m->anon_depth > skip) ? (uint8_t)(m->anon_depth - skip) : 0;
        size_t span = 1;
        bool gunion = false;
        if (depth > 0) {
            span = m->anon_lens[depth - 1];
            gunion = ((m->anon_union_mask >> (depth - 1)) & 1u) != 0;
            if (span == 0 || i + span > start + len) span = start + len - i;
        }
        if (mi >= i && mi < i + span) {
            if (span_start) *span_start = i;
            if (span_len) *span_len = span;
            if (span_union) *span_union = gunion;
            return child;
        }
        i += span;
        child++;
    }
    return -1;
}

/* Record every union that selecting member `mi` of `t` (located at
 * abs_off) initializes a member of: `t` itself when it is a union,
 * plus each anonymous union group containing `mi`. */
void zc_init_collect_member_crossings(const ZeroCCType *t, size_t mi,
                                             size_t abs_off, ZcInitTarget *tgt) {
    if (!t->members || mi >= t->member_count) return;
    if (t->tag == TYPE_UNION) {
        int64_t child = zc_init_child_index(t, 0, t->member_count,
                                            t->anon_entered, mi,
                                            NULL, NULL, NULL);
        /* A synthetic anonymous-group type copies the parent size;
         * its real extent is the flattened members' extent. */
        size_t size = t->anon_entered
            ? zc_init_group_extent(t, 0, t->member_count) : t->size;
        zc_init_add_crossing(tgt, t->members, abs_off, size, child);
    }
    size_t start = 0, len = t->member_count;
    uint8_t entered = t->anon_entered;
    for (;;) {
        size_t span_start = 0, span_len = 0;
        bool span_union = false;
        int64_t child = zc_init_child_index(t, start, len, entered, mi,
                                            &span_start, &span_len, &span_union);
        if (child < 0) return;
        const ZeroCCStructMember *m = &t->members[span_start];
        uint8_t skip = (span_start == start) ? entered : 0;
        if (m->anon_depth <= skip) return; /* plain member, no group */
        if (span_union) {
            int64_t sub = zc_init_child_index(t, span_start, span_len,
                                              (uint8_t)(skip + 1), mi,
                                              NULL, NULL, NULL);
            zc_init_add_crossing(tgt, t->members + span_start,
                                 abs_off + m->offset,
                                 zc_init_group_extent(t, span_start, span_len),
                                 sub);
        }
        if (span_len <= 1) return;
        start = span_start;
        len = span_len;
        entered = (uint8_t)(skip + 1);
    }
}

void zc_init_collect_positional_crossings(const ZeroCCType *type, size_t cursor,
                                          size_t base_off, ZcInitTarget *tgt) {
    const ZeroCCType *t = type;
    size_t cur = cursor;
    size_t off = base_off;
    for (int depth = 0; depth < 32 && t; depth++) {
        if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
            if (!t->members) return;
            size_t member_start = 0;
            bool found = false;
            for (size_t mi = 0; mi < t->member_count; mi++) {
                const ZeroCCStructMember *m = &t->members[mi];
                if (m->is_flexible) continue;
                size_t leaves = 1;
                zc_init_member_leaf_count(m, &leaves);
                if (cur < member_start + leaves) {
                    zc_init_collect_member_crossings(t, mi, off, tgt);
                    size_t local = cur - member_start;
                    if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
                        t = m->base;
                        cur = local;
                        off += m->offset;
                        found = true;
                    } else if (m->tag == TYPE_ARRAY && m->base) {
                        ZeroCCType arr = zc_init_member_value_type(m);
                        /* Recurse through a heap-stable copy: the array
                         * type is rebuilt each level, so handle it here
                         * instead of keeping a pointer to a local. */
                        size_t per = zc_object_count_scalar_leaves(arr.base);
                        if (per == 0) return;
                        t = arr.base;
                        cur = local % per;
                        off += m->offset + (local / per) * arr.base->size;
                        found = true;
                    }
                    break;
                }
                member_start += leaves;
            }
            if (!found) return;
        } else if (t->tag == TYPE_ARRAY && t->base && t->base->size > 0) {
            size_t per = zc_object_count_scalar_leaves(t->base);
            if (per == 0) return;
            off += (cur / per) * t->base->size;
            cur %= per;
            t = t->base;
        } else {
            return;
        }
    }
}

void zc_union_tracker_init(ZcUnionTracker *tr) {
    tr->entries = NULL;
    tr->count = 0;
    tr->cap = 0;
}

void zc_union_tracker_free(ZcUnionTracker *tr) {
    free(tr->entries);
    zc_union_tracker_init(tr);
}

static void zc_union_tracker_apply_one(ZcUnionTracker *tr,
                                       const ZcUnionCrossing *x,
                                       ZcUnionZero *zeros, size_t *zero_count) {
    for (size_t i = 0; i < tr->count; i++) {
        if (tr->entries[i].id == x->id && tr->entries[i].off == x->off) {
            if (tr->entries[i].child != x->child) {
                zeros[*zero_count].off = x->off;
                zeros[*zero_count].size = x->size;
                (*zero_count)++;
                tr->entries[i].child = x->child;
                tr->entries[i].size = x->size;
            }
            return;
        }
    }
    if (tr->count == tr->cap) {
        size_t cap = tr->cap ? tr->cap * 2 : 16;
        ZcUnionCrossing *next = realloc(tr->entries, cap * sizeof(*next));
        if (!next) return;
        tr->entries = next;
        tr->cap = cap;
    }
    tr->entries[tr->count++] = *x;
}

void zc_union_tracker_apply(ZcUnionTracker *tr, const ZcInitTarget *tgt,
                            ZcUnionZero *zeros, size_t *zero_count) {
    *zero_count = 0;
    if (!tr) return;
    for (size_t i = 0; i < tgt->union_count; i++)
        zc_union_tracker_apply_one(tr, &tgt->unions[i], zeros, zero_count);
}

void zc_union_tracker_apply_whole(ZcUnionTracker *tr, const ZeroCCType *type,
                                  size_t off, ZcUnionZero *zeros,
                                  size_t *zero_count) {
    if (!tr || type->tag != TYPE_UNION || !type->members) return;
    ZcUnionCrossing x;
    x.id = type->members;
    x.off = off;
    x.size = type->anon_entered
        ? zc_init_group_extent(type, 0, type->member_count) : type->size;
    x.child = -2;
    if (x.size > 0) zc_union_tracker_apply_one(tr, &x, zeros, zero_count);
}


/* Sprint 932: zero union regions whose initialized member switched.
 * A data reloc recorded for a pointer stored by the previous member
 * must go too, or the linker patch would resurrect it over the new
 * member's bytes. */
void zc_global_zero_unions(ZeroCCCompiler *c, uint8_t *buf, size_t buf_cap,
                                  size_t data_patch_off,
                                  const ZcUnionZero *zeros, size_t zero_count) {
    for (size_t i = 0; i < zero_count; i++) {
        size_t off = zeros[i].off;
        size_t size = zeros[i].size;
        if (off < buf_cap) {
            size_t n = (size <= buf_cap - off) ? size : buf_cap - off;
            memset(buf + off, 0, n);
        }
        size_t patch_lo = data_patch_off + off;
        size_t patch_hi = patch_lo + size;
        size_t w = 0;
        for (size_t r = 0; r < c->out.data_reloc_count; r++) {
            size_t p = c->out.data_relocs[r].data_patch_offset;
            if (p >= patch_lo && p < patch_hi) continue;
            c->out.data_relocs[w++] = c->out.data_relocs[r];
        }
        c->out.data_reloc_count = w;
    }
}


/* Global-walker element hook: apply the target's crossings (plus the
 * elided-scalar leaf crossings, or the whole-union marker for a brace
 * sub-list) and zero any switched union before the value is written. */
void zc_global_apply_union_switch(ZeroCCCompiler *c, ZcUnionTracker *tracker,
                                  ZcInitTarget *tgt, bool value_is_brace,
                                  uint8_t *buf, size_t buf_cap,
                                  size_t data_patch_off) {
    if (!value_is_brace && !tgt->is_scalar)
        zc_init_collect_positional_crossings(&tgt->val_type, tgt->local_leaf,
                                             tgt->abs_off, tgt);
    ZcUnionZero zeros[17];
    size_t zero_count = 0;
    zc_union_tracker_apply(tracker, tgt, zeros, &zero_count);
    if (value_is_brace && tgt->val_type.tag == TYPE_UNION)
        zc_union_tracker_apply_whole(tracker, &tgt->val_type, tgt->abs_off,
                                     zeros, &zero_count);
    zc_global_zero_unions(c, buf, buf_cap, data_patch_off, zeros, zero_count);
}

void zc_global_apply_union_whole(ZeroCCCompiler *c, ZcUnionTracker *tracker,
                                 const ZeroCCType *type, size_t off,
                                 uint8_t *buf, size_t buf_cap,
                                 size_t data_patch_off) {
    ZcUnionZero zeros[1];
    size_t zero_count = 0;
    zc_union_tracker_apply_whole(tracker, type, off, zeros, &zero_count);
    zc_global_zero_unions(c, buf, buf_cap, data_patch_off, zeros, zero_count);
}
