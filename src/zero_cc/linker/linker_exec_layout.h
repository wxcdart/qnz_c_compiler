#ifndef ZERO_CC_LINKER_EXEC_LAYOUT_H
#define ZERO_CC_LINKER_EXEC_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ZC_ELF64_RELA_SIZE 24u

typedef struct {
    char name[16];
    bool write, exec, nobits;
    bool noload;        /* script (NOLOAD): contents not loaded (1443) */
    bool layout_frozen; /* growth after VMA assignment errors (938) */
    uint64_t vma;
    uint64_t lma;
    uint64_t file_off;
    uint64_t size;      /* content size written to file (bss: 0) */
    uint64_t memsz;     /* .bss virtual size */
    uint64_t cursor;
    uint64_t max_align;
    uint8_t *content;
    size_t cap;
} ZcOutSec;

static inline int outsec_add(ZcOutSec *s, const uint8_t *data, size_t n) {
    if (s->layout_frozen && n > 0) return -1;
    if (s->cursor + n > s->cap) {
        size_t nc = s->cap ? s->cap : 256;
        while (nc < s->cursor + n) nc *= 2;
        uint8_t *nb = realloc(s->content, nc);
        if (!nb) return -1;
        s->content = nb;
        s->cap = nc;
    }
    memcpy(s->content + s->cursor, data, n);
    s->cursor += n;
    return 0;
}

/* Extend a section's content with zeros (common-symbol allocation). */
static inline int outsec_zero_extend(ZcOutSec *s, uint64_t new_cursor) {
    if (s->layout_frozen && new_cursor > s->cursor) return -1;
    if (new_cursor <= s->cap) {
        memset(s->content + s->cursor, 0, (size_t)(new_cursor - s->cursor));
        s->cursor = new_cursor;
        return 0;
    }
    size_t nc = s->cap ? s->cap : 256;
    while (nc < new_cursor) nc *= 2;
    uint8_t *nb = realloc(s->content, nc);
    if (!nb) return -1;
    memset(nb + s->cursor, 0, (size_t)(new_cursor - s->cursor));
    s->content = nb;
    s->cap = nc;
    s->cursor = new_cursor;
    return 0;
}

/* Advance a NOBITS section: cursor and memsz move together (934/938). */
static inline int outsec_nobits_extend(ZcOutSec *s, uint64_t new_cursor) {
    if (s->layout_frozen && new_cursor > s->cursor) return -1;
    if (new_cursor > s->cursor) s->cursor = new_cursor;
    if (s->cursor > s->memsz) s->memsz = s->cursor;
    return 0;
}

/* Derive size/memsz once from the cursor, then freeze growth (938). */
static inline void outsec_derive_and_freeze(ZcOutSec *s) {
    s->size = s->nobits ? 0 : s->cursor;
    if (!s->nobits) s->memsz = s->cursor;
    s->layout_frozen = true;
}


/* Segment p_align covers the largest section alignment in it
 * (Sprint 1442: a PIE load bias is only guaranteed to p_align). */
static inline uint64_t zc_exec_segment_align(const ZcOutSec *a,
                                             const ZcOutSec *b,
                                             uint64_t page, bool baremetal) {
    uint64_t align = page;
    if (a->max_align > align) align = a->max_align;
    if (b->max_align > align) align = b->max_align;
    return baremetal ? 8 : align;
}

/* Use one cursor for the default ELF virtual layout.  No address is
 * assigned until the output sizes are fixed. */
static inline bool zc_exec_place_extent(uint64_t *cursor, uint64_t align,
                                        uint64_t size, uint64_t *vma) {
    if (*cursor > UINT64_MAX - (align - 1)) return false;
    uint64_t start = (*cursor + align - 1) & ~(align - 1);
    if (size > UINT64_MAX - start) return false;
    *vma = start;
    *cursor = start + size;
    return true;
}

static inline bool zc_exec_place_sections(ZcOutSec outsec[4], bool have_bss,
                                          uint64_t base, uint64_t page,
                                          uint64_t rela_size, uint64_t *rela_vma) {
    uint64_t cursor = base;
    *rela_vma = 0;
    for (int i = 0; i < 4; i++) {
        /* The reservation starts after the actual RX extent, even when
         * .data is empty.  Both RW sections follow this same cursor. */
        if (i == 2 && rela_size > 0 &&
            !zc_exec_place_extent(&cursor, 8, rela_size, rela_vma)) return false;
        ZcOutSec *sec = &outsec[i];
        /* Presence is memsz, not file size: a NOLOAD canonical
         * section has size 0 but still occupies address space. */
        if (i == 3 ? !have_bss : sec->memsz == 0) continue;
        uint64_t min_align = i == 0 ? 16 : 8;
        if (i == 2) min_align = page;
        /* Empty .data: .bss starts the RW segment, so it is at least
         * page-aligned -- but never below its own max_align.  An
         * 8192-aligned .bss was placed at 0x401000 (Sprint 1442). */
        if (i == 3 && outsec[2].memsz == 0 && min_align < page)
            min_align = page;
        uint64_t align = sec->max_align > min_align ? sec->max_align : min_align;
        if (align == 0 || (align & (align - 1)) != 0) return false;
        if (!zc_exec_place_extent(&cursor, align, sec->memsz, &sec->vma)) return false;
        sec->lma = sec->vma;
    }
    return true;
}

static inline bool zc_exec_section_is_fixed(const ZcOutSec *sec) {
    return sec->layout_frozen && sec->memsz == sec->cursor &&
           sec->memsz <= UINT64_MAX - sec->vma &&
           (sec->nobits ? sec->size == 0
                        : sec->size == sec->cursor && sec->size <= sec->cap &&
                          (sec->size == 0 || sec->content != NULL));
}

static inline bool zc_exec_rela_is_bounded(uint64_t rx_end, bool have_rw,
                                           uint64_t rw_start, uint64_t rela_vma,
                                           uint64_t rela_size, size_t count) {
    if (rela_size == 0) return count == 0;
    if (rela_vma < rx_end || rela_vma % 8 != 0 || rela_size > UINT64_MAX - rela_vma ||
        rela_size % ZC_ELF64_RELA_SIZE != 0 || count > rela_size / ZC_ELF64_RELA_SIZE)
        return false;
    return !have_rw || rela_vma + rela_size <= rw_start;
}

#endif
