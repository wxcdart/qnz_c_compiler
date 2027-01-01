/**
 * @file macho_writer.c
 * @brief macOS Mach-O 64-bit Executable, Dynamic Library and Object Writer for ZeroCC (Sprint 251)
 */

#include "zero_cc/linker/macho_writer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zero_cc.h"
#include "zero_cc/linker/macho_reader.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/driver/elf_constructors.h"
#define MACHO_PAGE_SIZE 0x1000U /* 4 KB standard page alignment */

static inline uint32_t macho_align_up(uint32_t val, uint32_t align) {
    if (align == 0) return val;
    return (val + align - 1) & ~(align - 1);
}

static inline uint64_t macho_align_up64(uint64_t val, uint64_t align) {
    if (align == 0) return val;
    return (val + align - 1) & ~(align - 1);
}

typedef struct {
    char name[144];
    uint32_t str_offset;
    uint8_t type;
    uint8_t sect;
    uint16_t desc;
    uint64_t value;
} MachOSymbol;

static bool macho_write_obj_core(const char *filename,
                                 const uint8_t *text, size_t text_size,
                                 const uint8_t *rodata, size_t rodata_size,
                                 const uint8_t *data, size_t data_size,
                                 size_t bss_size,
                                 uint32_t cputype,
                                 ZeroCCCompiler *comp)
{
    if (!filename) return false;

    FILE *f = fopen(filename, "wb");
    if (!f) return false;

    uint32_t target_cpu = (cputype != 0) ? cputype : ZERO_CC_CPU_TYPE_X86_64;
    uint32_t target_sub = (target_cpu == ZERO_CC_CPU_TYPE_ARM64) ?
                          ZERO_CC_CPU_SUBTYPE_ARM64_ALL : ZERO_CC_CPU_SUBTYPE_X86_64_ALL;

    /* Build sections for MH_OBJECT:
     * - __text in __TEXT
     * - __cstring in __TEXT (if rodata)
     * - __data in __DATA (if data)
     * - __bss in __DATA (if bss)
     */
    uint32_t nsects = 1;
    uint8_t data_sect = 0;
    uint8_t bss_sect = 0;

    if (rodata_size > 0) {
        nsects++;
    }
    if (data_size > 0) {
        nsects++;
        data_sect = (uint8_t)nsects;
    }
    if (bss_size > 0) {
        nsects++;
        bss_sect = (uint8_t)nsects;
    }

    uint32_t seg_cmd_size = (uint32_t)(sizeof(ZeroCCSegmentCommand64) + nsects * sizeof(ZeroCCSection64));
    uint32_t symtab_cmd_size = (uint32_t)sizeof(ZeroCCSymtabCommand);
    uint32_t sizeofcmds = seg_cmd_size + symtab_cmd_size;

    ZeroCCMachHeader64 hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = ZERO_CC_MH_MAGIC_64;
    hdr.cputype = target_cpu;
    hdr.cpusubtype = target_sub;
    hdr.filetype = ZERO_CC_MH_OBJECT;
    hdr.ncmds = 2;
    hdr.sizeofcmds = sizeofcmds;
    hdr.flags = ZERO_CC_MH_SUBSECTIONS_VIA_SYMBOLS;

    uint32_t cur_fileoff = (uint32_t)sizeof(hdr) + sizeofcmds;
    cur_fileoff = macho_align_up(cur_fileoff, 16);

    uint64_t cur_vmaddr = 0;

    ZeroCCSegmentCommand64 seg;
    memset(&seg, 0, sizeof(seg));
    seg.cmd = ZERO_CC_LC_SEGMENT_64;
    seg.cmdsize = seg_cmd_size;
    /* segname is empty in MH_OBJECT */
    seg.vmaddr = 0;
    seg.fileoff = cur_fileoff;
    seg.maxprot = ZERO_CC_VM_PROT_ALL;
    seg.initprot = ZERO_CC_VM_PROT_ALL;
    seg.nsects = nsects;

    ZeroCCSection64 *sects = (ZeroCCSection64 *)calloc(nsects, sizeof(ZeroCCSection64));
    if (!sects) {
        fclose(f);
        return false;
    }

    uint32_t sidx = 0;

    /* 1. __text */
    snprintf(sects[sidx].sectname, sizeof(sects[sidx].sectname), "__text");
    snprintf(sects[sidx].segname, sizeof(sects[sidx].segname), "__TEXT");
    sects[sidx].addr = cur_vmaddr;
    sects[sidx].size = text_size;
    sects[sidx].offset = cur_fileoff;
    sects[sidx].align = 4; /* 2^4 = 16 bytes */
    sects[sidx].flags = ZERO_CC_MACHO_S_REGULAR | ZERO_CC_MACHO_S_ATTR_SOME_INSTRUCTIONS | ZERO_CC_MACHO_S_ATTR_PURE_INSTRUCTIONS;

    cur_fileoff += (uint32_t)text_size;
    cur_vmaddr += (uint64_t)text_size;
    sidx++;

    /* 2. __cstring */
    if (rodata_size > 0) {
        cur_fileoff = macho_align_up(cur_fileoff, 8);
        cur_vmaddr = macho_align_up64(cur_vmaddr, 8);
        snprintf(sects[sidx].sectname, sizeof(sects[sidx].sectname), "__cstring");
        snprintf(sects[sidx].segname, sizeof(sects[sidx].segname), "__TEXT");
        sects[sidx].addr = cur_vmaddr;
        sects[sidx].size = rodata_size;
        sects[sidx].offset = cur_fileoff;
        sects[sidx].align = 0;
        sects[sidx].flags = ZERO_CC_MACHO_S_CSTRING_LITERALS;
        cur_fileoff += (uint32_t)rodata_size;
        cur_vmaddr += (uint64_t)rodata_size;
        sidx++;
    }

    /* 3. __data */
    if (data_size > 0) {
        cur_fileoff = macho_align_up(cur_fileoff, 8);
        cur_vmaddr = macho_align_up64(cur_vmaddr, 8);
        snprintf(sects[sidx].sectname, sizeof(sects[sidx].sectname), "__data");
        snprintf(sects[sidx].segname, sizeof(sects[sidx].segname), "__DATA");
        sects[sidx].addr = cur_vmaddr;
        sects[sidx].size = data_size;
        sects[sidx].offset = cur_fileoff;
        sects[sidx].align = 3;
        sects[sidx].flags = ZERO_CC_MACHO_S_REGULAR;
        cur_fileoff += (uint32_t)data_size;
        cur_vmaddr += (uint64_t)data_size;
        sidx++;
    }

    /* 4. __bss */
    if (bss_size > 0) {
        cur_vmaddr = macho_align_up64(cur_vmaddr, 8);
        snprintf(sects[sidx].sectname, sizeof(sects[sidx].sectname), "__bss");
        snprintf(sects[sidx].segname, sizeof(sects[sidx].segname), "__DATA");
        sects[sidx].addr = cur_vmaddr;
        sects[sidx].size = bss_size;
        sects[sidx].offset = 0;
        sects[sidx].align = 3;
        sects[sidx].flags = ZERO_CC_MACHO_S_ZEROFILL;
        cur_vmaddr += (uint64_t)bss_size;
        sidx++;
    }

    seg.vmsize = cur_vmaddr;
    seg.filesize = cur_fileoff - seg.fileoff;

    /* Build string table and symbol table */
    char strtab[16384];
    memset(strtab, 0, sizeof(strtab));
    uint32_t str_len = 1; /* strtab starts with '\0' */

    MachOSymbol syms[512];
    uint32_t nsyms = 0;

    if (comp) {
        for (size_t i = 0; i < comp->syms.function_count && nsyms < 450; i++) {
            ZeroCCFunction *fn = &comp->syms.functions[i];
            if (!fn->is_prototype && fn->name[0] != '\0') {
                snprintf(syms[nsyms].name, sizeof(syms[nsyms].name), "_%s", fn->name);
                syms[nsyms].type = ZERO_CC_N_SECT | ZERO_CC_N_EXT;
                syms[nsyms].sect = 1; /* __text */
                syms[nsyms].desc = 0;
                syms[nsyms].value = fn->text_offset;
                syms[nsyms].str_offset = str_len;
                size_t slen = strlen(syms[nsyms].name) + 1;
                if (str_len + slen < sizeof(strtab)) {
                    memcpy(strtab + str_len, syms[nsyms].name, slen);
                    str_len += (uint32_t)slen;
                    nsyms++;
                }
            }
        }
        for (size_t i = 0; i < comp->syms.global_var_count && nsyms < 450; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (gv->name[0] != '\0') {
                uint8_t sect = 1;
                if (gv->is_bss && bss_sect > 0) {
                    sect = bss_sect;
                } else if (data_sect > 0) {
                    sect = data_sect;
                }
                snprintf(syms[nsyms].name, sizeof(syms[nsyms].name), "_%s", gv->name);
                syms[nsyms].type = ZERO_CC_N_SECT | ZERO_CC_N_EXT;
                syms[nsyms].sect = sect;
                syms[nsyms].desc = 0;
                syms[nsyms].value = gv->data_offset;
                syms[nsyms].str_offset = str_len;
                size_t slen = strlen(syms[nsyms].name) + 1;
                if (str_len + slen < sizeof(strtab)) {
                    memcpy(strtab + str_len, syms[nsyms].name, slen);
                    str_len += (uint32_t)slen;
                    nsyms++;
                }
            }
        }
        /* Add undefined symbols for unresolved relocations */
        for (size_t i = 0; i < comp->out.reloc_count && nsyms < 450; i++) {
            ZeroCCReloc *r = &comp->out.relocs[i];
            if (r->target_symbol[0] != '\0') {
                char mangled[144];
                snprintf(mangled, sizeof(mangled), "_%s", r->target_symbol);
                bool found = false;
                for (uint32_t s = 0; s < nsyms; s++) {
                    if (strcmp(syms[s].name, mangled) == 0) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    snprintf(syms[nsyms].name, sizeof(syms[nsyms].name), "%s", mangled);
                    syms[nsyms].type = ZERO_CC_N_UNDF | ZERO_CC_N_EXT;
                    syms[nsyms].sect = 0;
                    syms[nsyms].desc = 0;
                    syms[nsyms].value = 0;
                    syms[nsyms].str_offset = str_len;
                    size_t slen = strlen(syms[nsyms].name) + 1;
                    if (str_len + slen < sizeof(strtab)) {
                        memcpy(strtab + str_len, syms[nsyms].name, slen);
                        str_len += (uint32_t)slen;
                        nsyms++;
                    }
                }
            }
        }
    } else {
        /* Exported _main or default entry */
        snprintf(syms[nsyms].name, sizeof(syms[nsyms].name), "_main");
        syms[nsyms].type = ZERO_CC_N_SECT | ZERO_CC_N_EXT;
        syms[nsyms].sect = 1;
        syms[nsyms].desc = 0;
        syms[nsyms].value = 0;
        syms[nsyms].str_offset = str_len;
        size_t slen = strlen(syms[nsyms].name) + 1;
        memcpy(strtab + str_len, syms[nsyms].name, slen);
        str_len += (uint32_t)slen;
        nsyms++;
    }

    /* Build text section relocations */
    ZeroCCMachORelocation *text_relocs = NULL;
    uint32_t text_nreloc = 0;
    size_t total_relocs = (comp ? comp->out.reloc_count + comp->out.str_reloc_count : 0);
    if (comp && total_relocs > 0) {
        text_relocs = (ZeroCCMachORelocation *)calloc(total_relocs + 1, sizeof(ZeroCCMachORelocation));
        if (text_relocs) {
            for (size_t i = 0; i < comp->out.reloc_count; i++) {
                ZeroCCReloc *r = &comp->out.relocs[i];
                char mangled[144];
                snprintf(mangled, sizeof(mangled), "_%s", r->target_symbol);
                int sym_idx = -1;
                for (uint32_t s = 0; s < nsyms; s++) {
                    if (strcmp(syms[s].name, mangled) == 0) {
                        sym_idx = (int)s;
                        break;
                    }
                }
                if (sym_idx >= 0) {
                    text_relocs[text_nreloc].r_address = (int32_t)r->text_patch_offset;
                    uint32_t symnum = (uint32_t)sym_idx;
                    uint32_t pcrel = 1;
                    uint32_t len = 2; /* 4 bytes */
                    uint32_t ext = 1;
                    uint32_t type = (target_cpu == ZERO_CC_CPU_TYPE_ARM64) ? 2 : ZERO_CC_X86_64_RELOC_BRANCH;
                    if (!r->is_call) {
                        if (target_cpu == ZERO_CC_CPU_TYPE_ARM64)
                            type = r->addr_mat_kind == 2 ? ZERO_CC_ARM64_RELOC_GOT_LOAD_PAGEOFF12
                                                         : ZERO_CC_ARM64_RELOC_PAGEOFF12;
                        else if (r->addr_mat_kind == 2)
                            type = ZERO_CC_X86_64_RELOC_GOT_LOAD;
                        else if (r->addr_mat_kind == 0 && !r->is_abs_call)
                            type = ZERO_CC_X86_64_RELOC_UNSIGNED;
                        else
                            type = ZERO_CC_X86_64_RELOC_SIGNED;
                        if (type == ZERO_CC_X86_64_RELOC_UNSIGNED) { pcrel = 0; len = 3; }
                    }
                    text_relocs[text_nreloc].r_info = (symnum & 0x00FFFFFFU) | (pcrel << 24) |
                                                      (len << 25) | (ext << 27) | (type << 28);
                    text_nreloc++;
                }
            }

            if (rodata_size > 0 && text) {
                uint8_t *mutable_text = (uint8_t *)text;
                for (size_t i = 0; i < comp->out.str_reloc_count; i++) {
                    ZeroCCStringReloc *sr = &comp->out.str_relocs[i];
                    if (sr->text_patch_offset + 4 <= text_size) {
                        int32_t off = (int32_t)sr->rodata_offset;
                        memcpy(mutable_text + sr->text_patch_offset, &off, 4);
                    }
                    text_relocs[text_nreloc].r_address = (int32_t)sr->text_patch_offset;
                    uint32_t symnum = 2; /* 1-based index of __cstring */
                    uint32_t pcrel = 1;
                    uint32_t len = 2; /* 4 bytes */
                    uint32_t ext = 0; /* local section-relative */
                    uint32_t type = (target_cpu == ZERO_CC_CPU_TYPE_ARM64) ? 3 : ZERO_CC_X86_64_RELOC_SIGNED;
                    text_relocs[text_nreloc].r_info = (symnum & 0x00FFFFFFU) | (pcrel << 24) |
                                                      (len << 25) | (ext << 27) | (type << 28);
                    text_nreloc++;
                }
            }
        }
    }

    uint32_t reloff = 0;
    if (text_nreloc > 0) {
        reloff = macho_align_up(cur_fileoff, 8);
        sects[0].reloff = reloff;
        sects[0].nreloc = text_nreloc;
        cur_fileoff = reloff + (uint32_t)(text_nreloc * sizeof(ZeroCCMachORelocation));
    }

    uint32_t symoff = macho_align_up(cur_fileoff, 8);
    uint32_t stroff = (uint32_t)(symoff + nsyms * sizeof(ZeroCCNlist64));

    ZeroCCSymtabCommand symcmd;
    memset(&symcmd, 0, sizeof(symcmd));
    symcmd.cmd = ZERO_CC_LC_SYMTAB;
    symcmd.cmdsize = symtab_cmd_size;
    symcmd.symoff = symoff;
    symcmd.nsyms = nsyms;
    symcmd.stroff = stroff;
    symcmd.strsize = str_len;

    /* Write headers */
    fwrite(&hdr, sizeof(hdr), 1, f);
    fwrite(&seg, sizeof(seg), 1, f);
    fwrite(sects, sizeof(ZeroCCSection64), nsects, f);
    fwrite(&symcmd, sizeof(symcmd), 1, f);

    /* Pad to first section offset */
    long cur_pos = ftell(f);
    if ((uint32_t)cur_pos < seg.fileoff) {
        size_t pad = seg.fileoff - (uint32_t)cur_pos;
        uint8_t zero = 0;
        for (size_t i = 0; i < pad; i++) fwrite(&zero, 1, 1, f);
    }

    /* Write section data */
    if (text && text_size > 0) fwrite(text, 1, text_size, f);
    if (rodata && rodata_size > 0) {
        cur_pos = ftell(f);
        if ((uint32_t)cur_pos < sects[1].offset) {
            size_t pad = sects[1].offset - (uint32_t)cur_pos;
            uint8_t zero = 0;
            for (size_t i = 0; i < pad; i++) fwrite(&zero, 1, 1, f);
        }
        fwrite(rodata, 1, rodata_size, f);
    }
    if (data && data_size > 0) {
        uint32_t d_off = sects[rodata_size > 0 ? 2 : 1].offset;
        cur_pos = ftell(f);
        if ((uint32_t)cur_pos < d_off) {
            size_t pad = d_off - (uint32_t)cur_pos;
            uint8_t zero = 0;
            for (size_t i = 0; i < pad; i++) fwrite(&zero, 1, 1, f);
        }
        fwrite(data, 1, data_size, f);
    }

    /* Write relocations */
    if (text_nreloc > 0 && text_relocs) {
        cur_pos = ftell(f);
        if ((uint32_t)cur_pos < reloff) {
            size_t pad = reloff - (uint32_t)cur_pos;
            uint8_t zero = 0;
            for (size_t i = 0; i < pad; i++) fwrite(&zero, 1, 1, f);
        }
        fwrite(text_relocs, sizeof(ZeroCCMachORelocation), text_nreloc, f);
    }
    if (text_relocs) free(text_relocs);

    /* Pad to symoff */
    cur_pos = ftell(f);
    if ((uint32_t)cur_pos < symoff) {
        size_t pad = symoff - (uint32_t)cur_pos;
        uint8_t zero = 0;
        for (size_t i = 0; i < pad; i++) fwrite(&zero, 1, 1, f);
    }

    /* Write symbol table */
    for (uint32_t i = 0; i < nsyms; i++) {
        ZeroCCNlist64 nl;
        memset(&nl, 0, sizeof(nl));
        nl.n_strx = syms[i].str_offset;
        nl.n_type = syms[i].type;
        nl.n_sect = syms[i].sect;
        nl.n_desc = syms[i].desc;
        nl.n_value = syms[i].value;
        fwrite(&nl, sizeof(nl), 1, f);
    }

    /* Write string table */
    fwrite(strtab, 1, str_len, f);

    free(sects);
    fclose(f);
    return true;
}

bool zero_cc_macho_write_obj_arch(const char *filename,
                                  const uint8_t *text, size_t text_size,
                                  const uint8_t *rodata, size_t rodata_size,
                                  const uint8_t *data, size_t data_size,
                                  size_t bss_size,
                                  uint32_t cputype)
{
    return macho_write_obj_core(filename, text, text_size, rodata, rodata_size,
                                data, data_size, bss_size, cputype, NULL);
}

bool zero_cc_macho_write_obj(const char *filename,
                             const uint8_t *text, size_t text_size,
                             const uint8_t *rodata, size_t rodata_size,
                             const uint8_t *data, size_t data_size,
                             size_t bss_size)
{
    return zero_cc_macho_write_obj_arch(filename, text, text_size,
                                        rodata, rodata_size,
                                        data, data_size,
                                        bss_size, ZERO_CC_CPU_TYPE_X86_64);
}

/* ---- Sprint 1595: one image layout + writer for MH_EXECUTE/MH_DYLIB ----
 * The layout is computed exactly once here and consumed by the patchers
 * (from-comp and multi-object) and by the writer, so section VM addresses
 * cannot drift between patching and emission. DATA section order:
 * __la_symbol_ptr, __got, __data, __bss. LC_DYLD_INFO_ONLY carries rebase
 * (defined absolute pointers) and bind/weak-bind (imported pointers,
 * including eagerly bound stub slots) streams. */
typedef struct {
    const char *name; /* unmangled; writer adds the leading '_' */
    int kind;         /* 1=text 2=rodata 3=data 4=bss, off within section */
    uint64_t off;
    uint16_t desc;
    bool ext;
} MachoDefSym;

typedef struct {
    const char *name;
    bool weak;
} MachoImport;

typedef struct {
    const char *name;  /* symbol the slot refers to */
    uint64_t init;     /* defined target VM address when !is_bind */
    bool is_bind;      /* imported: dyld/loader binds the slot */
    bool weak;
} MachoGotSlot;

typedef struct {
    uint64_t seg_off;  /* offset within the __DATA segment */
    const char *name;
    int64_t addend;
    bool weak;
} MachoBindEntry;

typedef struct {
    bool is_dylib;
    uint32_t cpu;
    const char *id_name;
    const uint8_t *text; size_t text_size;
    const uint8_t *rodata; size_t rodata_size;
    const uint8_t *data; size_t data_size;
    size_t bss_size;
    uint32_t entry_offset;
    const MachoImport *stubs; uint32_t stub_count;
    const MachoGotSlot *got; uint32_t got_count;
    const MachoDefSym *defs; uint32_t def_count;
    const MachoImport *imports; uint32_t import_count;
    const uint64_t *rebase_offs; uint32_t rebase_count; /* __DATA-relative */
    const MachoBindEntry *binds; uint32_t bind_count;   /* data pointers */
    const uint32_t *init_offsets; uint32_t init_count;  /* ctor text offsets, run order */
    const uint32_t *term_offsets; uint32_t term_count;  /* dtor text offsets, run order */
    const char **extra_dylibs; uint32_t extra_count;
} MachoImage;

typedef struct {
    uint64_t text_vmaddr, data_vmaddr;
    uint32_t text_sec_off, stubs_off, rodata_off, text_filesize;
    uint32_t data_fileoff, data_filesize;
    uint64_t data_vmsize;
    uint32_t la_seg_off, got_seg_off, init_seg_off, term_seg_off;
    uint32_t data_seg_off, bss_seg_off;
    uint32_t text_nsects, data_nsects, ncmds, sizeofcmds;
    uint32_t data_seg_index;
    bool has_data;
} MachoLayout;

static void macho_layout_compute(const MachoImage *img, MachoLayout *lay) {
    memset(lay, 0, sizeof(*lay));
    uint32_t stub_inst = (img->cpu == ZERO_CC_CPU_TYPE_ARM64) ? 12 : 6;
    uint32_t stubs_size = img->stub_count * stub_inst;
    uint32_t la_size = img->stub_count * 8;
    uint32_t got_size = img->got_count * 8;
    lay->text_nsects = 1 + (stubs_size ? 1 : 0) + (img->rodata_size ? 1 : 0);
    lay->data_nsects = (la_size ? 1 : 0) + (got_size ? 1 : 0) +
                       (img->init_count ? 1 : 0) + (img->term_count ? 1 : 0) +
                       (img->data_size ? 1 : 0) + (img->bss_size ? 1 : 0);
    lay->has_data = lay->data_nsects > 0;
    uint32_t extra_bytes = 0;
    for (uint32_t k = 0; k < img->extra_count; k++)
        extra_bytes += macho_align_up(24 + (uint32_t)strlen(img->extra_dylibs[k]) + 1, 8);
    uint32_t cmd_text = (uint32_t)sizeof(ZeroCCSegmentCommand64) +
                        lay->text_nsects * (uint32_t)sizeof(ZeroCCSection64);
    uint32_t cmd_data = lay->has_data ? (uint32_t)sizeof(ZeroCCSegmentCommand64) +
                        lay->data_nsects * (uint32_t)sizeof(ZeroCCSection64) : 0;
    if (img->is_dylib) {
        lay->ncmds = 7 + (lay->has_data ? 1 : 0) + img->extra_count;
        lay->sizeofcmds = cmd_text + cmd_data + (uint32_t)sizeof(ZeroCCSegmentCommand64) +
            56 + 56 + extra_bytes + (uint32_t)sizeof(ZeroCCSymtabCommand) +
            (uint32_t)sizeof(ZeroCCDysymtabCommand) + (uint32_t)sizeof(ZeroCCDyldInfoCommand);
        lay->data_seg_index = 1;
    } else {
        lay->ncmds = 9 + (lay->has_data ? 1 : 0) + img->extra_count;
        lay->sizeofcmds = (uint32_t)sizeof(ZeroCCSegmentCommand64) + cmd_text + cmd_data +
            (uint32_t)sizeof(ZeroCCSegmentCommand64) + 32 + 56 + extra_bytes +
            (uint32_t)sizeof(ZeroCCEntryPointCommand) + (uint32_t)sizeof(ZeroCCSymtabCommand) +
            (uint32_t)sizeof(ZeroCCDysymtabCommand) + (uint32_t)sizeof(ZeroCCDyldInfoCommand);
        lay->data_seg_index = 2;
    }
    lay->text_vmaddr = img->is_dylib ? 0 : 0x100000000ULL;
    lay->text_sec_off = macho_align_up((uint32_t)sizeof(ZeroCCMachHeader64) + lay->sizeofcmds, 16);
    uint32_t cur = lay->text_sec_off + macho_align_up((uint32_t)img->text_size, 16);
    if (stubs_size) { lay->stubs_off = cur; cur = macho_align_up(cur + stubs_size, 16); }
    if (img->rodata_size) { lay->rodata_off = cur; cur += (uint32_t)img->rodata_size; }
    lay->text_filesize = macho_align_up(cur, MACHO_PAGE_SIZE);
    lay->data_vmaddr = lay->text_vmaddr + lay->text_filesize;
    lay->data_fileoff = lay->text_filesize;
    uint32_t dcur = 0;
    if (la_size) { lay->la_seg_off = dcur; dcur = macho_align_up(dcur + la_size, 16); }
    if (got_size) { lay->got_seg_off = dcur; dcur = macho_align_up(dcur + got_size, 16); }
    if (img->init_count) { lay->init_seg_off = dcur; dcur = macho_align_up(dcur + img->init_count * 8, 16); }
    if (img->term_count) { lay->term_seg_off = dcur; dcur = macho_align_up(dcur + img->term_count * 8, 16); }
    if (img->data_size) { lay->data_seg_off = dcur; dcur += (uint32_t)img->data_size; }
    if (img->bss_size) { lay->bss_seg_off = dcur; dcur += (uint32_t)img->bss_size; }
    lay->data_filesize = lay->has_data ?
        macho_align_up((img->bss_size ? lay->bss_seg_off : dcur), MACHO_PAGE_SIZE) : 0;
    lay->data_vmsize = lay->has_data ? macho_align_up(dcur, MACHO_PAGE_SIZE) : 0;
}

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

static int macho_cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static bool macho_pad_to(FILE *f, uint32_t off) {
    long pos = ftell(f);
    if (pos < 0) return false;
    static const uint8_t zeros[256] = {0};
    while ((uint32_t)pos < off) {
        uint32_t chunk = off - (uint32_t)pos;
        if (chunk > sizeof(zeros)) chunk = sizeof(zeros);
        if (fwrite(zeros, 1, chunk, f) != chunk) return false;
        pos += chunk;
    }
    return true;
}

static uint64_t macho_def_vmaddr(const MachoLayout *lay, const MachoDefSym *d) {
    switch (d->kind) {
    case 1: return lay->text_vmaddr + lay->text_sec_off + d->off;
    case 2: return lay->text_vmaddr + lay->rodata_off + d->off;
    case 3: return lay->data_vmaddr + lay->data_seg_off + d->off;
    default: return lay->data_vmaddr + lay->bss_seg_off + d->off;
    }
}

static bool macho_write_image(const char *filename, const MachoImage *img) {
    if (!filename || !img) return false;
    MachoLayout lay;
    macho_layout_compute(img, &lay);
    uint32_t cpu = img->cpu ? img->cpu : ZERO_CC_CPU_TYPE_X86_64;
    uint32_t stub_inst = (cpu == ZERO_CC_CPU_TYPE_ARM64) ? 12 : 6;

    /* Rebase set: caller data pointers + defined GOT slots. */
    uint32_t nrebase = img->rebase_count + img->init_count + img->term_count;
    for (uint32_t i = 0; i < img->got_count; i++) if (!img->got[i].is_bind) nrebase++;
    uint64_t *rebase = calloc(nrebase ? nrebase : 1, sizeof(uint64_t));
    uint32_t ri = 0;
    for (uint32_t i = 0; i < img->rebase_count; i++) rebase[ri++] = img->rebase_offs[i];
    for (uint32_t i = 0; i < img->got_count; i++)
        if (!img->got[i].is_bind) rebase[ri++] = lay.got_seg_off + i * 8;
    for (uint32_t i = 0; i < img->init_count; i++) rebase[ri++] = lay.init_seg_off + i * 8;
    for (uint32_t i = 0; i < img->term_count; i++) rebase[ri++] = lay.term_seg_off + i * 8;
    qsort(rebase, nrebase, sizeof(uint64_t), macho_cmp_u64);
    MachoStream rebase_s = {0}, bind_s = {0}, weak_s = {0};
    macho_encode_rebase(&rebase_s, lay.data_seg_index, rebase, nrebase);
    free(rebase);
    for (uint32_t i = 0; i < img->stub_count; i++)
        macho_encode_bind_one(img->stubs[i].weak ? &weak_s : &bind_s,
                              lay.data_seg_index, lay.la_seg_off + i * 8,
                              img->stubs[i].name, 0, img->stubs[i].weak);
    for (uint32_t i = 0; i < img->got_count; i++)
        if (img->got[i].is_bind)
            macho_encode_bind_one(img->got[i].weak ? &weak_s : &bind_s,
                                  lay.data_seg_index, lay.got_seg_off + i * 8,
                                  img->got[i].name, 0, img->got[i].weak);
    for (uint32_t i = 0; i < img->bind_count; i++)
        macho_encode_bind_one(img->binds[i].weak ? &weak_s : &bind_s,
                              lay.data_seg_index, img->binds[i].seg_off,
                              img->binds[i].name, img->binds[i].addend, img->binds[i].weak);
    if (bind_s.len) ms_put(&bind_s, 0);
    if (weak_s.len) ms_put(&weak_s, 0);

    /* Symbol + string tables: definitions, then undefined imports. */
    uint32_t nsyms = img->def_count + img->import_count;
    size_t str_cap = 1024;
    for (uint32_t i = 0; i < img->def_count; i++) str_cap += strlen(img->defs[i].name) + 2;
    for (uint32_t i = 0; i < img->import_count; i++) str_cap += strlen(img->imports[i].name) + 2;
    char *strtab = calloc(1, str_cap);
    ZeroCCNlist64 *syms = calloc(nsyms ? nsyms : 1, sizeof(ZeroCCNlist64));
    uint32_t str_len = 1;
    for (uint32_t i = 0; i < img->def_count; i++) {
        const MachoDefSym *d = &img->defs[i];
        syms[i].n_strx = str_len;
        if (d->name[0] != '_') strtab[str_len++] = '_';
        size_t l = strlen(d->name) + 1;
        memcpy(strtab + str_len, d->name, l); str_len += (uint32_t)l;
        syms[i].n_type = (uint8_t)(ZERO_CC_N_SECT | (d->ext ? ZERO_CC_N_EXT : 0));
        /* Section ordinal: text/stubs/cstring then la/got/data/bss. */
        uint32_t ord = 0;
        if (d->kind == 1) ord = 1;
        else if (d->kind == 2) ord = 1 + (img->stub_count ? 1 : 0) + 1;
        else {
            ord = lay.text_nsects;
            if (img->stub_count) ord++;
            if (img->got_count) ord++;
            if (img->init_count) ord++;
            if (img->term_count) ord++;
            ord += (d->kind == 3) ? 1 : (img->data_size ? 2 : 1);
        }
        syms[i].n_sect = (uint8_t)ord;
        syms[i].n_desc = d->desc;
        syms[i].n_value = macho_def_vmaddr(&lay, d);
    }
    for (uint32_t i = 0; i < img->import_count; i++) {
        uint32_t idx = img->def_count + i;
        syms[idx].n_strx = str_len;
        if (img->imports[i].name[0] != '_') strtab[str_len++] = '_';
        size_t l = strlen(img->imports[i].name) + 1;
        memcpy(strtab + str_len, img->imports[i].name, l); str_len += (uint32_t)l;
        syms[idx].n_type = ZERO_CC_N_UNDF | ZERO_CC_N_EXT;
        syms[idx].n_desc = (uint16_t)(0x0100 | (img->imports[i].weak ? ZERO_CC_N_WEAK_REF : 0));
    }
    /* Indirect symbols: stub slots, then GOT slots. */
    uint32_t nindirect = img->stub_count + img->got_count;
    uint32_t *indirect = calloc(nindirect ? nindirect : 1, sizeof(uint32_t));
    for (uint32_t i = 0; i < nindirect; i++) {
        const char *name = i < img->stub_count ? img->stubs[i].name
                                               : img->got[i - img->stub_count].name;
        bool is_bind = i < img->stub_count || img->got[i - img->stub_count].is_bind;
        indirect[i] = ZERO_CC_INDIRECT_SYMBOL_LOCAL;
        if (is_bind) {
            for (uint32_t k = 0; k < img->import_count; k++)
                if (strcmp(img->imports[k].name, name) == 0) {
                    indirect[i] = img->def_count + k;
                    break;
                }
        }
    }

    uint64_t linkedit_vmaddr = lay.data_vmaddr + lay.data_vmsize;
    uint32_t linkedit_fileoff = lay.data_fileoff + lay.data_filesize;
    uint32_t symoff = linkedit_fileoff;
    uint32_t stroff = symoff + nsyms * (uint32_t)sizeof(ZeroCCNlist64);
    uint32_t indirectoff = macho_align_up(stroff + str_len, 4);
    uint32_t rebase_off = indirectoff + nindirect * 4;
    uint32_t bind_off = rebase_off + (uint32_t)rebase_s.len;
    uint32_t weak_off = bind_off + (uint32_t)bind_s.len;
    uint32_t linkedit_needed = (weak_off + (uint32_t)weak_s.len) - linkedit_fileoff;
    uint32_t linkedit_filesize = macho_align_up(linkedit_needed, MACHO_PAGE_SIZE);

    FILE *f = fopen(filename, "wb");
    if (!f) { free(strtab); free(syms); free(indirect);
              free(rebase_s.buf); free(bind_s.buf); free(weak_s.buf); return false; }

    ZeroCCMachHeader64 hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = ZERO_CC_MH_MAGIC_64;
    hdr.cputype = cpu;
    hdr.cpusubtype = (cpu == ZERO_CC_CPU_TYPE_ARM64) ?
                     ZERO_CC_CPU_SUBTYPE_ARM64_ALL : ZERO_CC_CPU_SUBTYPE_X86_64_ALL;
    hdr.filetype = img->is_dylib ? ZERO_CC_MH_DYLIB : ZERO_CC_MH_EXECUTE;
    hdr.ncmds = lay.ncmds;
    hdr.sizeofcmds = lay.sizeofcmds;
    hdr.flags = ZERO_CC_MH_DYLDLINK | ZERO_CC_MH_TWOLEVEL |
                (img->is_dylib ? 0 : ZERO_CC_MH_PIE) |
                (img->import_count ? 0 : ZERO_CC_MH_NOUNDEFS);
    fwrite(&hdr, sizeof(hdr), 1, f);

    if (!img->is_dylib) {
        ZeroCCSegmentCommand64 pz; memset(&pz, 0, sizeof(pz));
        pz.cmd = ZERO_CC_LC_SEGMENT_64; pz.cmdsize = sizeof(pz);
        snprintf(pz.segname, sizeof(pz.segname), "__PAGEZERO");
        pz.vmsize = 0x100000000ULL;
        fwrite(&pz, sizeof(pz), 1, f);
    }
    /* __TEXT */
    {
        ZeroCCSegmentCommand64 seg; memset(&seg, 0, sizeof(seg));
        seg.cmd = ZERO_CC_LC_SEGMENT_64;
        seg.cmdsize = (uint32_t)sizeof(seg) + lay.text_nsects * (uint32_t)sizeof(ZeroCCSection64);
        snprintf(seg.segname, sizeof(seg.segname), "__TEXT");
        seg.vmaddr = lay.text_vmaddr; seg.vmsize = lay.text_filesize;
        seg.fileoff = 0; seg.filesize = lay.text_filesize;
        seg.maxprot = ZERO_CC_VM_PROT_ALL;
        seg.initprot = ZERO_CC_VM_PROT_READ | ZERO_CC_VM_PROT_EXECUTE;
        seg.nsects = lay.text_nsects;
        fwrite(&seg, sizeof(seg), 1, f);
        ZeroCCSection64 sec; memset(&sec, 0, sizeof(sec));
        snprintf(sec.sectname, sizeof(sec.sectname), "__text");
        snprintf(sec.segname, sizeof(sec.segname), "__TEXT");
        sec.addr = lay.text_vmaddr + lay.text_sec_off;
        sec.size = img->text_size; sec.offset = lay.text_sec_off; sec.align = 4;
        sec.flags = ZERO_CC_MACHO_S_REGULAR | ZERO_CC_MACHO_S_ATTR_SOME_INSTRUCTIONS |
                    ZERO_CC_MACHO_S_ATTR_PURE_INSTRUCTIONS;
        fwrite(&sec, sizeof(sec), 1, f);
        if (img->stub_count) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__stubs");
            snprintf(sec.segname, sizeof(sec.segname), "__TEXT");
            sec.addr = lay.text_vmaddr + lay.stubs_off;
            sec.size = img->stub_count * stub_inst; sec.offset = lay.stubs_off;
            sec.align = (cpu == ZERO_CC_CPU_TYPE_ARM64 ? 2 : 1);
            sec.flags = ZERO_CC_MACHO_S_SYMBOL_STUBS | ZERO_CC_MACHO_S_ATTR_SOME_INSTRUCTIONS |
                        ZERO_CC_MACHO_S_ATTR_PURE_INSTRUCTIONS;
            sec.reserved1 = 0; sec.reserved2 = stub_inst;
            fwrite(&sec, sizeof(sec), 1, f);
        }
        if (img->rodata_size) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__cstring");
            snprintf(sec.segname, sizeof(sec.segname), "__TEXT");
            sec.addr = lay.text_vmaddr + lay.rodata_off;
            sec.size = img->rodata_size; sec.offset = lay.rodata_off;
            sec.flags = ZERO_CC_MACHO_S_CSTRING_LITERALS;
            fwrite(&sec, sizeof(sec), 1, f);
        }
    }
    /* __DATA */
    if (lay.has_data) {
        ZeroCCSegmentCommand64 seg; memset(&seg, 0, sizeof(seg));
        seg.cmd = ZERO_CC_LC_SEGMENT_64;
        seg.cmdsize = (uint32_t)sizeof(seg) + lay.data_nsects * (uint32_t)sizeof(ZeroCCSection64);
        snprintf(seg.segname, sizeof(seg.segname), "__DATA");
        seg.vmaddr = lay.data_vmaddr; seg.vmsize = lay.data_vmsize;
        seg.fileoff = lay.data_fileoff; seg.filesize = lay.data_filesize;
        seg.maxprot = ZERO_CC_VM_PROT_ALL;
        seg.initprot = ZERO_CC_VM_PROT_READ | ZERO_CC_VM_PROT_WRITE;
        seg.nsects = lay.data_nsects;
        fwrite(&seg, sizeof(seg), 1, f);
        ZeroCCSection64 sec;
        if (img->stub_count) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__la_symbol_ptr");
            snprintf(sec.segname, sizeof(sec.segname), "__DATA");
            sec.addr = lay.data_vmaddr + lay.la_seg_off;
            sec.size = img->stub_count * 8;
            sec.offset = lay.data_fileoff + lay.la_seg_off; sec.align = 3;
            sec.flags = ZERO_CC_MACHO_S_LAZY_SYMBOL_POINTERS;
            sec.reserved1 = 0;
            fwrite(&sec, sizeof(sec), 1, f);
        }
        if (img->got_count) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__got");
            snprintf(sec.segname, sizeof(sec.segname), "__DATA");
            sec.addr = lay.data_vmaddr + lay.got_seg_off;
            sec.size = img->got_count * 8;
            sec.offset = lay.data_fileoff + lay.got_seg_off; sec.align = 3;
            sec.flags = ZERO_CC_MACHO_S_NON_LAZY_SYMBOL_POINTERS;
            sec.reserved1 = img->stub_count;
            fwrite(&sec, sizeof(sec), 1, f);
        }
        if (img->init_count) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__mod_init_func");
            snprintf(sec.segname, sizeof(sec.segname), "__DATA");
            sec.addr = lay.data_vmaddr + lay.init_seg_off;
            sec.size = img->init_count * 8;
            sec.offset = lay.data_fileoff + lay.init_seg_off; sec.align = 3;
            sec.flags = ZERO_CC_MACHO_S_MOD_INIT_FUNC_POINTERS;
            fwrite(&sec, sizeof(sec), 1, f);
        }
        if (img->term_count) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__mod_term_func");
            snprintf(sec.segname, sizeof(sec.segname), "__DATA");
            sec.addr = lay.data_vmaddr + lay.term_seg_off;
            sec.size = img->term_count * 8;
            sec.offset = lay.data_fileoff + lay.term_seg_off; sec.align = 3;
            sec.flags = ZERO_CC_MACHO_S_MOD_TERM_FUNC_POINTERS;
            fwrite(&sec, sizeof(sec), 1, f);
        }
        if (img->data_size) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__data");
            snprintf(sec.segname, sizeof(sec.segname), "__DATA");
            sec.addr = lay.data_vmaddr + lay.data_seg_off;
            sec.size = img->data_size;
            sec.offset = lay.data_fileoff + lay.data_seg_off; sec.align = 3;
            sec.flags = ZERO_CC_MACHO_S_REGULAR;
            fwrite(&sec, sizeof(sec), 1, f);
        }
        if (img->bss_size) {
            memset(&sec, 0, sizeof(sec));
            snprintf(sec.sectname, sizeof(sec.sectname), "__bss");
            snprintf(sec.segname, sizeof(sec.segname), "__DATA");
            sec.addr = lay.data_vmaddr + lay.bss_seg_off;
            sec.size = img->bss_size; sec.offset = 0; sec.align = 3;
            sec.flags = ZERO_CC_MACHO_S_ZEROFILL;
            fwrite(&sec, sizeof(sec), 1, f);
        }
    }
    /* __LINKEDIT */
    {
        ZeroCCSegmentCommand64 seg; memset(&seg, 0, sizeof(seg));
        seg.cmd = ZERO_CC_LC_SEGMENT_64; seg.cmdsize = sizeof(seg);
        snprintf(seg.segname, sizeof(seg.segname), "__LINKEDIT");
        seg.vmaddr = linkedit_vmaddr; seg.vmsize = linkedit_filesize;
        seg.fileoff = linkedit_fileoff; seg.filesize = linkedit_filesize;
        seg.maxprot = ZERO_CC_VM_PROT_ALL; seg.initprot = ZERO_CC_VM_PROT_READ;
        fwrite(&seg, sizeof(seg), 1, f);
    }
    if (!img->is_dylib) {
        uint8_t buf[32]; memset(buf, 0, sizeof(buf));
        ZeroCCDylinkerCommand *c = (ZeroCCDylinkerCommand *)buf;
        c->cmd = ZERO_CC_LC_LOAD_DYLINKER; c->cmdsize = sizeof(buf);
        c->dylinker_name_offset = 12;
        memcpy(buf + 12, "/usr/lib/dyld", 14);
        fwrite(buf, 1, sizeof(buf), f);
    } else {
        uint8_t buf[56]; memset(buf, 0, sizeof(buf));
        ZeroCCDylibCommand *c = (ZeroCCDylibCommand *)buf;
        c->cmd = ZERO_CC_LC_ID_DYLIB; c->cmdsize = sizeof(buf);
        c->dylib_name_offset = 24; c->dylib_timestamp = 1;
        c->dylib_current_version = 0x010000; c->dylib_compatibility_version = 0x010000;
        snprintf((char *)(buf + 24), sizeof(buf) - 24, "%s",
                 img->id_name ? img->id_name : filename);
        fwrite(buf, 1, sizeof(buf), f);
    }
    {
        uint8_t buf[56]; memset(buf, 0, sizeof(buf));
        ZeroCCDylibCommand *c = (ZeroCCDylibCommand *)buf;
        c->cmd = ZERO_CC_LC_LOAD_DYLIB; c->cmdsize = sizeof(buf);
        c->dylib_name_offset = 24; c->dylib_timestamp = 2;
        c->dylib_current_version = 0x05000000; c->dylib_compatibility_version = 0x01000000;
        memcpy(buf + 24, "/usr/lib/libSystem.B.dylib", 27);
        fwrite(buf, 1, sizeof(buf), f);
    }
    for (uint32_t k = 0; k < img->extra_count; k++) {
        uint32_t plen = (uint32_t)strlen(img->extra_dylibs[k]) + 1;
        uint32_t csz = macho_align_up(24 + plen, 8);
        uint8_t *buf = calloc(1, csz);
        ZeroCCDylibCommand *c = (ZeroCCDylibCommand *)buf;
        c->cmd = ZERO_CC_LC_LOAD_DYLIB; c->cmdsize = csz;
        c->dylib_name_offset = 24; c->dylib_timestamp = 2;
        c->dylib_current_version = 0x01000000; c->dylib_compatibility_version = 0x01000000;
        memcpy(buf + 24, img->extra_dylibs[k], plen);
        fwrite(buf, 1, csz, f);
        free(buf);
    }
    if (!img->is_dylib) {
        ZeroCCEntryPointCommand c; memset(&c, 0, sizeof(c));
        c.cmd = ZERO_CC_LC_MAIN; c.cmdsize = sizeof(c);
        c.entryoff = lay.text_sec_off + img->entry_offset;
        fwrite(&c, sizeof(c), 1, f);
    }
    {
        ZeroCCSymtabCommand c; memset(&c, 0, sizeof(c));
        c.cmd = ZERO_CC_LC_SYMTAB; c.cmdsize = sizeof(c);
        c.symoff = symoff; c.nsyms = nsyms; c.stroff = stroff; c.strsize = str_len;
        fwrite(&c, sizeof(c), 1, f);
        ZeroCCDysymtabCommand d; memset(&d, 0, sizeof(d));
        d.cmd = ZERO_CC_LC_DYSYMTAB; d.cmdsize = sizeof(d);
        d.iextdefsym = 0; d.nextdefsym = img->def_count;
        d.iundefsym = img->def_count; d.nundefsym = img->import_count;
        d.indirectsymoff = nindirect ? indirectoff : 0;
        d.nindirectsyms = nindirect;
        fwrite(&d, sizeof(d), 1, f);
        ZeroCCDyldInfoCommand di; memset(&di, 0, sizeof(di));
        di.cmd = ZERO_CC_LC_DYLD_INFO_ONLY; di.cmdsize = sizeof(di);
        di.rebase_off = rebase_s.len ? rebase_off : 0;
        di.rebase_size = (uint32_t)rebase_s.len;
        di.bind_off = bind_s.len ? bind_off : 0;
        di.bind_size = (uint32_t)bind_s.len;
        di.weak_bind_off = weak_s.len ? weak_off : 0;
        di.weak_bind_size = (uint32_t)weak_s.len;
        fwrite(&di, sizeof(di), 1, f);
    }
    /* Section contents */
    macho_pad_to(f, lay.text_sec_off);
    if (img->text_size) fwrite(img->text, 1, img->text_size, f);
    if (img->stub_count) {
        macho_pad_to(f, lay.stubs_off);
        for (uint32_t i = 0; i < img->stub_count; i++) {
            uint64_t stub_addr = lay.text_vmaddr + lay.stubs_off + i * stub_inst;
            uint64_t slot_addr = lay.data_vmaddr + lay.la_seg_off + i * 8;
            if (cpu == ZERO_CC_CPU_TYPE_ARM64) {
                int32_t p_delta = (int32_t)((slot_addr >> 12) - (stub_addr >> 12));
                uint32_t adrp = 0x90000010U | ((uint32_t)(p_delta & 3) << 29) |
                                ((uint32_t)((p_delta >> 2) & 0x7FFFF) << 5);
                uint32_t ldr = 0xF9400010U | (((uint32_t)(slot_addr & 0xFFF) >> 3) << 10);
                uint32_t br = 0xD61F0200U;
                fwrite(&adrp, 4, 1, f); fwrite(&ldr, 4, 1, f); fwrite(&br, 4, 1, f);
            } else {
                int32_t disp = (int32_t)(slot_addr - (stub_addr + 6));
                uint8_t jmp[6] = {0xFF, 0x25, 0, 0, 0, 0};
                memcpy(jmp + 2, &disp, 4);
                fwrite(jmp, 1, 6, f);
            }
        }
    }
    if (img->rodata_size) {
        macho_pad_to(f, lay.rodata_off);
        fwrite(img->rodata, 1, img->rodata_size, f);
    }
    if (lay.has_data) {
        macho_pad_to(f, lay.data_fileoff + lay.la_seg_off);
        if (img->stub_count) macho_pad_to(f, lay.data_fileoff + lay.la_seg_off + img->stub_count * 8);
        if (img->got_count) {
            macho_pad_to(f, lay.data_fileoff + lay.got_seg_off);
            for (uint32_t i = 0; i < img->got_count; i++) {
                uint64_t v = img->got[i].is_bind ? 0 : img->got[i].init;
                fwrite(&v, 8, 1, f);
            }
        }
        if (img->init_count) {
            macho_pad_to(f, lay.data_fileoff + lay.init_seg_off);
            for (uint32_t i = 0; i < img->init_count; i++) {
                uint64_t v = lay.text_vmaddr + lay.text_sec_off + img->init_offsets[i];
                fwrite(&v, 8, 1, f);
            }
        }
        if (img->term_count) {
            macho_pad_to(f, lay.data_fileoff + lay.term_seg_off);
            for (uint32_t i = 0; i < img->term_count; i++) {
                uint64_t v = lay.text_vmaddr + lay.text_sec_off + img->term_offsets[i];
                fwrite(&v, 8, 1, f);
            }
        }
        if (img->data_size) {
            macho_pad_to(f, lay.data_fileoff + lay.data_seg_off);
            fwrite(img->data, 1, img->data_size, f);
        }
    }
    macho_pad_to(f, symoff);
    fwrite(syms, sizeof(ZeroCCNlist64), nsyms, f);
    fwrite(strtab, 1, str_len, f);
    macho_pad_to(f, indirectoff);
    if (nindirect) fwrite(indirect, 4, nindirect, f);
    macho_pad_to(f, rebase_off);
    if (rebase_s.len) fwrite(rebase_s.buf, 1, rebase_s.len, f);
    if (bind_s.len) fwrite(bind_s.buf, 1, bind_s.len, f);
    if (weak_s.len) fwrite(weak_s.buf, 1, weak_s.len, f);
    macho_pad_to(f, linkedit_fileoff + linkedit_filesize);
    bool ok = fclose(f) == 0;
    free(strtab); free(syms); free(indirect);
    free(rebase_s.buf); free(bind_s.buf); free(weak_s.buf);
    return ok;
}

bool zero_cc_macho_write_exe_arch_ext(const char *filename,
                                      const uint8_t *text, size_t text_size,
                                      const uint8_t *rodata, size_t rodata_size,
                                      const uint8_t *data, size_t data_size,
                                      size_t bss_size,
                                      uint32_t entry_offset,
                                      uint32_t cputype,
                                      const char **import_names, uint32_t import_count,
                                      const char **extra_dylibs, uint32_t extra_dylib_count)
{
    MachoImport *imps = calloc(import_count ? import_count : 1, sizeof(MachoImport));
    for (uint32_t i = 0; i < import_count; i++) imps[i].name = import_names[i];
    MachoDefSym main_def = { "main", 1, entry_offset, 0, true };
    MachoImage img; memset(&img, 0, sizeof(img));
    img.cpu = cputype; img.text = text; img.text_size = text_size;
    img.rodata = rodata; img.rodata_size = rodata_size;
    img.data = data; img.data_size = data_size; img.bss_size = bss_size;
    img.entry_offset = entry_offset;
    img.stubs = imps; img.stub_count = import_count;
    img.defs = &main_def; img.def_count = 1;
    img.imports = imps; img.import_count = import_count;
    img.extra_dylibs = extra_dylibs; img.extra_count = extra_dylib_count;
    bool ok = macho_write_image(filename, &img);
    free(imps);
    return ok;
}

bool zero_cc_macho_write_exe_arch(const char *filename,
                                  const uint8_t *text, size_t text_size,
                                  const uint8_t *rodata, size_t rodata_size,
                                  const uint8_t *data, size_t data_size,
                                  size_t bss_size,
                                  uint32_t entry_offset,
                                  uint32_t cputype)
{
    return zero_cc_macho_write_exe_arch_ext(filename, text, text_size,
                                            rodata, rodata_size,
                                            data, data_size,
                                            bss_size, entry_offset,
                                            cputype, NULL, 0, NULL, 0);
}

bool zero_cc_macho_write_exe(const char *filename,
                             const uint8_t *text, size_t text_size,
                             const uint8_t *rodata, size_t rodata_size,
                             const uint8_t *data, size_t data_size,
                             size_t bss_size,
                             uint32_t entry_offset)
{
    return zero_cc_macho_write_exe_arch(filename, text, text_size,
                                        rodata, rodata_size,
                                        data, data_size,
                                        bss_size, entry_offset,
                                        ZERO_CC_CPU_TYPE_X86_64);
}

/* Resolve a symbol in this TU: defined VM address, or imported.
 * Returns true when defined; *weak reports weak binding either way. */
static bool macho_resolve_comp(ZeroCCCompiler *comp, const MachoLayout *lay,
                               const char *name, uint64_t *vm, bool *weak) {
    *weak = false;
    for (int hop = 0; hop < 4; hop++) {
        ZeroCCGlobalVar *gv = find_global_var(comp, name);
        if (gv && gv->alias_target[0]) { name = gv->alias_target; continue; }
        if (gv) {
            *weak = gv->is_weak != 0;
            if (gv->is_extern) return false;
            if (gv->is_rodata) *vm = lay->text_vmaddr + lay->rodata_off + gv->data_offset;
            else if (gv->is_bss) *vm = lay->data_vmaddr + lay->bss_seg_off + gv->data_offset;
            else *vm = lay->data_vmaddr + lay->data_seg_off + gv->data_offset;
            return true;
        }
        ZeroCCFunction *fn = zero_cc_find_function_by_symbol(comp, name);
        if (fn && fn->alias_target[0]) { name = fn->alias_target; continue; }
        if (fn) {
            *weak = fn->is_weak != 0;
            if (fn->is_prototype || fn->is_external) return false;
            *vm = lay->text_vmaddr + lay->text_sec_off + fn->text_offset;
            return true;
        }
        return false;
    }
    return false;
}

static void macho_patch_arm64_pair(uint8_t *text, size_t patch_off,
                                   uint64_t insn_vm, uint64_t target_vm, bool is_got_load) {
    /* patch_off points at the add/ldr; the adrp is 4 bytes earlier. */
    if (patch_off < 4) return;
    uint64_t adrp_vm = insn_vm - 4;
    int64_t p_delta = (int64_t)(target_vm >> 12) - (int64_t)(adrp_vm >> 12);
    uint32_t adrp, lo;
    memcpy(&adrp, text + patch_off - 4, 4);
    memcpy(&lo, text + patch_off, 4);
    adrp = (adrp & 0x9F00001FU) | ((uint32_t)(p_delta & 3) << 29) |
           ((uint32_t)((p_delta >> 2) & 0x7FFFF) << 5);
    uint32_t poff = (uint32_t)(target_vm & 0xFFF);
    lo = (lo & 0xFFC003FFU) | ((is_got_load ? (poff >> 3) : poff) << 10);
    memcpy(text + patch_off - 4, &adrp, 4);
    memcpy(text + patch_off, &lo, 4);
}

bool zero_cc_macho_write_binary_from_comp(const char *filename,
                                         ZeroCCCompiler *comp,
                                         const ZeroCCMachoOptions *opts)
{
    if (!filename || !comp) return false;
    bool is_dylib = opts ? opts->is_dylib : false;
    uint32_t cpu = (opts && opts->cputype) ? opts->cputype :
                   ((comp->tgt.isa == ISA_AARCH64) ? ZERO_CC_CPU_TYPE_ARM64
                                                    : ZERO_CC_CPU_TYPE_X86_64);
    bool arm64 = cpu == ZERO_CC_CPU_TYPE_ARM64;

    /* Darwin TLS needs thread-vars (stage 4); diagnose instead of the
     * silent segfault the unpatched local-exec sequence produced. */
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        if (comp->syms.global_vars[i].is_tls) {
            fprintf(stderr, "zerocc: error: _Thread_local '%s' is not supported "
                            "for Darwin yet (no thread-vars emission)\n",
                    comp->syms.global_vars[i].name);
            return false;
        }
    }
    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        if (comp->out.relocs[i].is_tls) {
            fprintf(stderr, "zerocc: error: thread-local access to '%s' is not "
                            "supported for Darwin yet (no thread-vars emission)\n",
                    comp->out.relocs[i].target_symbol);
            return false;
        }
    }

    size_t text_size = comp->out.text_section.length;
    size_t rodata_size = comp->out.rodata_section.length;
    size_t data_size = comp->out.data_section.length;
    size_t bss_size = 0;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->is_bss && !gv->is_extern) {
            size_t end = gv->data_offset + gv->size;
            if (end > bss_size) bss_size = end;
        }
    }
    uint32_t entry_offset = 0;
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *f = &comp->syms.functions[i];
        if (f->name[0] && strcmp(f->name, "main") == 0 && !f->is_prototype) {
            entry_offset = (uint32_t)f->text_offset;
            break;
        }
    }

    /* Collect stubs (external calls), GOT slots (GOT_PCREL), imports.
     * Layout depends only on counts, so collect names first with a
     * provisional layout for definedness, then compute the real one. */
    MachoLayout probe_lay; memset(&probe_lay, 0, sizeof(probe_lay));
    MachoImport *stubs = NULL; uint32_t nstubs = 0, stub_cap = 0;
    MachoGotSlot *got = NULL; uint32_t ngot = 0, got_cap = 0;
    MachoImport *imports = NULL; uint32_t nimports = 0, imp_cap = 0;
    MachoBindEntry *binds = NULL; uint32_t nbinds = 0, bind_cap = 0;
    uint64_t *rebases = NULL; uint32_t nrebases = 0, reb_cap = 0;
    bool ok = false;

#define MACHO_PUSH(arr, n, cap, item) do { \
        if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 32; \
            (arr) = realloc((arr), (cap) * sizeof(*(arr))); } \
        (arr)[(n)++] = (item); } while (0)
#define MACHO_ADD_IMPORT(nm, wk) do { \
        bool found_ = false; \
        for (uint32_t k_ = 0; k_ < nimports; k_++) \
            if (strcmp(imports[k_].name, (nm)) == 0) { \
                if (!(wk)) imports[k_].weak = false; found_ = true; break; } \
        if (!found_) { MachoImport mi_ = { (nm), (wk) }; \
            MACHO_PUSH(imports, nimports, imp_cap, mi_); } } while (0)

    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        uint64_t vm; bool weak;
        const char *name = r->target_symbol;
        if (strncmp(name, "__data_", 7) == 0) continue;
        bool defined = macho_resolve_comp(comp, &probe_lay, name, &vm, &weak);
        if (r->is_call || r->is_abs_call) {
            if (!defined) {
                bool found = false;
                for (uint32_t k = 0; k < nstubs; k++)
                    if (strcmp(stubs[k].name, name) == 0) found = true;
                if (!found) { MachoImport mi = { name, weak };
                              MACHO_PUSH(stubs, nstubs, stub_cap, mi); }
                MACHO_ADD_IMPORT(name, weak);
            }
        } else if (r->addr_mat_kind == 2 /* ZC_ADDR_GOT_PCREL */) {
            bool found = false;
            for (uint32_t k = 0; k < ngot; k++)
                if (strcmp(got[k].name, name) == 0) found = true;
            if (!found) {
                MachoGotSlot gs; memset(&gs, 0, sizeof(gs));
                gs.name = name; gs.is_bind = !defined; gs.weak = weak;
                MACHO_PUSH(got, ngot, got_cap, gs);
            }
            if (!defined) MACHO_ADD_IMPORT(name, weak);
        }
    }
    for (size_t i = 0; i < comp->out.data_reloc_count; i++) {
        ZeroCCDataReloc *dr = &comp->out.data_relocs[i];
        if (dr->target_kind == 2 || dr->target_kind == 3) {
            uint64_t vm; bool weak;
            if (!macho_resolve_comp(comp, &probe_lay, dr->target_extern_name, &vm, &weak))
                MACHO_ADD_IMPORT(dr->target_extern_name, weak);
        }
    }

    MachoImage img; memset(&img, 0, sizeof(img));
    img.is_dylib = is_dylib; img.cpu = cpu;
    img.id_name = (opts && opts->dylib_name) ? opts->dylib_name : filename;
    img.text_size = text_size; img.rodata_size = rodata_size;
    img.data_size = data_size; img.bss_size = bss_size;
    img.entry_offset = entry_offset;
    img.stub_count = nstubs; img.got_count = ngot;
    uint32_t init_offs[256], term_offs[256];
    img.init_count = (uint32_t)zc_startup_offsets(comp, ZC_STARTUP_CTOR, init_offs, 256);
    img.term_count = (uint32_t)zc_startup_offsets(comp, ZC_STARTUP_DTOR, term_offs, 256);
    if (img.init_count > 256 || img.term_count > 256) {
        fprintf(stderr, "zerocc: error: too many constructors/destructors for Mach-O\n");
        free(stubs); free(got); free(imports); free(binds); free(rebases);
        return false;
    }
    img.init_offsets = init_offs; img.term_offsets = term_offs;
    MachoLayout lay;
    macho_layout_compute(&img, &lay);
    for (uint32_t k = 0; k < ngot; k++) {
        if (!got[k].is_bind) {
            uint64_t vm; bool weak;
            macho_resolve_comp(comp, &lay, got[k].name, &vm, &weak);
            got[k].init = vm;
        }
    }

    uint8_t *patched_text = malloc(text_size ? text_size : 1);
    uint8_t *patched_data = malloc(data_size ? data_size : 1);
    memcpy(patched_text, comp->out.text_section.data, text_size);
    memcpy(patched_data, comp->out.data_section.data, data_size);
    uint32_t stub_inst = arm64 ? 12 : 6;

    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        const char *name = r->target_symbol;
        size_t off = r->text_patch_offset;
        uint64_t vm; bool weak;
        if (strncmp(name, "__data_", 7) == 0) {
            if (macho_resolve_comp(comp, &lay, name + 7, &vm, &weak) && off + 4 <= text_size) {
                int32_t disp = (int32_t)(vm - (lay.text_vmaddr + lay.text_sec_off + off + 4));
                memcpy(patched_text + off, &disp, 4);
            }
            continue;
        }
        bool defined = macho_resolve_comp(comp, &lay, name, &vm, &weak);
        if (r->is_call) {
            uint64_t target = vm;
            if (!defined) {
                target = 0;
                for (uint32_t k = 0; k < nstubs; k++)
                    if (strcmp(stubs[k].name, name) == 0)
                        target = lay.text_vmaddr + lay.stubs_off + k * stub_inst;
            }
            if (arm64 && off + 4 <= text_size) {
                uint64_t insn_vm = lay.text_vmaddr + lay.text_sec_off + off;
                int64_t delta = (int64_t)target - (int64_t)insn_vm;
                uint32_t insn; memcpy(&insn, patched_text + off, 4);
                insn = (insn & 0xFC000000U) | (uint32_t)((delta >> 2) & 0x03FFFFFF);
                memcpy(patched_text + off, &insn, 4);
            } else if (off + 4 <= text_size) {
                int32_t disp = (int32_t)(target - (lay.text_vmaddr + lay.text_sec_off + off + 4));
                memcpy(patched_text + off, &disp, 4);
            }
        } else if (r->is_abs_call) {
            uint64_t target = vm;
            if (!defined) {
                target = 0;
                for (uint32_t k = 0; k < nstubs; k++)
                    if (strcmp(stubs[k].name, name) == 0)
                        target = lay.text_vmaddr + lay.stubs_off + k * stub_inst;
            }
            if (off + 8 <= text_size) memcpy(patched_text + off, &target, 8);
        } else if (r->addr_mat_kind == 2 /* GOT_PCREL */) {
            uint64_t slot = 0;
            for (uint32_t k = 0; k < ngot; k++)
                if (strcmp(got[k].name, name) == 0)
                    slot = lay.data_vmaddr + lay.got_seg_off + k * 8;
            if (arm64) {
                macho_patch_arm64_pair(patched_text, off,
                    lay.text_vmaddr + lay.text_sec_off + off, slot, true);
            } else if (off + 4 <= text_size) {
                int32_t disp = (int32_t)(slot - (lay.text_vmaddr + lay.text_sec_off + off + 4));
                memcpy(patched_text + off, &disp, 4);
            }
        } else if (r->addr_mat_kind == 1 /* RIP_REL */ || r->addr_mat_kind == 0) {
            if (!defined) {
                fprintf(stderr, "zerocc: error: undefined symbol '%s' in Mach-O "
                                "address materialization\n", name);
                goto done;
            }
            if (arm64) {
                macho_patch_arm64_pair(patched_text, off,
                    lay.text_vmaddr + lay.text_sec_off + off, vm, false);
            } else if (r->addr_mat_kind == 1 && off + 4 <= text_size) {
                int32_t disp = (int32_t)(vm - (lay.text_vmaddr + lay.text_sec_off + off + 4));
                memcpy(patched_text + off, &disp, 4);
            } else if (off + 8 <= text_size) {
                memcpy(patched_text + off, &vm, 8);
            }
        }
    }
    for (size_t i = 0; i < comp->out.str_reloc_count; i++) {
        ZeroCCStringReloc *sr = &comp->out.str_relocs[i];
        uint64_t target = lay.text_vmaddr + lay.rodata_off + sr->rodata_offset;
        if (arm64) {
            macho_patch_arm64_pair(patched_text, sr->text_patch_offset,
                lay.text_vmaddr + lay.text_sec_off + sr->text_patch_offset, target, false);
        } else if (sr->text_patch_offset + 4 <= text_size) {
            int32_t disp = (int32_t)(target -
                (lay.text_vmaddr + lay.text_sec_off + sr->text_patch_offset + 4));
            memcpy(patched_text + sr->text_patch_offset, &disp, 4);
        }
    }

    /* Data pointer initializers: defined targets get a rebase entry,
     * imported targets a bind entry with addend. */
    for (size_t i = 0; i < comp->out.data_reloc_count; i++) {
        ZeroCCDataReloc *dr = &comp->out.data_relocs[i];
        if (dr->data_patch_offset + 8 > data_size) continue;
        uint64_t seg_off = lay.data_seg_off + dr->data_patch_offset;
        uint64_t target = 0; bool have = true; bool is_bind = false;
        bool weak = false; int64_t addend = 0; const char *bind_name = NULL;
        switch (dr->target_kind) {
        case 0:
            target = lay.text_vmaddr + lay.rodata_off + dr->rodata_offset +
                     dr->target_data_offset;
            break;
        case 1: {
            ZeroCCGlobalVar *tv = &comp->syms.global_vars[dr->target_global_idx];
            size_t t_off = (dr->target_data_offset == (size_t)-1)
                           ? tv->data_offset : dr->target_data_offset;
            if (tv->is_rodata) target = lay.text_vmaddr + lay.rodata_off + t_off;
            else if (tv->is_bss) target = lay.data_vmaddr + lay.bss_seg_off + t_off;
            else target = lay.data_vmaddr + lay.data_seg_off + t_off;
            break;
        }
        case 2:
        case 3: {
            uint64_t vm;
            if (macho_resolve_comp(comp, &lay, dr->target_extern_name, &vm, &weak)) {
                target = vm + (dr->target_kind == 2 ? dr->target_data_offset : 0);
            } else {
                is_bind = true; bind_name = dr->target_extern_name;
                addend = dr->target_kind == 2 ? (int64_t)dr->target_data_offset : 0;
            }
            break;
        }
        case 4:
            target = lay.data_vmaddr + lay.data_seg_off + dr->target_data_offset;
            break;
        case 5:
            target = lay.text_vmaddr + lay.text_sec_off + dr->target_data_offset;
            break;
        case 6: {
            int64_t diff = (int64_t)dr->target_data_offset;
            size_t sz = dr->rodata_offset ? dr->rodata_offset : 4;
            memcpy(patched_data + dr->data_patch_offset, &diff, sz);
            have = false;
            break;
        }
        default:
            have = false;
            break;
        }
        if (!have) continue;
        if (is_bind) {
            MachoBindEntry be = { seg_off, bind_name, addend, weak };
            MACHO_PUSH(binds, nbinds, bind_cap, be);
            uint64_t zero = 0;
            memcpy(patched_data + dr->data_patch_offset, &zero, 8);
        } else {
            memcpy(patched_data + dr->data_patch_offset, &target, 8);
            MACHO_PUSH(rebases, nrebases, reb_cap, seg_off);
        }
    }

    /* Defined symbols for the symbol table (exports for a dylib). */
    MachoDefSym *defs = NULL; uint32_t ndefs = 0, def_cap = 0;
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *fn = &comp->syms.functions[i];
        if (fn->is_prototype || fn->is_external || !fn->name[0] || fn->is_static) continue;
        MachoDefSym d = { zero_cc_fn_emit_symbol(fn), 1, fn->text_offset,
                          (uint16_t)(fn->is_weak ? ZERO_CC_N_WEAK_DEF : 0),
                          fn->visibility != 1 && fn->visibility != 2 };
        MACHO_PUSH(defs, ndefs, def_cap, d);
    }
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->is_extern || !gv->name[0] || gv->is_static || gv->alias_target[0]) continue;
        MachoDefSym d = { gv->name, gv->is_rodata ? 2 : (gv->is_bss ? 4 : 3),
                          gv->data_offset,
                          (uint16_t)(gv->is_weak ? ZERO_CC_N_WEAK_DEF : 0),
                          gv->visibility != 1 && gv->visibility != 2 };
        MACHO_PUSH(defs, ndefs, def_cap, d);
    }

    img.text = patched_text;
    img.rodata = (const uint8_t *)comp->out.rodata_section.data;
    img.data = patched_data;
    img.stubs = stubs; img.got = got; img.got_count = ngot;
    img.defs = defs; img.def_count = ndefs;
    img.imports = imports; img.import_count = nimports;
    img.rebase_offs = rebases; img.rebase_count = nrebases;
    img.binds = binds; img.bind_count = nbinds;
    ok = macho_write_image(filename, &img);
    free(defs);
done:
    free(patched_text); free(patched_data);
    free(stubs); free(got); free(imports); free(binds); free(rebases);
#undef MACHO_PUSH
#undef MACHO_ADD_IMPORT
    return ok;
}

bool zero_cc_macho_write_exe_from_comp(const char *filename, ZeroCCCompiler *comp) {
    ZeroCCMachoOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.is_dylib = false;
    opts.cputype = (comp && comp->tgt.isa == ISA_AARCH64) ? ZERO_CC_CPU_TYPE_ARM64 : ZERO_CC_CPU_TYPE_X86_64;
    return zero_cc_macho_write_binary_from_comp(filename, comp, &opts);
}

bool zero_cc_macho_write_dylib_from_comp(const char *filename, ZeroCCCompiler *comp) {
    ZeroCCMachoOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.is_dylib = true;
    opts.cputype = (comp && comp->tgt.isa == ISA_AARCH64) ? ZERO_CC_CPU_TYPE_ARM64 : ZERO_CC_CPU_TYPE_X86_64;
    return zero_cc_macho_write_binary_from_comp(filename, comp, &opts);
}

bool zero_cc_macho_write_obj_from_comp(const char *filename, ZeroCCCompiler *comp) {
    if (!filename || !comp || zc_reject_startup(comp, "macho", "--macho")) return false;

    const uint8_t *text_data = (const uint8_t *)comp->out.text_section.data;
    size_t text_size = comp->out.text_section.length;
    const uint8_t *rodata_data = (const uint8_t *)comp->out.rodata_section.data;
    size_t rodata_size = comp->out.rodata_section.length;
    const uint8_t *data_data = (const uint8_t *)comp->out.data_section.data;
    size_t data_size = comp->out.data_section.length;
    size_t bss_size = 0;

    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->is_bss) {
            size_t end = gv->data_offset + gv->size;
            if (end > bss_size) bss_size = end;
        }
    }

    uint32_t cputype = (comp->tgt.isa == ISA_AARCH64) ? ZERO_CC_CPU_TYPE_ARM64 : ZERO_CC_CPU_TYPE_X86_64;
    return macho_write_obj_core(filename,
                                text_data, text_size,
                                rodata_data, rodata_size,
                                data_data, data_size,
                                bss_size,
                                cputype,
                                comp);
}

bool zero_cc_macho_link_objects(const char *filename,
                                const char **obj_files,
                                size_t obj_count,
                                const ZeroCCMachoOptions *opts)
{
    if (!filename || !obj_files || obj_count == 0) return false;

    ZeroCCMachoParsedObject *parsed = (ZeroCCMachoParsedObject *)calloc(obj_count, sizeof(ZeroCCMachoParsedObject));
    if (!parsed) return false;

    char err[256];
    uint32_t target_cpu = 0;
    for (size_t i = 0; i < obj_count; i++) {
        if (!zero_cc_macho_read_object_file(obj_files[i], &parsed[i], err, sizeof(err))) {
            fprintf(stderr, "zerocc: error reading Mach-O object %s: %s\n", obj_files[i], err);
            for (size_t j = 0; j <= i; j++) zero_cc_macho_parsed_object_free(&parsed[j]);
            free(parsed);
            return false;
        }
        if (target_cpu == 0) target_cpu = parsed[i].cputype;
    }
    if (opts && opts->cputype != 0) target_cpu = opts->cputype;
    if (target_cpu == 0) target_cpu = ZERO_CC_CPU_TYPE_X86_64;

    /* Buffers for combined sections */
    size_t text_cap = 65536, text_size = 0;
    uint8_t *text_buf = (uint8_t *)calloc(1, text_cap);
    size_t rodata_cap = 65536, rodata_size = 0;
    uint8_t *rodata_buf = (uint8_t *)calloc(1, rodata_cap);
    size_t data_cap = 65536, data_size = 0;
    uint8_t *data_buf = (uint8_t *)calloc(1, data_cap);
    size_t bss_size = 0;

    size_t *obj_text_off = (size_t *)calloc(obj_count, sizeof(size_t));
    size_t *obj_rodata_off = (size_t *)calloc(obj_count, sizeof(size_t));
    size_t *obj_data_off = (size_t *)calloc(obj_count, sizeof(size_t));
    size_t *obj_bss_off = (size_t *)calloc(obj_count, sizeof(size_t));

    bool is_dylib = (opts && opts->is_dylib);

    uint8_t **sec_live = (uint8_t **)calloc(obj_count, sizeof(uint8_t *));
    for (size_t i = 0; i < obj_count; i++) {
        sec_live[i] = (uint8_t *)calloc(parsed[i].section_count > 0 ? parsed[i].section_count : 1, sizeof(uint8_t));
    }

    if (opts && opts->gc_sections) {
        typedef struct {
            size_t obj;
            size_t sec;
        } MachoGcWorkItem;
        size_t q_cap = 256, q_head = 0, q_tail = 0;
        MachoGcWorkItem *q = (MachoGcWorkItem *)malloc(q_cap * sizeof(MachoGcWorkItem));

        #define MACHO_GC_ENQUEUE(o_idx, s_idx) do { \
            size_t _oi = (o_idx); size_t _si = (s_idx); \
            if (_oi < obj_count && _si < parsed[_oi].section_count) { \
                if (!sec_live[_oi][_si]) { \
                    sec_live[_oi][_si] = 1; \
                    if (q_tail >= q_cap) { \
                        q_cap *= 2; \
                        q = (MachoGcWorkItem *)realloc(q, q_cap * sizeof(MachoGcWorkItem)); \
                    } \
                    q[q_tail].obj = _oi; \
                    q[q_tail].sec = _si; \
                    q_tail++; \
                } \
            } \
        } while (0)

        /* Seed roots */
        for (size_t i = 0; i < obj_count; i++) {
            for (size_t s = 0; s < parsed[i].symbol_count; s++) {
                const ZeroCCMachoSymParsed *sym = &parsed[i].symbols[s];
                if (sym->sect > 0 && sym->sect <= parsed[i].section_count) {
                    size_t sidx = (size_t)(sym->sect - 1);
                    bool is_root = false;
                    if (is_dylib) {
                        if (sym->is_extern && (sym->type & ZERO_CC_N_SECT)) is_root = true;
                    } else {
                        if (strcmp(sym->name, "_main") == 0 ||
                            strcmp(sym->name, "main") == 0 ||
                            strcmp(sym->name, "_start") == 0 ||
                            strcmp(sym->name, "start") == 0) {
                            is_root = true;
                        }
                    }
                    if (is_root) {
                        MACHO_GC_ENQUEUE(i, sidx);
                    }
                }
            }
        }

        /* Worklist propagation */
        while (q_head < q_tail) {
            MachoGcWorkItem item = q[q_head++];
            const ZeroCCMachoSectParsed *sec = &parsed[item.obj].sections[item.sec];
            for (size_t r = 0; r < sec->reloc_count; r++) {
                const ZeroCCMachoRelocParsed *rel = &sec->relocs[r];
                if (rel->is_extern) {
                    if (rel->symbolnum < parsed[item.obj].symbol_count) {
                        const ZeroCCMachoSymParsed *sym = &parsed[item.obj].symbols[rel->symbolnum];
                        if (sym->sect > 0 && sym->sect <= parsed[item.obj].section_count) {
                            MACHO_GC_ENQUEUE(item.obj, (size_t)(sym->sect - 1));
                        } else if (sym->name[0] != '\0') {
                            for (size_t k = 0; k < obj_count; k++) {
                                for (size_t ks = 0; ks < parsed[k].symbol_count; ks++) {
                                    const ZeroCCMachoSymParsed *t = &parsed[k].symbols[ks];
                                    if (t->sect > 0 && t->sect <= parsed[k].section_count &&
                                        t->is_extern && strcmp(t->name, sym->name) == 0) {
                                        MACHO_GC_ENQUEUE(k, (size_t)(t->sect - 1));
                                        break;
                                    }
                                }
                            }
                        }
                    }
                } else {
                    if (rel->symbolnum > 0 && rel->symbolnum <= parsed[item.obj].section_count) {
                        MACHO_GC_ENQUEUE(item.obj, (size_t)(rel->symbolnum - 1));
                    }
                }
            }
        }
        free(q);
        #undef MACHO_GC_ENQUEUE
    } else {
        for (size_t i = 0; i < obj_count; i++) {
            for (size_t s = 0; s < parsed[i].section_count; s++) {
                sec_live[i][s] = 1;
            }
        }
    }

    /* 1. Combine sections across all objects */
    for (size_t i = 0; i < obj_count; i++) {
        /* __text */
        const ZeroCCMachoSectParsed *s_text = zero_cc_macho_find_section(&parsed[i], "__TEXT", "__text");
        size_t st_idx = s_text ? (size_t)(s_text - parsed[i].sections) : 0;
        if (s_text && s_text->size > 0 && s_text->data && sec_live[i][st_idx]) {
            text_size = macho_align_up((uint32_t)text_size, 16);
            obj_text_off[i] = text_size;
            while (text_size + s_text->size > text_cap) {
                text_cap *= 2;
                text_buf = (uint8_t *)realloc(text_buf, text_cap);
            }
            memcpy(text_buf + text_size, s_text->data, s_text->size);
            text_size += s_text->size;
        } else if (s_text && s_text->size > 0 && opts && opts->print_gc_sections && !sec_live[i][st_idx]) {
            printf("zerocc: [gc-sections] discarding section '__TEXT,__text' from '%s'\n", parsed[i].name);
        }

        /* __cstring / rodata */
        const ZeroCCMachoSectParsed *s_ro = zero_cc_macho_find_section(&parsed[i], "__TEXT", "__cstring");
        size_t sr_idx = s_ro ? (size_t)(s_ro - parsed[i].sections) : 0;
        if (s_ro && s_ro->size > 0 && s_ro->data && sec_live[i][sr_idx]) {
            rodata_size = macho_align_up((uint32_t)rodata_size, 8);
            obj_rodata_off[i] = rodata_size;
            while (rodata_size + s_ro->size > rodata_cap) {
                rodata_cap *= 2;
                rodata_buf = (uint8_t *)realloc(rodata_buf, rodata_cap);
            }
            memcpy(rodata_buf + rodata_size, s_ro->data, s_ro->size);
            rodata_size += s_ro->size;
        } else if (s_ro && s_ro->size > 0 && opts && opts->print_gc_sections && !sec_live[i][sr_idx]) {
            printf("zerocc: [gc-sections] discarding section '__TEXT,__cstring' from '%s'\n", parsed[i].name);
        }

        /* __data */
        const ZeroCCMachoSectParsed *s_data = zero_cc_macho_find_section(&parsed[i], "__DATA", "__data");
        size_t sd_idx = s_data ? (size_t)(s_data - parsed[i].sections) : 0;
        if (s_data && s_data->size > 0 && s_data->data && sec_live[i][sd_idx]) {
            data_size = macho_align_up((uint32_t)data_size, 8);
            obj_data_off[i] = data_size;
            while (data_size + s_data->size > data_cap) {
                data_cap *= 2;
                data_buf = (uint8_t *)realloc(data_buf, data_cap);
            }
            memcpy(data_buf + data_size, s_data->data, s_data->size);
            data_size += s_data->size;
        } else if (s_data && s_data->size > 0 && opts && opts->print_gc_sections && !sec_live[i][sd_idx]) {
            printf("zerocc: [gc-sections] discarding section '__DATA,__data' from '%s'\n", parsed[i].name);
        }

        /* __bss */
        const ZeroCCMachoSectParsed *s_bss = zero_cc_macho_find_section(&parsed[i], "__DATA", "__bss");
        size_t sb_idx = s_bss ? (size_t)(s_bss - parsed[i].sections) : 0;
        if (s_bss && s_bss->size > 0 && sec_live[i][sb_idx]) {
            bss_size = macho_align_up((uint32_t)bss_size, 8);
            obj_bss_off[i] = bss_size;
            bss_size += s_bss->size;
        } else if (s_bss && s_bss->size > 0 && opts && opts->print_gc_sections && !sec_live[i][sb_idx]) {
            printf("zerocc: [gc-sections] discarding section '__DATA,__bss' from '%s'\n", parsed[i].name);
        }
    }

    /* 2. Collect defined global symbols */
    typedef struct {
        char name[128];
        int sect_kind; /* 1=TEXT, 2=RODATA, 3=DATA, 4=BSS */
        uint64_t offset;
    } GlobalMachoSym;

    GlobalMachoSym gsyms[1024];
    size_t ngsyms = 0;

    for (size_t i = 0; i < obj_count; i++) {
        for (size_t s = 0; s < parsed[i].symbol_count; s++) {
            const ZeroCCMachoSymParsed *sym = &parsed[i].symbols[s];
            if (sym->is_extern && (sym->type & ZERO_CC_N_SECT) &&
                sym->sect > 0 && sym->sect <= parsed[i].section_count) {
                if (!sec_live[i][sym->sect - 1]) continue;
                const ZeroCCMachoSectParsed *sec = &parsed[i].sections[sym->sect - 1];
                int kind = 0;
                uint64_t base = 0;
                if (strcmp(sec->sectname, "__text") == 0) {
                    kind = 1; base = obj_text_off[i];
                } else if (strcmp(sec->sectname, "__cstring") == 0) {
                    kind = 2; base = obj_rodata_off[i];
                } else if (strcmp(sec->sectname, "__data") == 0) {
                    kind = 3; base = obj_data_off[i];
                } else if (strcmp(sec->sectname, "__bss") == 0) {
                    kind = 4; base = obj_bss_off[i];
                }
                if (kind > 0 && ngsyms < 1024) {
                    snprintf(gsyms[ngsyms].name, sizeof(gsyms[ngsyms].name), "%s", sym->name);
                    gsyms[ngsyms].sect_kind = kind;
                    gsyms[ngsyms].offset = base + sym->value;
                    ngsyms++;
                }
            }
        }
    }

    /* 3. Locate entry point (_main) */
    uint32_t entry_offset = 0;
    for (size_t s = 0; s < ngsyms; s++) {
        if (strcmp(gsyms[s].name, "_main") == 0 || strcmp(gsyms[s].name, "main") == 0) {
            entry_offset = (uint32_t)gsyms[s].offset;
            break;
        }
    }

    /* 3b. Collect stubs (unresolved branch targets), GOT slots
     * (GOT_LOAD/GOT relocations), and undefined imports. Defined
     * cross-object targets resolve through gsyms; the rest bind. */
    MachoImport *stubs = NULL; uint32_t nstubs = 0, stub_cap = 0;
    MachoGotSlot *got = NULL; uint32_t ngot = 0, got_cap = 0;
    MachoImport *imports = NULL; uint32_t nimports = 0, imp_cap = 0;
    MachoBindEntry *binds = NULL; uint32_t nbinds = 0, bind_cap = 0;
    uint64_t *rebases = NULL; uint32_t nrebases = 0, reb_cap = 0;
    char (*name_pool)[128] = NULL; uint32_t npool = 0, pool_cap = 0;
    bool arm64 = target_cpu == ZERO_CC_CPU_TYPE_ARM64;

#define LINK_PUSH(arr, n, cap, item) do { \
        if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 32; \
            (arr) = realloc((arr), (cap) * sizeof(*(arr))); } \
        (arr)[(n)++] = (item); } while (0)
    /* Intern an unmangled copy of a mangled object symbol name. */
#define LINK_NAME(mangled) \
    (mangled)[0] == '_' ? (mangled) + 1 : (mangled)

    for (size_t i = 0; i < obj_count; i++) {
        for (size_t s = 0; s < parsed[i].section_count; s++) {
            if (!sec_live[i][s]) continue;
            const ZeroCCMachoSectParsed *sec = &parsed[i].sections[s];
            bool is_text = strcmp(sec->sectname, "__text") == 0;
            bool is_data = strcmp(sec->sectname, "__data") == 0;
            if (!is_text && !is_data) continue;
            for (size_t r = 0; r < sec->reloc_count; r++) {
                const ZeroCCMachoRelocParsed *rel = &sec->relocs[r];
                if (!rel->is_extern || rel->symbolnum >= parsed[i].symbol_count) continue;
                const ZeroCCMachoSymParsed *sym = &parsed[i].symbols[rel->symbolnum];
                const char *mangled = sym->name;
                bool defined = false;
                for (size_t g = 0; g < ngsyms; g++)
                    if (strcmp(gsyms[g].name, mangled) == 0) defined = true;
                bool weak = (sym->desc & ZERO_CC_N_WEAK_REF) != 0;
                bool is_branch = is_text && (arm64 ? rel->type == ZERO_CC_ARM64_RELOC_BRANCH26
                                                   : rel->type == ZERO_CC_X86_64_RELOC_BRANCH);
                bool is_got = is_text && (arm64
                    ? (rel->type == ZERO_CC_ARM64_RELOC_GOT_LOAD_PAGE21 ||
                       rel->type == ZERO_CC_ARM64_RELOC_GOT_LOAD_PAGEOFF12)
                    : (rel->type == ZERO_CC_X86_64_RELOC_GOT_LOAD ||
                       rel->type == ZERO_CC_X86_64_RELOC_GOT));
                /* Intern the unmangled name so lists outlive parsed[]. */
                const char *name = NULL;
                for (uint32_t k = 0; k < npool; k++)
                    if (strcmp(name_pool[k], LINK_NAME(mangled)) == 0) name = name_pool[k];
                if (!name) {
                    if (npool == pool_cap) {
                        pool_cap = pool_cap ? pool_cap * 2 : 32;
                        name_pool = realloc(name_pool, pool_cap * sizeof(*name_pool));
                    }
                    snprintf(name_pool[npool], sizeof(name_pool[npool]), "%s", LINK_NAME(mangled));
                    name = name_pool[npool++];
                }
                if (is_branch && !defined) {
                    bool found = false;
                    for (uint32_t k = 0; k < nstubs; k++)
                        if (strcmp(stubs[k].name, name) == 0) found = true;
                    if (!found) { MachoImport mi = { name, weak };
                                  LINK_PUSH(stubs, nstubs, stub_cap, mi); }
                }
                if (is_got) {
                    bool found = false;
                    for (uint32_t k = 0; k < ngot; k++)
                        if (strcmp(got[k].name, name) == 0) found = true;
                    if (!found) {
                        MachoGotSlot gs; memset(&gs, 0, sizeof(gs));
                        gs.name = name; gs.is_bind = !defined; gs.weak = weak;
                        LINK_PUSH(got, ngot, got_cap, gs);
                    }
                }
                if (!defined) {
                    bool found = false;
                    for (uint32_t k = 0; k < nimports; k++)
                        if (strcmp(imports[k].name, name) == 0) {
                            if (!weak) imports[k].weak = false;
                            found = true;
                        }
                    if (!found) { MachoImport mi = { name, weak };
                                  LINK_PUSH(imports, nimports, imp_cap, mi); }
                }
            }
        }
    }

    MachoImage img; memset(&img, 0, sizeof(img));
    img.is_dylib = is_dylib; img.cpu = target_cpu;
    img.id_name = (opts && opts->dylib_name) ? opts->dylib_name : filename;
    img.text_size = text_size; img.rodata_size = rodata_size;
    img.data_size = data_size; img.bss_size = bss_size;
    img.entry_offset = entry_offset;
    img.stub_count = nstubs; img.got_count = ngot;
    MachoLayout lay;
    macho_layout_compute(&img, &lay);
    uint32_t stub_inst = arm64 ? 12 : 6;

    /* Defined symbol VM address by mangled name; 0 when undefined. */
    /* (gsyms offsets are within the combined section buffers.) */
    for (uint32_t k = 0; k < ngot; k++) {
        if (got[k].is_bind) continue;
        for (size_t g = 0; g < ngsyms; g++) {
            if (strcmp(LINK_NAME(gsyms[g].name), got[k].name) == 0) {
                MachoDefSym d = { gsyms[g].name, gsyms[g].sect_kind, gsyms[g].offset, 0, true };
                got[k].init = macho_def_vmaddr(&lay, &d);
                break;
            }
        }
    }

    /* 5. Apply relocations against the shared layout. */
    for (size_t i = 0; i < obj_count; i++) {
        for (size_t s = 0; s < parsed[i].section_count; s++) {
            if (!sec_live[i][s]) continue;
            const ZeroCCMachoSectParsed *sec = &parsed[i].sections[s];
            bool is_text = strcmp(sec->sectname, "__text") == 0;
            bool is_data = strcmp(sec->sectname, "__data") == 0;
            if (!is_text && !is_data) continue;
            for (size_t r = 0; r < sec->reloc_count; r++) {
                const ZeroCCMachoRelocParsed *rel = &sec->relocs[r];
                uint64_t target_vm = 0;
                const char *name = NULL;
                bool weak = false;
                if (rel->is_extern) {
                    if (rel->symbolnum >= parsed[i].symbol_count) continue;
                    const ZeroCCMachoSymParsed *sym = &parsed[i].symbols[rel->symbolnum];
                    name = LINK_NAME(sym->name);
                    weak = (sym->desc & ZERO_CC_N_WEAK_REF) != 0;
                    for (size_t g = 0; g < ngsyms; g++) {
                        if (strcmp(gsyms[g].name, sym->name) == 0) {
                            MachoDefSym d = { gsyms[g].name, gsyms[g].sect_kind,
                                              gsyms[g].offset, 0, true };
                            target_vm = macho_def_vmaddr(&lay, &d);
                            break;
                        }
                    }
                } else if (rel->symbolnum > 0 && rel->symbolnum <= parsed[i].section_count) {
                    const ZeroCCMachoSectParsed *ts = &parsed[i].sections[rel->symbolnum - 1];
                    if (strcmp(ts->sectname, "__text") == 0)
                        target_vm = lay.text_vmaddr + lay.text_sec_off + obj_text_off[i];
                    else if (strcmp(ts->sectname, "__cstring") == 0)
                        target_vm = lay.text_vmaddr + lay.rodata_off + obj_rodata_off[i];
                    else if (strcmp(ts->sectname, "__data") == 0)
                        target_vm = lay.data_vmaddr + lay.data_seg_off + obj_data_off[i];
                    else if (strcmp(ts->sectname, "__bss") == 0)
                        target_vm = lay.data_vmaddr + lay.bss_seg_off + obj_bss_off[i];
                }
                if (is_data) {
                    /* 8-byte pointer initializer (X86_64/ARM64_RELOC_UNSIGNED). */
                    size_t off = obj_data_off[i] + (size_t)rel->address;
                    if (off + 8 > data_size) continue;
                    int64_t addend = 0;
                    memcpy(&addend, data_buf + off, 8);
                    if (target_vm) {
                        uint64_t v = target_vm + (uint64_t)addend;
                        memcpy(data_buf + off, &v, 8);
                        uint64_t seg_off = lay.data_seg_off + off;
                        LINK_PUSH(rebases, nrebases, reb_cap, seg_off);
                    } else if (name) {
                        MachoBindEntry be = { lay.data_seg_off + off, NULL, addend, weak };
                        for (uint32_t k = 0; k < npool; k++)
                            if (strcmp(name_pool[k], name) == 0) be.name = name_pool[k];
                        if (be.name) LINK_PUSH(binds, nbinds, bind_cap, be);
                        uint64_t zero = 0;
                        memcpy(data_buf + off, &zero, 8);
                    }
                    continue;
                }
                /* Text relocations. */
                size_t off = obj_text_off[i] + (size_t)rel->address;
                if (off + 4 > text_size) continue;
                uint64_t insn_vm = lay.text_vmaddr + lay.text_sec_off + off;
                bool is_branch = arm64 ? rel->type == ZERO_CC_ARM64_RELOC_BRANCH26
                                       : rel->type == ZERO_CC_X86_64_RELOC_BRANCH;
                bool is_got = arm64
                    ? (rel->type == ZERO_CC_ARM64_RELOC_GOT_LOAD_PAGE21 ||
                       rel->type == ZERO_CC_ARM64_RELOC_GOT_LOAD_PAGEOFF12)
                    : (rel->type == ZERO_CC_X86_64_RELOC_GOT_LOAD ||
                       rel->type == ZERO_CC_X86_64_RELOC_GOT);
                if (is_branch) {
                    uint64_t dest = target_vm;
                    if (!dest && name) {
                        for (uint32_t k = 0; k < nstubs; k++)
                            if (strcmp(stubs[k].name, name) == 0)
                                dest = lay.text_vmaddr + lay.stubs_off + k * stub_inst;
                    }
                    if (!dest) continue;
                    if (arm64) {
                        int64_t delta = (int64_t)dest - (int64_t)insn_vm;
                        uint32_t insn; memcpy(&insn, text_buf + off, 4);
                        insn = (insn & 0xFC000000U) | (uint32_t)((delta >> 2) & 0x03FFFFFF);
                        memcpy(text_buf + off, &insn, 4);
                    } else {
                        int32_t existing; memcpy(&existing, text_buf + off, 4);
                        int32_t disp = (int32_t)(dest - (insn_vm + 4)) + existing;
                        memcpy(text_buf + off, &disp, 4);
                    }
                } else if (is_got) {
                    uint64_t slot = 0;
                    if (name) {
                        for (uint32_t k = 0; k < ngot; k++)
                            if (strcmp(got[k].name, name) == 0)
                                slot = lay.data_vmaddr + lay.got_seg_off + k * 8;
                    }
                    if (!slot) continue;
                    if (arm64) {
                        /* PAGE21 reloc addresses the adrp; PAGEOFF12 the ldr. */
                        size_t pair_off = rel->type == ZERO_CC_ARM64_RELOC_GOT_LOAD_PAGE21
                                          ? off + 4 : off;
                        macho_patch_arm64_pair(text_buf, pair_off,
                            lay.text_vmaddr + lay.text_sec_off + pair_off, slot, true);
                    } else {
                        int32_t existing; memcpy(&existing, text_buf + off, 4);
                        int32_t disp = (int32_t)(slot - (insn_vm + 4)) + existing;
                        memcpy(text_buf + off, &disp, 4);
                    }
                } else if (arm64 && (rel->type == ZERO_CC_ARM64_RELOC_PAGE21 ||
                                     rel->type == ZERO_CC_ARM64_RELOC_PAGEOFF12)) {
                    if (!target_vm) continue;
                    int64_t addend = 0;
                    size_t pair_off = rel->type == ZERO_CC_ARM64_RELOC_PAGE21 ? off + 4 : off;
                    macho_patch_arm64_pair(text_buf, pair_off,
                        lay.text_vmaddr + lay.text_sec_off + pair_off,
                        target_vm + (uint64_t)addend, false);
                } else if (!arm64 && rel->type == ZERO_CC_X86_64_RELOC_UNSIGNED) {
                    if (off + 8 > text_size || !target_vm) continue;
                    uint64_t existing; memcpy(&existing, text_buf + off, 8);
                    uint64_t v = target_vm + existing;
                    memcpy(text_buf + off, &v, 8);
                } else if (!arm64) {
                    /* SIGNED / SIGNED_1/2/4: RIP-relative disp32. */
                    if (!target_vm) continue;
                    int32_t existing; memcpy(&existing, text_buf + off, 4);
                    int32_t disp = (int32_t)(target_vm - (insn_vm + 4)) + existing;
                    memcpy(text_buf + off, &disp, 4);
                }
            }
        }
    }

    /* 6. Emit through the shared image writer. */
    MachoDefSym *defs = calloc(ngsyms ? ngsyms : 1, sizeof(MachoDefSym));
    for (size_t g = 0; g < ngsyms; g++) {
        defs[g].name = LINK_NAME(gsyms[g].name);
        defs[g].kind = gsyms[g].sect_kind;
        defs[g].off = gsyms[g].offset;
        defs[g].ext = true;
    }
    img.text = text_buf; img.rodata = rodata_buf; img.data = data_buf;
    img.stubs = stubs; img.got = got;
    img.defs = defs; img.def_count = (uint32_t)ngsyms;
    img.imports = imports; img.import_count = nimports;
    img.rebase_offs = rebases; img.rebase_count = nrebases;
    img.binds = binds; img.bind_count = nbinds;
    bool ok = macho_write_image(filename, &img);
    free(defs); free(stubs); free(got); free(imports);
    free(binds); free(rebases); free(name_pool);
#undef LINK_PUSH
#undef LINK_NAME

    /* Cleanup */
    for (size_t i = 0; i < obj_count; i++) {
        free(sec_live[i]);
    }
    free(sec_live);
    free(text_buf);
    free(rodata_buf);
    free(data_buf);
    free(obj_text_off);
    free(obj_rodata_off);
    free(obj_data_off);
    free(obj_bss_off);
    for (size_t i = 0; i < obj_count; i++) {
        zero_cc_macho_parsed_object_free(&parsed[i]);
    }
    free(parsed);

    return ok;
}

static inline uint32_t macho_to_be32_val(uint32_t x) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return x;
#else
    return __builtin_bswap32(x);
#endif
}

bool zero_cc_macho_write_fat(const char *output_filename,
                             const char **slice_filenames,
                             size_t slice_count)
{
    if (!output_filename || !slice_filenames || slice_count == 0) return false;

    typedef struct {
        uint8_t *data;
        size_t size;
        uint32_t cputype;
        uint32_t cpusubtype;
        uint32_t align;
    } FatSlice;

    FatSlice *slices = (FatSlice *)calloc(slice_count, sizeof(FatSlice));
    if (!slices) return false;

    for (size_t i = 0; i < slice_count; i++) {
        FILE *f = fopen(slice_filenames[i], "rb");
        if (!f) {
            for (size_t j = 0; j < i; j++) free(slices[j].data);
            free(slices);
            return false;
        }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz < (long)sizeof(ZeroCCMachHeader64)) {
            fclose(f);
            for (size_t j = 0; j < i; j++) free(slices[j].data);
            free(slices);
            return false;
        }
        slices[i].data = (uint8_t *)malloc((size_t)sz);
        if (!slices[i].data) {
            fclose(f);
            for (size_t j = 0; j < i; j++) free(slices[j].data);
            free(slices);
            return false;
        }
        if (fread(slices[i].data, 1, (size_t)sz, f) != (size_t)sz) {
            fclose(f);
            for (size_t j = 0; j <= i; j++) free(slices[j].data);
            free(slices);
            return false;
        }
        fclose(f);
        slices[i].size = (size_t)sz;

        const ZeroCCMachHeader64 *hdr = (const ZeroCCMachHeader64 *)slices[i].data;
        if (hdr->magic != ZERO_CC_MH_MAGIC_64 && hdr->magic != ZERO_CC_MH_CIGAM_64) {
            for (size_t j = 0; j <= i; j++) free(slices[j].data);
            free(slices);
            return false;
        }
        slices[i].cputype = hdr->cputype;
        slices[i].cpusubtype = hdr->cpusubtype;
        slices[i].align = (hdr->cputype == ZERO_CC_CPU_TYPE_ARM64) ? 14 : 12;
    }

    FILE *out = fopen(output_filename, "wb");
    if (!out) {
        for (size_t i = 0; i < slice_count; i++) free(slices[i].data);
        free(slices);
        return false;
    }

    uint32_t header_size = (uint32_t)(sizeof(ZeroCCFatHeader) + slice_count * sizeof(ZeroCCFatArch));
    uint32_t current_offset = header_size;

    ZeroCCFatArch *archs = (ZeroCCFatArch *)calloc(slice_count, sizeof(ZeroCCFatArch));
    if (!archs) {
        fclose(out);
        for (size_t i = 0; i < slice_count; i++) free(slices[i].data);
        free(slices);
        return false;
    }

    for (size_t i = 0; i < slice_count; i++) {
        uint32_t align_bytes = (1U << slices[i].align);
        current_offset = (current_offset + align_bytes - 1) & ~(align_bytes - 1);
        archs[i].cputype = macho_to_be32_val(slices[i].cputype);
        archs[i].cpusubtype = macho_to_be32_val(slices[i].cpusubtype);
        archs[i].offset = macho_to_be32_val(current_offset);
        archs[i].size = macho_to_be32_val((uint32_t)slices[i].size);
        archs[i].align = macho_to_be32_val(slices[i].align);
        current_offset += (uint32_t)slices[i].size;
    }

    ZeroCCFatHeader fat_hdr;
    fat_hdr.magic = macho_to_be32_val(ZERO_CC_FAT_MAGIC);
    fat_hdr.nfat_arch = macho_to_be32_val((uint32_t)slice_count);

    fwrite(&fat_hdr, sizeof(fat_hdr), 1, out);
    fwrite(archs, sizeof(ZeroCCFatArch), slice_count, out);

    uint32_t written = header_size;
    for (size_t i = 0; i < slice_count; i++) {
        uint32_t target_off = macho_to_be32_val(archs[i].offset);
        while (written < target_off) {
            fputc(0, out);
            written++;
        }
        fwrite(slices[i].data, 1, slices[i].size, out);
        written += (uint32_t)slices[i].size;
    }

    fclose(out);
    free(archs);
    for (size_t i = 0; i < slice_count; i++) free(slices[i].data);
    free(slices);
    return true;
}
