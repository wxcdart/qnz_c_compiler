#ifndef ZERO_CC_LINKER_EXEC_LAYOUT_H
#define ZERO_CC_LINKER_EXEC_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ZC_ELF64_RELA_SIZE 24u

typedef struct {
    char name[16];
    bool write, exec, nobits;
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
        if (i == 3 ? !have_bss : sec->size == 0) continue;
        uint64_t min_align = i == 0 ? 16 : 8;
        if (i == 2) min_align = page;
        uint64_t align = sec->max_align > min_align ? sec->max_align : min_align;
        if (i == 3 && outsec[2].size == 0) align = page;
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
