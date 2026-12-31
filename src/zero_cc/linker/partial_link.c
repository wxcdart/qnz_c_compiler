/* Combine ordinary x86-64 ET_REL objects without resolving addresses. */
#include "zero_cc/linker/partial_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/linker/elf_reader.h"
#include "zero_cc/jit/elf_writer.h"

/* Keep the result readable by the own linker's ordinary ET_REL reader. */
#define PARTIAL_INPUT_LIMIT 512
#define PARTIAL_GLOBAL_BUCKETS (2 * ZC_ELF_MAX_SYMBOLS)
#define PARTIAL_SECTION_LIMIT (UINT64_C(1) << 30)
#define PARTIAL_ALIGNMENT_LIMIT (UINT64_C(1) << 20)
#define PARTIAL_PROPERTY_LIMIT 128

enum {
    PARTIAL_EI_VERSION = 6,
    PARTIAL_EI_OSABI = 7,
    PARTIAL_EI_ABIVERSION = 8,
    PARTIAL_SHN_UNDEF = 0,
    PARTIAL_SHN_ABS = 0xfff1,
    PARTIAL_SHN_COMMON = 0xfff2,
};

typedef struct {
    uint16_t index;
    uint64_t base;
} PartialSection;

typedef struct {
    uint32_t type;
    uint32_t value;
} PartialProperty;

typedef struct {
    ZcElfObj obj;
    PartialSection secs[ZC_ELF_MAX_SECTIONS];
    uint16_t *syms;
    PartialProperty properties[PARTIAL_PROPERTY_LIMIT];
    unsigned property_count;
    uint16_t property_section;
} PartialInput;

typedef struct {
    const char *name;
    uint16_t index;
} PartialGlobal;

typedef struct {
    ElfWriterCtx writer;
    PartialGlobal globals[PARTIAL_GLOBAL_BUCKETS];
    uint16_t section_symbols[ZC_ELF_MAX_SECTIONS];
    unsigned relocs_per_section[ZC_ELF_MAX_SECTIONS];
    uint64_t section_bytes;
    PartialProperty properties[PARTIAL_PROPERTY_LIMIT];
    unsigned property_count;
    unsigned property_inputs;
} PartialLink;

static bool partial_error(const char *path, const char *reason, const char *detail) {
    fprintf(stderr, "zerocc: -r: %s: %s%s%s\n", path, reason, detail ? ": " : "", detail ? detail : "");
    return false;
}

static bool partial_sized_section(ElfWriterSection *dst, size_t size) {
    if (dst->type == ELF_SHT_NOBITS || size <= dst->capacity) return true;
    size_t capacity = dst->capacity;
    while (capacity < size) capacity *= 2;
    uint8_t *data = realloc(dst->data, capacity);
    if (!data) return false;
    dst->data = data;
    dst->capacity = capacity;
    return true;
}

/* An ordinary object's .eh_frame is a sequence of CIE/FDE records.
 * A terminator is not safe to leave ahead of a later object's records. */
static bool partial_frame_records(const uint8_t *bytes, size_t size) {
    while (size) {
        uint32_t length;
        if (size < sizeof(length)) return false;
        memcpy(&length, bytes, sizeof(length));
        if (!length || length == UINT32_MAX || length > size - sizeof(length)) return false;
        size_t record = sizeof(length) + length;
        bytes += record;
        size -= record;
    }
    return true;
}

/* GNU property notes (.note.gnu.property) merge the way GNU ld -r does,
 * verified against it: AND properties (x86 FEATURE_1: IBT/SHSTK) and
 * USED properties (x86 FEATURE_2/ISA_1) survive only when every input
 * carries them -- a missing note drops the claim, so the output never
 * asserts a feature some input was not built for. AND values intersect,
 * USED values union. NEEDED properties union and survive inputs that
 * lack them. Zero values are dropped. Any other property type is
 * rejected rather than silently stripped or copied. */
enum {
    PARTIAL_PROPERTY_AND,
    PARTIAL_PROPERTY_USED,
    PARTIAL_PROPERTY_NEEDED,
    PARTIAL_PROPERTY_UNSUPPORTED,
};

static int partial_property_class(uint32_t type) {
    if (type == 0xc0000002u || (type >= 0xb0000000u && type <= 0xb0007fffu))
        return PARTIAL_PROPERTY_AND;
    if (type == 0xc0010001u || type == 0xc0010002u) return PARTIAL_PROPERTY_USED;
    if (type == 0xc0008001u || type == 0xc0008002u ||
        (type >= 0xb0008000u && type <= 0xb000ffffu))
        return PARTIAL_PROPERTY_NEEDED;
    return PARTIAL_PROPERTY_UNSUPPORTED;
}

static uint32_t partial_property_combine(int class, uint32_t left, uint32_t right) {
    return class == PARTIAL_PROPERTY_AND ? left & right : left | right;
}

static PartialProperty *partial_property_find(PartialProperty *props, unsigned count, uint32_t type) {
    for (unsigned i = 0; i < count; i++)
        if (props[i].type == type) return &props[i];
    return NULL;
}

static uint32_t partial_read_u32(const uint8_t *bytes) {
    uint32_t value;
    memcpy(&value, bytes, sizeof(value));
    return value;
}

static bool partial_parse_property(PartialInput *in, uint16_t si) {
    const ZcSection *src = &in->obj.secs[si];
    const char *path = in->obj.path;
    if (in->property_section)
        return partial_error(path, "duplicate GNU property section", src->name);
    if (src->type != ELF_SHT_NOTE || src->flags != ELF_SHF_ALLOC || src->entsize ||
        src->addr || src->link || src->info ||
        (src->addralign != 4 && src->addralign != 8) ||
        src->offset > in->obj.size || src->size > in->obj.size - src->offset)
        return partial_error(path, "unsupported GNU property section", src->name);
    in->property_section = si;
    const uint8_t *bytes = in->obj.data + src->offset;
    uint64_t at = 0;
    while (at < src->size) {
        if (src->size - at < 16 || partial_read_u32(bytes + at) != 4 ||
            partial_read_u32(bytes + at + 8) != 5 || memcmp(bytes + at + 12, "GNU\0", 4))
            return partial_error(path, "malformed GNU property note", src->name);
        uint32_t descsz = partial_read_u32(bytes + at + 4);
        if (!descsz || descsz % 16 || descsz > src->size - at - 16)
            return partial_error(path, "malformed GNU property note", src->name);
        for (uint32_t off = 0; off < descsz; off += 16) {
            const uint8_t *prop = bytes + at + 16 + off;
            uint32_t type = partial_read_u32(prop);
            int class = partial_property_class(type);
            if (class == PARTIAL_PROPERTY_UNSUPPORTED)
                return partial_error(path, "unsupported GNU property type", src->name);
            if (partial_read_u32(prop + 4) != 4 || partial_read_u32(prop + 12))
                return partial_error(path, "malformed GNU property value", src->name);
            uint32_t value = partial_read_u32(prop + 8);
            PartialProperty *old = partial_property_find(in->properties, in->property_count, type);
            if (old) {
                old->value = partial_property_combine(class, old->value, value);
            } else if (in->property_count >= PARTIAL_PROPERTY_LIMIT) {
                return partial_error(path, "too many GNU properties", src->name);
            } else {
                in->properties[in->property_count++] = (PartialProperty){type, value};
            }
        }
        at += 16 + descsz;
    }
    return true;
}

static bool partial_merge_properties(PartialLink *link, PartialInput *in) {
    for (unsigned i = 0; i < link->property_count; i++) {
        PartialProperty *merged = &link->properties[i];
        int class = partial_property_class(merged->type);
        PartialProperty *own = partial_property_find(in->properties, in->property_count, merged->type);
        if (own)
            merged->value = partial_property_combine(class, merged->value, own->value);
        else if (class != PARTIAL_PROPERTY_NEEDED)
            merged->value = 0;
    }
    for (unsigned i = 0; i < in->property_count; i++) {
        uint32_t type = in->properties[i].type;
        if (partial_property_find(link->properties, link->property_count, type)) continue;
        /* An AND/USED property an earlier input lacked is already lost. */
        if (link->property_inputs &&
            partial_property_class(type) != PARTIAL_PROPERTY_NEEDED)
            continue;
        if (link->property_count >= PARTIAL_PROPERTY_LIMIT)
            return partial_error(in->obj.path, "too many GNU properties", ".note.gnu.property");
        link->properties[link->property_count++] = in->properties[i];
    }
    link->property_inputs++;
    return true;
}

/* Emit the merged note once every input is known; inputs whose property
 * section was merged away keep no output section for it. */
static bool partial_finish_properties(PartialLink *link, PartialInput *inputs, size_t count) {
    PartialProperty surviving[PARTIAL_PROPERTY_LIMIT];
    unsigned n = 0;
    for (unsigned i = 0; i < link->property_count; i++)
        if (link->properties[i].value) surviving[n++] = link->properties[i];
    if (!n) return true;
    for (unsigned i = 1; i < n; i++) {
        PartialProperty prop = surviving[i];
        unsigned j = i;
        while (j && surviving[j - 1].type > prop.type) {
            surviving[j] = surviving[j - 1];
            j--;
        }
        surviving[j] = prop;
    }
    uint8_t note[16 + 16 * PARTIAL_PROPERTY_LIMIT];
    uint32_t header[3] = {4, 16 * n, 5};
    memcpy(note, header, sizeof(header));
    memcpy(note + 12, "GNU\0", 4);
    for (unsigned i = 0; i < n; i++) {
        uint32_t record[4] = {surviving[i].type, 4, surviving[i].value, 0};
        memcpy(note + 16 + 16 * i, record, sizeof(record));
    }
    ElfWriterCtx *w = &link->writer;
    if (w->section_count >= ZC_ELF_MAX_SECTIONS - 5)
        return partial_error(".note.gnu.property", "too many output sections", NULL);
    if (!elf_writer_add_section(w, ".note.gnu.property", note, 16 + 16 * n,
                                ELF_SHT_NOTE, ELF_SHF_ALLOC, 8))
        return partial_error(".note.gnu.property", "cannot create output section", w->error_msg);
    uint16_t index = (uint16_t)w->section_count;
    link->section_bytes += 16 + 16 * n;
    for (size_t i = 0; i < count; i++)
        if (inputs[i].property_section)
            inputs[i].secs[inputs[i].property_section] = (PartialSection){index, 0};
    return true;
}

static bool partial_append_section(PartialLink *link, PartialInput *in, uint16_t si) {
    const ZcSection *src = &in->obj.secs[si];
    const char *name = src->name;
    const char *path = in->obj.path;
    const uint64_t align = src->addralign;
    const bool comment = strcmp(name, ".comment") == 0;
    const bool init_array =
        (src->type == ELF_SHT_INIT_ARRAY &&
         (strcmp(name, ".init_array") == 0 || strncmp(name, ".init_array.", 12) == 0)) ||
        (src->type == ELF_SHT_FINI_ARRAY &&
         (strcmp(name, ".fini_array") == 0 || strncmp(name, ".fini_array.", 12) == 0));
    if (src->type != ELF_SHT_PROGBITS && src->type != ELF_SHT_NOBITS && !init_array)
        return partial_error(path, "unsupported section type", name);
    if (!*name || strlen(name) >= sizeof(link->writer.sections[0].name) ||
        !strncmp(name, ".gnu.", 5) || !strncmp(name, ".zc.", 4) ||
        !strncmp(name, ".zdebug", 7) || !strncmp(name, ".rela", 5) ||
        !strcmp(name, ".symtab") || !strcmp(name, ".strtab") || !strcmp(name, ".shstrtab"))
        return partial_error(path, "unsupported section name", name);
    if (src->addr || src->link || src->info || align > PARTIAL_ALIGNMENT_LIMIT ||
        (align & (align - 1)))
        return partial_error(path, "unsupported section metadata", name);
    if (comment) {
        if (src->type != ELF_SHT_PROGBITS || src->flags != (ELF_SHF_MERGE | ELF_SHF_STRINGS) ||
            src->entsize != 1 || align != 1 ||
            (src->size && in->obj.data[src->offset + src->size - 1] != 0))
            return partial_error(path, "unsupported string section", name);
    } else if (init_array) {
        if (src->flags != (ELF_SHF_WRITE | ELF_SHF_ALLOC) ||
            src->entsize != 8 || align != 8 || src->size % 8)
            return partial_error(path, "unsupported startup array metadata", name);
    } else if (src->entsize || (src->flags & ~(uint64_t)(ELF_SHF_WRITE | ELF_SHF_ALLOC | ELF_SHF_EXECINSTR))) {
        return partial_error(path, "unsupported section flags or entry size", name);
    }
    ElfWriterCtx *w = &link->writer;
    uint16_t index = elf_writer_section_index(w, name);
    if (!index) {
        uint8_t empty = 0;
        if (w->section_count >= ZC_ELF_MAX_SECTIONS - 5)
            return partial_error(path, "too many output sections", NULL);
        if (!elf_writer_add_section(w, name, &empty, 0, src->type, src->flags, align))
            return partial_error(path, "cannot create output section", w->error_msg);
        index = (uint16_t)w->section_count;
        w->sections[index - 1].entsize = src->entsize;
    }
    ElfWriterSection *dst = &w->sections[index - 1];
    if (dst->type != (ElfSectionType)src->type || dst->flags != src->flags || dst->entsize != src->entsize)
        return partial_error(path, "incompatible contributions for section", name);
    uint64_t base = (dst->size + align - 1) & ~(align - 1);
    if (base > PARTIAL_SECTION_LIMIT || src->size > PARTIAL_SECTION_LIMIT - base)
        return partial_error(path, "output section exceeds supported size", name);
    /* Zero padding could terminate the previous DWARF unwind sequence. */
    if (!strcmp(name, ".eh_frame") &&
        (src->type != ELF_SHT_PROGBITS || base != dst->size ||
         !partial_frame_records(in->obj.data + src->offset, (size_t)src->size)))
        return partial_error(path, "unsupported .eh_frame contribution", name);
    size_t end = (size_t)(base + src->size);
    if (src->type != ELF_SHT_NOBITS) {
        link->section_bytes += end - dst->size;
        if (link->section_bytes > PARTIAL_SECTION_LIMIT)
            return partial_error(path, "output file exceeds supported size", name);
    }
    if (!partial_sized_section(dst, end)) return partial_error(path, "out of memory", name);
    if (src->type != ELF_SHT_NOBITS) {
        memset(dst->data + dst->size, 0, (size_t)base - dst->size);
        if (src->size) memcpy(dst->data + base, in->obj.data + src->offset, (size_t)src->size);
    }
    dst->size = end;
    if (dst->align < align) dst->align = align;
    in->secs[si] = (PartialSection){index, base};
    return true;
}

static bool partial_map_sections(PartialLink *link, PartialInput *in) {
    ZcElfObj *o = &in->obj;
    const ZcSection *tab = zc_elf_symtab(o);
    if (o->is_32 || o->machine != ELF_MACHINE_X86_64)
        return partial_error(o->path, "expected a little-endian x86-64 ELF64 object", NULL);
    const Elf64Header *eh = (const Elf64Header *)o->data;
    if (eh->e_version != ELF_VERSION_CURRENT || eh->e_ident[PARTIAL_EI_VERSION] != ELF_VERSION_CURRENT ||
        eh->e_ehsize != sizeof(*eh) || eh->e_entry || eh->e_phoff || eh->e_phnum || eh->e_flags ||
        eh->e_ident[PARTIAL_EI_ABIVERSION] || (eh->e_ident[PARTIAL_EI_OSABI] != ELF_OSABI_NONE &&
                                     eh->e_ident[PARTIAL_EI_OSABI] != ELF_OSABI_LINUX))
        return partial_error(o->path, "unsupported ELF header metadata", NULL);
    if (!o->shstrndx || o->secs[o->shstrndx].type != ELF_SHT_STRTAB || o->secs[0].type != ELF_SHT_NULL)
        return partial_error(o->path, "invalid section string table or null section", NULL);
    if (!tab || tab->type != ELF_SHT_SYMTAB || !tab->sym_count || tab->link == o->shstrndx ||
        tab->entsize != sizeof(Elf64Sym) || !tab->info || tab->info > tab->sym_count)
        return partial_error(o->path, "expected one ordinary .symtab", NULL);
    bool stack_seen = false;
    for (uint16_t i = 1; i < o->shnum; i++) {
        const ZcSection *s = &o->secs[i];
        if (i == o->shstrndx || i == tab->link || i == o->sec_symtab || s->type == ELF_SHT_RELA) continue;
        if (!strcmp(s->name, ".note.GNU-stack")) {
            if (stack_seen || s->type != ELF_SHT_PROGBITS || s->size || s->entsize || s->addr ||
                s->link || s->info || (s->flags & ~(uint64_t)ELF_SHF_EXECINSTR))
                return partial_error(o->path, "unsupported GNU stack marker", s->name);
            stack_seen = true;
            if (s->flags & ELF_SHF_EXECINSTR) link->writer.executable_stack = true;
        } else if (!strcmp(s->name, ".note.gnu.property")) {
            if (!partial_parse_property(in, i)) return false;
        } else if (!partial_append_section(link, in, i)) {
            return false;
        }
    }
    /* GNU's x86-64 input convention treats a missing marker as executable. */
    if (!stack_seen) link->writer.executable_stack = true;
    return partial_merge_properties(link, in);
}

static PartialGlobal *partial_global(PartialLink *link, const char *name) {
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) h = (h ^ *p) * 16777619u;
    for (size_t i = h % PARTIAL_GLOBAL_BUCKETS;; i = (i + 1) % PARTIAL_GLOBAL_BUCKETS) {
        PartialGlobal *global = &link->globals[i];
        if (!global->name || !strcmp(global->name, name)) return global;
    }
}

static int partial_priority(int bind, uint16_t section) {
    return (section != PARTIAL_SHN_UNDEF ? 2 : 0) + (bind == ELF_STB_GLOBAL);
}

static unsigned partial_visibility(unsigned left, unsigned right) {
    if (left == ELF_STV_INTERNAL || right == ELF_STV_INTERNAL) return ELF_STV_INTERNAL;
    if (left == ELF_STV_HIDDEN || right == ELF_STV_HIDDEN) return ELF_STV_HIDDEN;
    if (left == ELF_STV_PROTECTED || right == ELF_STV_PROTECTED) return ELF_STV_PROTECTED;
    return ELF_STV_DEFAULT;
}

static bool partial_merge_symbol(PartialLink *link, PartialInput *in, size_t j, const ZcSymbol *s) {
    const char *path = in->obj.path;
    uint16_t idx = s->shndx;
    uint64_t value = s->value;
    uint16_t *section_symbol = NULL;
    if (idx == PARTIAL_SHN_COMMON) return partial_error(path, "COMMON symbol is unsupported; compile with -fno-common", s->name);
    if (s->bind > ELF_STB_WEAK || s->type > ELF_STT_FILE || s->other > ELF_STV_PROTECTED ||
        (s->bind != ELF_STB_LOCAL && !*s->name) || (idx == PARTIAL_SHN_UNDEF && (s->bind == ELF_STB_LOCAL || value)))
        return partial_error(path, "unsupported symbol metadata", s->name);
    if (idx != PARTIAL_SHN_ABS && idx != PARTIAL_SHN_UNDEF) {
        /* A toolchain can emit an otherwise unused local symbol for the
         * input's GNU stack marker. It has no meaningful address. */
        if (idx < in->obj.shnum && !strcmp(in->obj.secs[idx].name, ".note.GNU-stack") &&
            s->bind == ELF_STB_LOCAL && s->type == ELF_STT_SECTION && !s->size && !value)
            return true;
        /* Same for a GNU property section merged away entirely. */
        if (idx == in->property_section && !in->secs[idx].index &&
            s->bind == ELF_STB_LOCAL && s->type == ELF_STT_SECTION && !s->size && !value)
            return true;
        if (idx >= in->obj.shnum || !in->secs[idx].index || value > in->obj.secs[idx].size)
            return partial_error(path, "symbol references an invalid section or offset", s->name);
        if (s->type == ELF_STT_SECTION) {
            if (s->bind != ELF_STB_LOCAL || s->other || s->size || value)
                return partial_error(path, "unsupported section symbol", s->name);
            section_symbol = &link->section_symbols[in->secs[idx].index];
        } else {
            value += in->secs[idx].base;
        }
        idx = in->secs[idx].index;
    } else if (s->type == ELF_STT_SECTION) {
        return partial_error(path, "section symbol has no section", s->name);
    }
    PartialGlobal *global = s->bind == ELF_STB_LOCAL ? NULL : partial_global(link, s->name);
    if (section_symbol && *section_symbol) {
        in->syms[j] = *section_symbol;
        return true;
    }
    ElfWriterCtx *w = &link->writer;
    if (global && global->index) {
        ElfWriterSymbol *old = &w->symbols[global->index - 1];
        int old_priority = partial_priority((old->info >> 4), old->section_idx);
        int new_priority = partial_priority(s->bind, idx);
        if (old_priority == 3 && new_priority == 3)
            return partial_error(path, "multiple strong definitions", s->name);
        old->other = (uint8_t)partial_visibility(old->other, s->other);
        if (new_priority > old_priority) {
            old->section_idx = idx;
            old->value = value;
            old->size = s->size;
            old->info = (uint8_t)((s->bind << 4) | s->type);
        }
        in->syms[j] = global->index;
        return true;
    }
    if (w->symbol_count >= ZC_ELF_MAX_SYMBOLS - 1)
        return partial_error(path, "too many output symbols", NULL);
    if (!elf_writer_add_symbol(w, section_symbol ? "" : s->name, s->bind, s->type, idx, value, s->size))
        return partial_error(path, "cannot add output symbol", w->error_msg);
    elf_writer_set_last_symbol_visibility(w, (ElfSymbolVisibility)s->other);
    if (section_symbol) {
        w->symbols[w->symbol_count - 1].name_offset = 0;
        *section_symbol = (uint16_t)w->symbol_count;
    }
    if (global) *global = (PartialGlobal){s->name, (uint16_t)w->symbol_count};
    in->syms[j] = (uint16_t)w->symbol_count;
    return true;
}

static bool partial_map_symbols(PartialLink *link, PartialInput *in) {
    const ZcSection *tab = zc_elf_symtab(&in->obj);
    const ZcSymbol *null = &tab->syms[0];
    if (null->value || null->size || null->bind || null->type || null->other || null->shndx || *null->name)
        return partial_error(in->obj.path, "invalid null symbol", NULL);
    in->syms = calloc(tab->sym_count, sizeof(*in->syms));
    if (!in->syms) return partial_error(in->obj.path, "out of memory", NULL);
    for (size_t i = 1; i < tab->sym_count; i++) {
        const ZcSymbol *s = &tab->syms[i];
        if ((s->bind == ELF_STB_LOCAL) != (i < tab->info))
            return partial_error(in->obj.path, "invalid symbol binding order", s->name);
        if (!partial_merge_symbol(link, in, i, s)) return false;
    }
    return true;
}

/* Only translate a nonzero contribution base when the relocation's
 * expression combines S and A directly. GOT and size relocations, for
 * example, cannot generally substitute a section-wide symbol this way. */
static bool partial_rebase_section_addend(uint32_t type) {
    switch (type) {
        case ZC_R_X86_64_64: case ZC_R_X86_64_PC32: case ZC_R_X86_64_PLT32:
        case ZC_R_X86_64_32: case ZC_R_X86_64_32S: case ZC_R_X86_64_16: case ZC_R_X86_64_PC16:
        case ZC_R_X86_64_8: case ZC_R_X86_64_PC8: case ZC_R_X86_64_PC64: case ZC_R_X86_64_GOTOFF64:
            return true;
        default:
            return false;
    }
}

static bool partial_map_relocs(PartialLink *link, PartialInput *in) {
    ZcElfObj *o = &in->obj;
    const ZcSection *tab = zc_elf_symtab(o);
    for (uint16_t i = 1; i < o->shnum; i++) {
        const ZcSection *sec = &o->secs[i];
        if (sec->type != ELF_SHT_RELA) continue;
        PartialSection target = in->secs[sec->info]; /* reader checked sh_info */
        if (!target.index || sec->entsize != sizeof(Elf64Rela) || sec->link != (uint32_t)o->sec_symtab ||
            sec->size % sizeof(Elf64Rela) || sec->addr || (sec->flags & ~(uint64_t)ELF_SHF_INFO_LINK))
            return partial_error(o->path, "invalid or unsupported RELA section", sec->name);
        uint64_t target_size = o->secs[sec->info].size;
        for (size_t j = 0; j < sec->reloc_count; j++) {
            const ZcReloc *r = &sec->relocs[j];
            if ((r->type >= ZC_R_X86_64_DTPMOD64 && r->type <= ZC_R_X86_64_TPOFF32) ||
                (r->type >= ZC_R_X86_64_GOTPC32_TLSDESC && r->type <= ZC_R_X86_64_TLSDESC))
                return partial_error(o->path, "TLS relocation is unsupported", sec->name);
            if (r->offset > target_size || (r->type != ZC_R_X86_64_NONE && r->offset == target_size) ||
                r->sym >= tab->sym_count || (r->sym && !in->syms[r->sym]))
                return partial_error(o->path, "relocation has invalid offset or symbol", sec->name);
            if (++link->relocs_per_section[target.index] > ZC_ELF_MAX_RELOCS)
                return partial_error(o->path, "too many output relocations for section", sec->name);
            int64_t addend = r->addend;
            const ZcSymbol *sym = &tab->syms[r->sym];
            if (sym->type == ELF_STT_SECTION && r->type != ZC_R_X86_64_NONE) {
                /* The output section symbol is canonical (st_value = 0).
                 * Move the original contribution's base into the addend. */
                int64_t base = (int64_t)in->secs[sym->shndx].base;
                if (base && !partial_rebase_section_addend(r->type))
                    return partial_error(o->path, "cannot rebase this section-symbol relocation type", sec->name);
                if (addend > INT64_MAX - base)
                    return partial_error(o->path, "section relocation addend overflow", sec->name);
                addend += base;
            }
            if (!elf_writer_add_relocation(&link->writer, target.index, target.base + r->offset,
                                            in->syms[r->sym], r->type, addend))
                return partial_error(o->path, "cannot add output relocation", link->writer.error_msg);
        }
    }
    return true;
}

static bool partial_write(PartialLink *link, const char *output) {
    ElfWriterCtx *w = &link->writer;
    size_t string_bytes = w->shstrtab_size + sizeof(".strtab") + sizeof(".symtab") +
                          sizeof(".shstrtab") + sizeof(".note.GNU-stack");
    int sections = w->section_count + 5;
    for (int si = 1; si <= w->section_count; si++) {
        if (!link->relocs_per_section[si]) continue;
        string_bytes += sizeof(".rela.") + strlen(w->sections[si - 1].name);
        sections++;
    }
    if (sections > ZC_ELF_MAX_SECTIONS || string_bytes > sizeof(w->shstrtab))
        return partial_error(output, "output section table exceeds supported limits", NULL);
    if (elf_writer_get_output_size(w) > PARTIAL_SECTION_LIMIT)
        return partial_error(output, "output file exceeds supported size", NULL);
    if (!elf_writer_write(w, output)) return partial_error(output, "cannot write object", w->error_msg);
    return true;
}

static int partial_link_objects(const char *const *paths, size_t count, const char *output) {
    PartialLink *link = calloc(1, sizeof(*link));
    PartialInput *inputs = calloc(count, sizeof(*inputs));
    if (!link || !inputs) {
        partial_error(output, "out of memory", NULL);
        free(inputs);
        free(link);
        return 1;
    }
    bool ok = elf_writer_init(&link->writer, ELF_MACHINE_X86_64, false);
    if (!ok) partial_error(output, "cannot initialize ELF writer", link->writer.error_msg);
    link->writer.partial_link = true;
    for (size_t i = 0; ok && i < count; i++) {
        char err[512];
        if (zc_elf_obj_load(paths[i], &inputs[i].obj, err, sizeof(err)) < 0)
            ok = partial_error(paths[i], "cannot load relocatable input", err);
        else
            ok = partial_map_sections(link, &inputs[i]);
    }
    if (ok) ok = partial_finish_properties(link, inputs, count);
    for (size_t i = 0; ok && i < count; i++) ok = partial_map_symbols(link, &inputs[i]);
    for (size_t i = 0; ok && i < count; i++) ok = partial_map_relocs(link, &inputs[i]);
    if (ok) ok = partial_write(link, output);
    for (size_t i = 0; i < count; i++) {
        free(inputs[i].syms);
        zc_elf_obj_free(&inputs[i].obj);
    }
    elf_writer_cleanup(&link->writer);
    free(inputs);
    free(link);
    return ok ? 0 : 1;
}

int zc_partial_link_main(int argc, char *const argv[]) {
    const char *paths[PARTIAL_INPUT_LIMIT];
    size_t count = 0;
    const char *output = NULL;
    bool verbose = false;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "-r") || !strcmp(arg, "--zerocc-link")) continue;
        if (!strcmp(arg, "-v") || !strcmp(arg, "--verbose")) { verbose = true; continue; }
        if (!strcmp(arg, "-o") && !output && i + 1 < argc && *argv[i + 1] && argv[i + 1][0] != '-') {
            output = argv[++i];
            continue;
        }
        size_t len = strlen(arg);
        if (*arg == '-' || len < 3 || strcmp(arg + len - 2, ".o") || count == PARTIAL_INPUT_LIMIT) {
            partial_error("driver", "expected only direct .o inputs and optional -o <file>", arg);
            return 1;
        }
        paths[count++] = arg;
    }
    if (!count) {
        partial_error("driver", "no input .o files", NULL);
        return 1;
    }
    if (!output) output = "a.out";
    int rc = partial_link_objects(paths, count, output);
    if (!rc && verbose) fprintf(stderr, "zerocc: -r: wrote relocatable object %s\n", output);
    return rc;
}
