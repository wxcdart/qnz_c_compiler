/* Check the normal ELF layout planner and its in-memory bounds predicates. */
#include <assert.h>
#include <stdint.h>

#include "zero_cc/linker/linker_exec_layout.h"

static void test_layout(void) {
    enum { PAGE_SIZE = 4096, RELA_SIZE = 2 * ZC_ELF64_RELA_SIZE };
    ZcOutSec outsec[4] = {
        {.size = 112, .memsz = 112, .max_align = 16},
        {.size = 32, .memsz = 32, .max_align = 32},
        {.size = 64, .memsz = 64, .max_align = 16},
        {.nobits = true, .memsz = 64, .max_align = 32},
    };
    uint64_t rela_vma;
    assert(zc_exec_place_sections(outsec, true, 0, PAGE_SIZE, RELA_SIZE, &rela_vma));
    assert(outsec[0].vma == 0 && outsec[1].vma == 128);
    assert(rela_vma == 160 && outsec[2].vma == PAGE_SIZE);
    assert(outsec[3].vma == PAGE_SIZE + 64);
    assert(zc_exec_rela_is_bounded(160, true, outsec[2].vma, rela_vma, RELA_SIZE, 2));

    outsec[2] = (ZcOutSec){0};
    assert(zc_exec_place_sections(outsec, true, 0, PAGE_SIZE, RELA_SIZE, &rela_vma));
    assert(rela_vma == 160 && outsec[3].vma == PAGE_SIZE);
    assert(zc_exec_rela_is_bounded(160, true, outsec[3].vma, rela_vma, RELA_SIZE, 1));

    assert(zc_exec_place_sections(outsec, false, PAGE_SIZE, PAGE_SIZE, 0, &rela_vma));
    assert(outsec[0].vma == PAGE_SIZE && rela_vma == 0);
    assert(zc_exec_rela_is_bounded(PAGE_SIZE + 160, false, 0, rela_vma, 0, 0));
}

static void test_bounds(void) {
    uint8_t bytes[16];
    ZcOutSec content = {.layout_frozen = true, .size = 16, .memsz = 16,
                        .cursor = 16, .content = bytes, .cap = sizeof(bytes)};
    assert(zc_exec_section_is_fixed(&content));
    content.layout_frozen = false;
    assert(!zc_exec_section_is_fixed(&content));
    content.layout_frozen = true;
    content.cap--;
    assert(!zc_exec_section_is_fixed(&content));
    ZcOutSec bss = {.layout_frozen = true, .nobits = true, .memsz = 16, .cursor = 16};
    assert(zc_exec_section_is_fixed(&bss));
    bss.cursor++;
    assert(!zc_exec_section_is_fixed(&bss));

    /* Exercise capacity rejection without building or running an ELF image. */
    assert(!zc_exec_rela_is_bounded(32, false, 0, 32, ZC_ELF64_RELA_SIZE, 2));
    assert(!zc_exec_rela_is_bounded(32, false, 0, 0, 0, 1));
}

int main(void) {
    test_layout();
    test_bounds();
    return 0;
}
