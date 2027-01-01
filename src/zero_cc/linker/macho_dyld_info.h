/* LC_DYLD_INFO_ONLY opcode stream encoding (Sprint 1595, split out
 * of macho_writer.c in Sprint 1597): rebase and bind/weak-bind
 * streams for the unified Mach-O image writer. */
#ifndef ZERO_CC_LINKER_MACHO_DYLD_INFO_H
#define ZERO_CC_LINKER_MACHO_DYLD_INFO_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Growable byte buffer for dyld opcode streams. */
typedef struct { uint8_t *buf; size_t len, cap; } MachoStream;
static void ms_put(MachoStream *s, uint8_t b) {
    if (s->len == s->cap) { s->cap = s->cap ? s->cap * 2 : 256; s->buf = realloc(s->buf, s->cap); }
    s->buf[s->len++] = b;
}
static void ms_uleb(MachoStream *s, uint64_t v) {
    do { uint8_t b = (uint8_t)(v & 0x7F); v >>= 7; if (v) b |= 0x80; ms_put(s, b); } while (v);
}
static void ms_sleb(MachoStream *s, int64_t v) {
    for (;;) {
        uint8_t b = (uint8_t)(v & 0x7F); v >>= 7;
        if ((v == 0 && !(b & 0x40)) || (v == -1 && (b & 0x40))) { ms_put(s, b); break; }
        ms_put(s, (uint8_t)(b | 0x80));
    }
}

static void macho_encode_rebase(MachoStream *s, uint32_t seg_index,
                                const uint64_t *offs, uint32_t count) {
    if (!count) return;
    ms_put(s, 0x10 | 1); /* SET_TYPE_IMM REBASE_TYPE_POINTER */
    uint32_t i = 0;
    while (i < count) {
        ms_put(s, (uint8_t)(0x20 | seg_index)); /* SET_SEGMENT_AND_OFFSET_ULEB */
        ms_uleb(s, offs[i]);
        uint32_t run = 1;
        while (i + run < count && offs[i + run] == offs[i] + run * 8) run++;
        uint32_t left = run;
        while (left) {
            uint32_t chunk = left > 15 ? 15 : left;
            ms_put(s, (uint8_t)(0x50 | chunk)); /* DO_REBASE_IMM_TIMES */
            left -= chunk;
        }
        i += run;
    }
    ms_put(s, 0); /* DONE */
}

static void macho_encode_bind_one(MachoStream *s, uint32_t seg_index,
                                  uint64_t seg_off, const char *name,
                                  int64_t addend, bool weak) {
    ms_put(s, 0x10 | 1); /* SET_DYLIB_ORDINAL_IMM 1 (libSystem) */
    ms_put(s, (uint8_t)(0x40 | (weak ? 1 : 0))); /* SET_SYMBOL_TRAILING_FLAGS_IMM */
    if (name[0] != '_') ms_put(s, '_');
    for (const char *p = name; *p; p++) ms_put(s, (uint8_t)*p);
    ms_put(s, 0);
    ms_put(s, 0x50 | 1); /* SET_TYPE_IMM BIND_TYPE_POINTER */
    if (addend) { ms_put(s, 0x60); ms_sleb(s, addend); } /* SET_ADDEND_SLEB */
    ms_put(s, (uint8_t)(0x70 | seg_index)); /* SET_SEGMENT_AND_OFFSET_ULEB */
    ms_uleb(s, seg_off);
    ms_put(s, 0x90); /* DO_BIND */
}


#endif /* ZERO_CC_LINKER_MACHO_DYLD_INFO_H */
