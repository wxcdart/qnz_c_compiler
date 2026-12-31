/* PE/COFF relocatable object writer (-c).
 *
 * Sections: .text, .data, .rdata, .bss, and -- when the unit was
 * compiled with SEH unwind tables -- .pdata/.xdata.  Each .pdata
 * RUNTIME_FUNCTION field holds its offset within .text or .xdata as
 * the addend of an IMAGE_REL_AMD64_ADDR32NB relocation against that
 * section's symbol, the form GNU ld/MinGW place into the image
 * exception directory (and zero_cc_pe_link_objects merges). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zero_cc/linker/pe_writer.h"
#include "zero_cc/linker/pe_data_ref.h"
#include "zero_cc/linker/pe_unwind.h"
#include "zero_cc/driver/elf_constructors.h"

static uint32_t add_coff_symbol(ZeroCCCoffSymbol *syms, uint32_t *sym_count,
                                char *strtab, uint32_t *strtab_size,
                                const char *name, uint32_t value,
                                int16_t section, uint16_t type, uint8_t storage_class)
{
    uint32_t idx = (*sym_count)++;
    ZeroCCCoffSymbol *s = &syms[idx];
    memset(s, 0, sizeof(*s));
    s->value = value;
    s->section_number = section;
    s->type = type;
    s->storage_class = storage_class;

    size_t len = strlen(name);
    if (len <= 8) {
        memcpy(s->name.short_name, name, len);
    } else {
        s->name.long_name.zeroes = 0;
        s->name.long_name.offset = *strtab_size;
        memcpy(strtab + *strtab_size, name, len + 1);
        *strtab_size += (uint32_t)(len + 1);
    }
    return idx;
}

/* Index of the symbol called name, adding it as undefined when missing.  The
 * match is exact: "add" must not bind to "add2".  A name of eight bytes fills
 * short_name without a terminator. */
static uint32_t pe_coff_symbol_index(ZeroCCCoffSymbol *syms, uint32_t *sym_count,
                                     char *strtab, uint32_t *strtab_size,
                                     const char *name, uint16_t type) {
    size_t len = strlen(name);
    for (uint32_t s = 0; s < *sym_count; s++) {
        bool long_name = syms[s].name.long_name.zeroes == 0;
        if (long_name ? strcmp(strtab + syms[s].name.long_name.offset, name) == 0
                      : (len <= 8 && strncmp(syms[s].name.short_name, name, 8) == 0)) {
            return s;
        }
    }
    return add_coff_symbol(syms, sym_count, strtab, strtab_size, name, 0, 0, type,
                           ZERO_CC_IMAGE_SYM_CLASS_EXTERNAL);
}

bool zero_cc_pe_write_coff_obj_from_comp(const char *filename, ZeroCCCompiler *comp) {
    if (!filename || !comp) return false;
    if (zc_reject_startup(comp, "pe", "--pe multi-object link")) return false;
    /* Build the unwind table before opening the output: a function
     * without a recorded prologue fails the compile, not the file. */
    ZcPeUnwindTable unwind;
    memset(&unwind, 0, sizeof(unwind));
    if (comp->emit_seh && !zc_pe_build_unwind_table(comp, 0, &unwind)) return false;
    bool has_unwind = unwind.count > 0;

    FILE *f = fopen(filename, "wb");
    if (!f) {
        zc_pe_free_unwind_table(&unwind);
        return false;
    }

    uint16_t num_sections = has_unwind ? 6 : 4; /* .text, .data, .rdata, .bss[, .pdata, .xdata] */
    ZeroCCCoffFileHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.machine = ZERO_CC_IMAGE_FILE_MACHINE_AMD64;
    hdr.number_of_sections = num_sections;
    hdr.time_date_stamp = (uint32_t)time(NULL);
    hdr.size_of_optional_header = 0;
    hdr.characteristics = 0;

    size_t max_relocs = comp->out.str_reloc_count + comp->out.reloc_count + comp->out.data_reloc_count + 1;
    size_t max_syms = comp->syms.function_count + comp->syms.global_var_count + max_relocs + 8;
    ZeroCCCoffSymbol *syms = (ZeroCCCoffSymbol *)calloc(max_syms, sizeof(*syms));
    char *strtab = (char *)calloc(max_syms, 129);
    ZeroCCCoffReloc *text_relocs = (ZeroCCCoffReloc *)calloc(max_relocs, sizeof(*text_relocs));
    ZeroCCCoffReloc *data_relocs = (ZeroCCCoffReloc *)calloc(max_relocs, sizeof(*data_relocs));
    /* Three ADDR32NB relocations per .pdata entry: begin, end, unwind. */
    ZeroCCCoffReloc *pdata_relocs = has_unwind
        ? (ZeroCCCoffReloc *)calloc(unwind.count * 3, sizeof(*pdata_relocs)) : NULL;
    uint32_t sym_count = 0;
    uint32_t strtab_size = 4;
    if (!syms || !strtab || !text_relocs || !data_relocs || (has_unwind && !pdata_relocs)) {
        free(syms); free(strtab); free(text_relocs); free(data_relocs); free(pdata_relocs);
        zc_pe_free_unwind_table(&unwind);
        fclose(f);
        return false;
    }

    /* Section symbols: .text (1), .data (2), .rdata (3) */
    add_coff_symbol(syms, &sym_count, strtab, &strtab_size, ".text", 0, 1, 0, ZERO_CC_IMAGE_SYM_CLASS_STATIC);
    add_coff_symbol(syms, &sym_count, strtab, &strtab_size, ".data", 0, 2, 0, ZERO_CC_IMAGE_SYM_CLASS_STATIC);
    add_coff_symbol(syms, &sym_count, strtab, &strtab_size, ".rdata", 0, 3, 0, ZERO_CC_IMAGE_SYM_CLASS_STATIC);

    add_coff_symbol(syms, &sym_count, strtab, &strtab_size, ".bss", 0, 4, 0, ZERO_CC_IMAGE_SYM_CLASS_STATIC);
    uint32_t xdata_sym = 0;
    if (has_unwind) {
        add_coff_symbol(syms, &sym_count, strtab, &strtab_size, ".pdata", 0, 5, 0, ZERO_CC_IMAGE_SYM_CLASS_STATIC);
        xdata_sym = add_coff_symbol(syms, &sym_count, strtab, &strtab_size, ".xdata", 0, 6, 0,
                                    ZERO_CC_IMAGE_SYM_CLASS_STATIC);
    }
    /* Indices of the section symbols, by PE_REF_* number. */
    static const uint32_t section_sym[] = {0, 0, 1, 2, 3};

    /* Defined function symbols */
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *fn = &comp->syms.functions[i];
        if (fn->name[0] && !fn->is_prototype && !fn->is_external && !fn->lto_eliminated) {
            add_coff_symbol(syms, &sym_count, strtab, &strtab_size,
                            zero_cc_fn_emit_symbol(fn), (uint32_t)fn->text_offset, 1, 0x20,
                            fn->is_static || fn->is_nested ? ZERO_CC_IMAGE_SYM_CLASS_STATIC
                                                           : ZERO_CC_IMAGE_SYM_CLASS_EXTERNAL);
        }
    }

    /* Global variable symbols */
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->name[0] && !gv->alias_target[0] && !gv->lto_eliminated && !gv->is_extern) {
            add_coff_symbol(syms, &sym_count, strtab, &strtab_size,
                            gv->name, (uint32_t)gv->data_offset, (int16_t)pe_global_section(gv), 0,
                            gv->is_static ? ZERO_CC_IMAGE_SYM_CLASS_STATIC : ZERO_CC_IMAGE_SYM_CLASS_EXTERNAL);
        }
    }

    /* Relocations for .text */
    uint32_t text_reloc_count = 0;

    /* String relocations (.rdata symbol is index 2) */
    for (size_t i = 0; i < comp->out.str_reloc_count; i++) {
        ZeroCCStringReloc *sr = &comp->out.str_relocs[i];
        if (comp->out.text_section.data && sr->text_patch_offset + 4 <= comp->out.text_section.length) {
            uint32_t val = (uint32_t)sr->rodata_offset;
            memcpy(comp->out.text_section.data + sr->text_patch_offset, &val, 4);
        }
        text_relocs[text_reloc_count].virtual_address = (uint32_t)sr->text_patch_offset;
        text_relocs[text_reloc_count].symbol_table_index = 2;
        text_relocs[text_reloc_count].type = ZERO_CC_IMAGE_REL_AMD64_REL32;
        text_reloc_count++;
    }

    /* Relocations from comp->out.relocs */
    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        const char *target = r->target_symbol;
        /* "__data_" is a RIP-relative data access; a call is RIP-relative
         * too.  Everything else is a 64-bit absolute address. */
        bool rel32 = r->is_call;
        if (strncmp(target, "__data_", 7) == 0) {
            target += 7;
            rel32 = true;
        }
        if (r->is_call && strncmp(target, "__builtin_", 10) == 0 &&
            !zero_cc_find_function_by_symbol(comp, target)) {
            target += 10;
        }
        uint32_t target_sym_idx = pe_coff_symbol_index(syms, &sym_count, strtab, &strtab_size,
                                                       target, r->is_call ? 0x20 : 0);

        /* COFF takes the addend from the field itself.  A call to a function
         * in this unit already holds its resolved displacement, so clear it or
         * the linker adds it a second time. */
        if (rel32 && comp->out.text_section.data &&
            r->text_patch_offset + 4 <= comp->out.text_section.length) {
            memset(comp->out.text_section.data + r->text_patch_offset, 0, 4);
        }

        text_relocs[text_reloc_count].virtual_address = (uint32_t)r->text_patch_offset;
        text_relocs[text_reloc_count].symbol_table_index = target_sym_idx;
        text_relocs[text_reloc_count].type = rel32 ? ZERO_CC_IMAGE_REL_AMD64_REL32 : ZERO_CC_IMAGE_REL_AMD64_ADDR64;
        text_reloc_count++;
    }

    /* Relocations for .data: static initializers holding addresses */
    uint32_t data_reloc_count = 0;
    for (size_t i = 0; i < comp->out.data_reloc_count; i++) {
        const ZeroCCDataReloc *dr = &comp->out.data_relocs[i];
        size_t size = pe_data_reloc_size(comp, dr);
        if (size == 0) continue;
        uint8_t *slot = (uint8_t *)comp->out.data_section.data + dr->data_patch_offset;
        if (dr->target_kind == 6) {
            int64_t diff = (int64_t)dr->target_data_offset;
            memcpy(slot, &diff, size);
            continue;
        }
        PeDataRef ref = pe_data_reloc_ref(comp, dr);
        uint64_t addend = ref.off;
        memcpy(slot, &addend, size);
        data_relocs[data_reloc_count].virtual_address = (uint32_t)dr->data_patch_offset;
        data_relocs[data_reloc_count].symbol_table_index = ref.sec == PE_REF_EXTERN
            ? pe_coff_symbol_index(syms, &sym_count, strtab, &strtab_size, ref.name, 0)
            : section_sym[ref.sec];
        data_relocs[data_reloc_count].type = ZERO_CC_IMAGE_REL_AMD64_ADDR64;
        data_reloc_count++;
    }
    uint32_t pdata_reloc_count = 0;
    for (size_t i = 0; i < unwind.count; i++) {
        uint32_t base = (uint32_t)(i * sizeof(ZeroCCRuntimeFunction));
        pdata_relocs[pdata_reloc_count++] = (ZeroCCCoffReloc){
            base, 0 /* .text section symbol */, ZERO_CC_IMAGE_REL_AMD64_ADDR32NB};
        pdata_relocs[pdata_reloc_count++] = (ZeroCCCoffReloc){
            base + 4, 0, ZERO_CC_IMAGE_REL_AMD64_ADDR32NB};
        pdata_relocs[pdata_reloc_count++] = (ZeroCCCoffReloc){
            base + 8, xdata_sym, ZERO_CC_IMAGE_REL_AMD64_ADDR32NB};
    }

    /* A section header counts relocations in 16 bits. */
    bool too_many = text_reloc_count > UINT16_MAX || data_reloc_count > UINT16_MAX ||
                    pdata_reloc_count > UINT16_MAX;
    if (too_many) fprintf(stderr, "zerocc: too many relocations for COFF object '%s'\n", filename);

    size_t bss_size = 0;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->is_bss && !gv->is_tls && !gv->lto_eliminated && gv->data_offset + gv->size > bss_size) {
            bss_size = gv->data_offset + gv->size;
        }
    }

    /* Calculate layout */
    uint32_t header_size = (uint32_t)(sizeof(ZeroCCCoffFileHeader) + num_sections * sizeof(ZeroCCSectionHeader));
    uint32_t text_offset = header_size;
    uint32_t text_size = (uint32_t)comp->out.text_section.length;
    uint32_t text_relocs_offset = text_offset + text_size;
    uint32_t text_relocs_size = text_reloc_count * (uint32_t)sizeof(ZeroCCCoffReloc);

    uint32_t data_offset = text_relocs_offset + text_relocs_size;
    uint32_t data_size = (uint32_t)comp->out.data_section.length;

    uint32_t data_relocs_offset = data_offset + data_size;
    uint32_t data_relocs_size = data_reloc_count * (uint32_t)sizeof(ZeroCCCoffReloc);

    uint32_t rdata_offset = data_relocs_offset + data_relocs_size;
    uint32_t rdata_size = (uint32_t)comp->out.rodata_section.length;

    uint32_t pdata_offset = rdata_offset + rdata_size;
    uint32_t pdata_size = (uint32_t)(unwind.count * sizeof(ZeroCCRuntimeFunction));
    uint32_t pdata_relocs_offset = pdata_offset + pdata_size;
    uint32_t pdata_relocs_size = pdata_reloc_count * (uint32_t)sizeof(ZeroCCCoffReloc);
    uint32_t xdata_offset = pdata_relocs_offset + pdata_relocs_size;
    uint32_t xdata_size = (uint32_t)unwind.xdata_len;

    uint32_t symtab_offset = xdata_offset + xdata_size;

    /* Fill string table size in first 4 bytes */
    memcpy(strtab, &strtab_size, 4);

    hdr.pointer_to_symbol_table = symtab_offset;
    hdr.number_of_symbols = sym_count;

    ZeroCCSectionHeader sec[6];
    memset(sec, 0, sizeof(sec));

    /* .text */
    memcpy(sec[0].name, ".text\0\0\0", 8);
    sec[0].size_of_raw_data = text_size;
    sec[0].pointer_to_raw_data = (text_size > 0) ? text_offset : 0;
    sec[0].pointer_to_relocations = (text_reloc_count > 0) ? text_relocs_offset : 0;
    sec[0].number_of_relocations = (uint16_t)text_reloc_count;
    sec[0].characteristics = ZERO_CC_IMAGE_SCN_CNT_CODE |
                             ZERO_CC_IMAGE_SCN_MEM_EXECUTE |
                             ZERO_CC_IMAGE_SCN_MEM_READ;

    /* .data */
    memcpy(sec[1].name, ".data\0\0\0", 8);
    sec[1].size_of_raw_data = data_size;
    sec[1].pointer_to_raw_data = (data_size > 0) ? data_offset : 0;
    sec[1].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ |
                             ZERO_CC_IMAGE_SCN_MEM_WRITE;

    sec[1].pointer_to_relocations = (data_reloc_count > 0) ? data_relocs_offset : 0;
    sec[1].number_of_relocations = (uint16_t)data_reloc_count;

    /* .bss: size only, no file contents */
    memcpy(sec[3].name, ".bss\0\0\0\0", 8);
    sec[3].size_of_raw_data = (uint32_t)bss_size;
    sec[3].characteristics = 0x00000080u /* uninitialized data */ |
                             ZERO_CC_IMAGE_SCN_MEM_READ |
                             ZERO_CC_IMAGE_SCN_MEM_WRITE;

    /* .rdata */
    memcpy(sec[2].name, ".rdata\0\0", 8);
    sec[2].size_of_raw_data = rdata_size;
    sec[2].pointer_to_raw_data = (rdata_size > 0) ? rdata_offset : 0;
    sec[2].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ;

    if (has_unwind) {
        /* .pdata: RUNTIME_FUNCTION entries, relocated by ADDR32NB. */
        memcpy(sec[4].name, ".pdata\0\0", 8);
        sec[4].size_of_raw_data = pdata_size;
        sec[4].pointer_to_raw_data = pdata_offset;
        sec[4].pointer_to_relocations = pdata_relocs_offset;
        sec[4].number_of_relocations = (uint16_t)pdata_reloc_count;
        sec[4].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                 ZERO_CC_IMAGE_SCN_MEM_READ |
                                 ZERO_CC_IMAGE_SCN_ALIGN_4BYTES;

        /* .xdata: UNWIND_INFO records the .pdata entries point into. */
        memcpy(sec[5].name, ".xdata\0\0", 8);
        sec[5].size_of_raw_data = xdata_size;
        sec[5].pointer_to_raw_data = xdata_offset;
        sec[5].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                 ZERO_CC_IMAGE_SCN_MEM_READ |
                                 ZERO_CC_IMAGE_SCN_ALIGN_4BYTES;
    }

    fwrite(&hdr, 1, sizeof(hdr), f);
    fwrite(sec, 1, num_sections * sizeof(ZeroCCSectionHeader), f);

    if (comp->out.text_section.data && text_size > 0) {
        fwrite(comp->out.text_section.data, 1, text_size, f);
    }
    if (text_reloc_count > 0) {
        fwrite(text_relocs, sizeof(ZeroCCCoffReloc), text_reloc_count, f);
    }
    if (comp->out.data_section.data && data_size > 0) {
        fwrite(comp->out.data_section.data, 1, data_size, f);
    }
    if (data_reloc_count > 0) {
        fwrite(data_relocs, sizeof(ZeroCCCoffReloc), data_reloc_count, f);
    }
    if (comp->out.rodata_section.data && rdata_size > 0) {
        fwrite(comp->out.rodata_section.data, 1, rdata_size, f);
    }
    if (has_unwind) {
        /* Entry fields are the relocation addends: offsets in .text
         * (begin/end) and .xdata (unwind info). */
        fwrite(unwind.entries, sizeof(ZeroCCRuntimeFunction), unwind.count, f);
        fwrite(pdata_relocs, sizeof(ZeroCCCoffReloc), pdata_reloc_count, f);
        fwrite(unwind.xdata, 1, unwind.xdata_len, f);
    }
    if (sym_count > 0) {
        fwrite(syms, sizeof(ZeroCCCoffSymbol), sym_count, f);
    }
    if (strtab_size > 4) {
        fwrite(strtab, 1, strtab_size, f);
    }

    bool ok = !ferror(f) && !too_many;
    fclose(f);
    free(syms); free(strtab); free(text_relocs); free(data_relocs); free(pdata_relocs);
    zc_pe_free_unwind_table(&unwind);
    return ok;
}
