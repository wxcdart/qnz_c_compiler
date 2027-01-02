/* elf_reader.c - ELF64-LE ET_REL parser for the ZeroCC own-linker (T2). */
#include "zero_cc/linker/elf_reader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHT_NULL 0
#define SHT_PROGBITS 1
#define SHT_SYMTAB 2
#define SHT_STRTAB 3
#define SHT_RELA 4
#define SHT_NOBITS 8
#define SHT_REL 9
#define SHT_ARM_ATTRIBUTES 0x70000003u

#define SHF_WRITE 0x1
#define SHF_ALLOC 0x2
#define SHF_EXECINSTR 0x4

#define ET_REL 1
#define EM_X86_64 62
#define EM_AARCH64 183
#define EM_ARM 40        /* Sprint 185: AArch32 (ARMv7-A) */
#define EM_RISCV 243
#define R_ARM_ABS32 2

#define EI_NIDENT 16

/* Little-endian field loads (the host is x86-64/LE, but be explicit so the
 * reader is not silently host-endian-dependent). */
static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

/* Decoded common view of ELF32 and ELF64 section headers. */
typedef struct {
    uint32_t name, type, link, info;
    uint64_t flags, addr, offset, size, addralign, entsize;
} ZcShdr;

/* Elf64_Sym: 24 bytes */
typedef struct {
    uint32_t name;
    uint8_t info, other;
    uint16_t shndx;
    uint64_t value, size;
} ZcSym;

/* Elf64_Rela: 24 bytes */
typedef struct {
    uint64_t offset, info;
    int64_t addend;
} ZcRela;

#define ZC_SHN_UNDEF 0
#define ZC_SHN_ABS 0xfff1
#define ZC_SHN_COMMON 0xfff2

#define ZC_STB_LOCAL 0
#define ZC_STB_GLOBAL 1
#define ZC_STB_WEAK 2
#define ZC_STT_NOTYPE 0
#define ZC_STT_OBJECT 1
#define ZC_STT_FUNC 2
#define ZC_STT_SECTION 3

static char *xstrdup(const char *s, size_t n) {
    char *d = (char *)malloc(n + 1);
    if (!d) return NULL;
    memcpy(d, s, n);
    d[n] = '\0';
    return d;
}

static int obj_load_core(const uint8_t *buf, size_t size, const char *path,
                         ZcElfObj *o, char *err, size_t errsz) {
    if (size < EI_NIDENT + 36) {
        snprintf(err, errsz, "%s: file too small to be an ELF file", path);
        return -1;
    }
    if (memcmp(buf, "\x7f" "ELF", 4) != 0) {
        snprintf(err, errsz, "%s: not an ELF file", path);
        return -1;
    }
    if (buf[4] != 1 && buf[4] != 2) {
        snprintf(err, errsz, "%s: unsupported ELF class %u", path, (unsigned)buf[4]);
        return -1;
    }
    bool is_32 = (buf[4] == 1);
    if (is_32 && size < 52) {
        snprintf(err, errsz, "%s: file too small for 32-bit ELF header", path);
        return -1;
    }
    if (!is_32 && size < 64) {
        snprintf(err, errsz, "%s: file too small for 64-bit ELF header", path);
        return -1;
    }
    if (buf[5] != 1) {
        snprintf(err, errsz, "%s: only little-endian ELF is supported", path);
        return -1;
    }
    uint16_t e_type = le16(buf + 16);
    if (e_type != ET_REL) {
        snprintf(err, errsz, "%s: not a relocatable object (e_type=%u); "
                 "the own linker links .o inputs, not executables", path,
                 (unsigned)e_type);
        return -1;
    }
    uint16_t e_machine = le16(buf + 18);
    if (e_machine != EM_X86_64 && e_machine != EM_AARCH64 &&
        e_machine != EM_ARM && e_machine != EM_RISCV) {
        snprintf(err, errsz, "%s: unsupported ELF machine %u (the own linker "
                 "supports x86-64, aarch64, aarch32, and riscv objects)", path,
                 (unsigned)e_machine);
        return -1;
    }
    if (is_32 && e_machine != EM_RISCV && e_machine != EM_ARM) {
        snprintf(err, errsz, "%s: unsupported 32-bit ELF machine %u (only riscv32 and aarch32 are supported)",
                 path, (unsigned)e_machine);
        return -1;
    }

    o->machine = e_machine;
    o->is_32 = is_32;

    o->data = (uint8_t *)malloc(size);
    if (!o->data) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    memcpy(o->data, buf, size);
    o->size = size;
    o->path = strdup(path);
    if (!o->path) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }

    uint64_t shoff = is_32 ? le32(buf + 32) : le64(buf + 40);
    uint16_t shentsize = is_32 ? le16(buf + 46) : le16(buf + 58);
    uint16_t shnum = is_32 ? le16(buf + 48) : le16(buf + 60);
    uint16_t shstrndx = is_32 ? le16(buf + 50) : le16(buf + 62);
    size_t shdr_stride = is_32 ? 40 : 64;
    if (shentsize != shdr_stride || shnum == 0 || shnum > ZC_ELF_MAX_SECTIONS ||
        shoff == 0 || shoff > size || (size - shoff) / shdr_stride < shnum) {
        snprintf(err, errsz, "%s: bad section header table", path);
        return -1;
    }
    if (shstrndx >= shnum) {
        snprintf(err, errsz, "%s: bad shstrndx", path);
        return -1;
    }

    o->shnum = shnum;
    o->shstrndx = shstrndx;
    o->secs = (ZcSection *)calloc(shnum, sizeof(ZcSection));
    if (!o->secs) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }

    const uint8_t *shstrtab = NULL;
    size_t shstrtab_size = 0;
    for (uint16_t i = 0; i < shnum; i++) {
        const uint8_t *p = buf + shoff + (size_t)i * shdr_stride;
        ZcShdr h;
        if (is_32) {
            h.name = le32(p);
            h.type = le32(p + 4);
            h.flags = le32(p + 8);
            h.addr = le32(p + 12);
            h.offset = le32(p + 16);
            h.size = le32(p + 20);
            h.link = le32(p + 24);
            h.info = le32(p + 28);
            h.addralign = le32(p + 32);
            h.entsize = le32(p + 36);
        } else {
            h.name = le32(p);
            h.type = le32(p + 4);
            h.flags = le64(p + 8);
            h.addr = le64(p + 16);
            h.offset = le64(p + 24);
            h.size = le64(p + 32);
            h.link = le32(p + 40);
            h.info = le32(p + 44);
            h.addralign = le64(p + 48);
            h.entsize = le64(p + 56);
        }

        ZcSection *s = &o->secs[i];
        s->type = h.type;
        s->flags = h.flags;
        s->addr = h.addr;
        s->offset = h.offset;
        s->size = h.size;
        s->link = h.link;
        s->info = h.info;
        s->addralign = h.addralign ? h.addralign : 1;
        s->entsize = h.entsize;
        s->name = NULL;

        if (h.type != SHT_NULL && h.type != SHT_NOBITS &&
            (h.offset > size || h.size > size - h.offset)) {
            snprintf(err, errsz, "%s: section data out of bounds", path);
            return -1;
        }
        if (i == shstrndx && h.type == SHT_STRTAB) {
            shstrtab = buf + h.offset;
            shstrtab_size = h.size;
        }
    }

    /* Section names (bounds-checked against the shstrtab). */
    for (uint16_t i = 0; i < shnum; i++) {
        ZcSection *s = &o->secs[i];
        uint32_t n = le32(buf + shoff + (size_t)i * shdr_stride);
        if (n >= shstrtab_size) {
            s->name = xstrdup("", 0);
        } else {
            const char *np = (const char *)(shstrtab + n);
            size_t len = 0;
            while (n + len < shstrtab_size && np[len] != '\0') len++;
            s->name = xstrdup(np, len);
        }
        if (!s->name) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        if (strcmp(s->name, ".text") == 0) o->sec_text = i;
        else if (strcmp(s->name, ".rodata") == 0) o->sec_rodata = i;
        else if (strcmp(s->name, ".data") == 0) o->sec_data = i;
        else if (strcmp(s->name, ".bss") == 0) o->sec_bss = i;
        else if (strcmp(s->name, ".symtab") == 0) o->sec_symtab = i;
    }

    /* Symbol tables. */
    for (uint16_t i = 0; i < shnum; i++) {
        ZcSection *s = &o->secs[i];
        if (s->type != SHT_SYMTAB) continue;
        if (s->link >= shnum || o->secs[s->link].type != SHT_STRTAB) {
            snprintf(err, errsz, "%s: symtab %u has no strtab", path, i);
            return -1;
        }
        const ZcSection *st = &o->secs[s->link];
        s->strtab = (const char *)(o->data + st->offset);
        size_t entsize = is_32 ? 16 : 24;
        if (s->size % entsize != 0) {
            snprintf(err, errsz, "%s: bad symtab size", path);
            return -1;
        }
        size_t cnt = s->size / entsize;
        if (cnt > ZC_ELF_MAX_SYMBOLS) {
            snprintf(err, errsz, "%s: too many symbols (%zu)", path, cnt);
            return -1;
        }
        s->syms = (ZcSymbol *)calloc(cnt ? cnt : 1, sizeof(ZcSymbol));
        if (!s->syms) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        s->sym_count = cnt;
        for (size_t j = 0; j < cnt; j++) {
            const uint8_t *p = buf + s->offset + j * entsize;
            ZcSym sym;
            if (is_32) {
                sym.name = le32(p);
                sym.value = le32(p + 4);
                sym.size = le32(p + 8);
                sym.info = p[12];
                sym.other = p[13];
                sym.shndx = le16(p + 14);
            } else {
                sym.name = le32(p);
                sym.info = p[4];
                sym.other = p[5];
                sym.shndx = le16(p + 6);
                sym.value = le64(p + 8);
                sym.size = le64(p + 16);
            }
            ZcSymbol *z = &s->syms[j];
            z->value = sym.value;
            z->size = sym.size;
            z->bind = sym.info >> 4;
            z->other = sym.other;
            z->type = sym.info & 0xf;
            z->shndx = sym.shndx;
            if (sym.name >= st->size) {
                z->name = xstrdup("", 0);
            } else {
                const char *np = (const char *)(buf + st->offset + sym.name);
                size_t len = 0;
                while (sym.name + len < st->size && np[len] != '\0') len++;
                z->name = xstrdup(np, len);
            }
            if (!z->name) {
                snprintf(err, errsz, "out of memory");
                return -1;
            }
        }
    }

    /* RELA and REL sections (bound to their target via sh_info). */
    for (uint16_t i = 0; i < shnum; i++) {
        ZcSection *s = &o->secs[i];
        if (s->type != SHT_RELA && s->type != SHT_REL) continue;
        if (s->info >= shnum) {
            snprintf(err, errsz, "%s: bad reloc target section", path);
            return -1;
        }
        bool is_rel = (s->type == SHT_REL);
        size_t rela_entsize = is_rel ? (is_32 ? 8 : 16) : (is_32 ? 12 : 24);
        size_t cnt = s->size / rela_entsize;
        if (cnt > ZC_ELF_MAX_RELOCS) {
            snprintf(err, errsz, "%s: too many relocations (%zu)", path, cnt);
            return -1;
        }
        s->relocs = (ZcReloc *)calloc(cnt ? cnt : 1, sizeof(ZcReloc));
        if (!s->relocs) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        s->reloc_count = cnt;
        for (size_t j = 0; j < cnt; j++) {
            const uint8_t *p = buf + s->offset + j * rela_entsize;
            if (is_32) {
                s->relocs[j].offset = le32(p);
                uint32_t info = le32(p + 4);
                s->relocs[j].sym = info >> 8;
                s->relocs[j].type = info & 0xff;
                s->relocs[j].addend = is_rel ? 0 : (int32_t)le32(p + 8);
                if (e_machine == EM_ARM && (s->relocs[j].type == 3 || s->relocs[j].type == 96 ||
                    (is_rel && s->relocs[j].type == R_ARM_ABS32))) {
                    /* AAELF32 REL encodes the signed word addend at the site. */
                    const ZcSection *target = &o->secs[s->info];
                    uint64_t offset = s->relocs[j].offset;
                    if (target->type == SHT_NULL || offset > target->size ||
                        target->size - offset < 4) {
                        snprintf(err, errsz, "%s: ARM ABS32 addend outside relocation target", path);
                        return -1;
                    }
                    if (target->type != SHT_NOBITS) {
                        s->relocs[j].addend += (int32_t)le32(buf + target->offset + offset);
                    }
                }
            } else {
                s->relocs[j].offset = le64(p);
                uint64_t info = le64(p + 8);
                s->relocs[j].sym = (uint32_t)(info >> 32);
                s->relocs[j].type = (uint32_t)(info & 0xffffffff);
                s->relocs[j].addend = is_rel ? 0 : (int64_t)le64(p + 16);
            }
        }
    }
    return 0;
}

/* The Addenda32 encoding separates vendor blocks and attribute scopes.
 * Only public file-scope tags participate in this float PCS decision. */
enum {
    ARM_ATTR_FILE = 1,
    ARM_ATTR_CPU_RAW_NAME = 4,
    ARM_ATTR_CPU_NAME = 5,
    ARM_ATTR_FP_NUMBER_MODEL = 23,
    ARM_ATTR_VFP_ARGS = 28,
    ARM_ATTR_COMPATIBILITY = 32,
    ARM_ATTR_NODEFAULTS = 64
};

typedef enum { ARM_PCS_UNSPECIFIED = 0, ARM_PCS_BASE, ARM_PCS_VFP } ArmFloatPcs;

typedef struct {
    bool has_vfp_args;
    bool has_fp_model;
    bool nodefaults;
    uint32_t vfp_args;
    uint32_t fp_model;
} ArmFloatAttrs;

static bool arm_attr_integer(const uint8_t **p, const uint8_t *end,
                             uint32_t *value) {
    *value = 0;
    for (unsigned shift = 0; shift <= 28 && *p < end; shift += 7) {
        uint32_t byte = *(*p)++;
        if (shift == 28 && byte > 15) return false;
        *value |= (byte & 0x7fu) << shift;
        if ((byte & 0x80u) == 0) return true;
    }
    return false;
}

static bool arm_float_file_attrs(const uint8_t *p, const uint8_t *end,
                                 ArmFloatAttrs *attrs) {
    while (p < end) {
        uint32_t tag, value = 0;
        if (!arm_attr_integer(&p, end, &tag) || tag < ARM_ATTR_CPU_RAW_NAME)
            return false;
        bool string_tag = tag == ARM_ATTR_CPU_RAW_NAME || tag == ARM_ATTR_CPU_NAME ||
                          (tag > ARM_ATTR_COMPATIBILITY && (tag & 1u) != 0);
        if (!string_tag && !arm_attr_integer(&p, end, &value)) return false;
        if (string_tag || tag == ARM_ATTR_COMPATIBILITY) {
            const uint8_t *nul = memchr(p, 0, (size_t)(end - p));
            if (!nul) return false;
            p = nul + 1;
        }
        if (tag == ARM_ATTR_VFP_ARGS) {
            if (attrs->has_vfp_args && attrs->vfp_args != value) return false;
            attrs->has_vfp_args = true;
            attrs->vfp_args = value;
        } else if (tag == ARM_ATTR_FP_NUMBER_MODEL) {
            if (attrs->has_fp_model && attrs->fp_model != value) return false;
            attrs->has_fp_model = true;
            attrs->fp_model = value;
        } else if (tag == ARM_ATTR_NODEFAULTS) {
            attrs->nodefaults = true;
        }
    }
    return true;
}

static bool arm_float_aeabi_attrs(const uint8_t *p, const uint8_t *end,
                                  ArmFloatAttrs *attrs) {
    while (p < end) {
        if (end - p < 5) return false;
        uint32_t len = le32(p + 1);
        if (len < 5 || len > (size_t)(end - p)) return false;
        if (*p == ARM_ATTR_FILE && !arm_float_file_attrs(p + 5, p + len, attrs))
            return false;
        p += len;
    }
    return true;
}

static bool arm_float_attr_section(const uint8_t *data, size_t size,
                                    ArmFloatAttrs *attrs) {
    if (size == 0 || data[0] != 'A') return false;
    const uint8_t *p = data + 1;
    const uint8_t *end = data + size;
    while (p < end) {
        if (end - p < 5) return false;
        uint32_t len = le32(p);
        if (len < 5 || len > (size_t)(end - p)) return false;
        const uint8_t *vendor = p + 4;
        const uint8_t *nul = memchr(vendor, 0, len - 4);
        if (!nul) return false;
        if (nul - vendor == 5 && memcmp(vendor, "aeabi", 5) == 0 &&
            !arm_float_aeabi_attrs(nul + 1, p + len, attrs)) return false;
        p += len;
    }
    return true;
}

static int arm_float_pcs(const ZcElfObj *o, ArmFloatPcs *pcs,
                        char *err, size_t errsz) {
    ArmFloatAttrs attrs = {0};
    *pcs = ARM_PCS_UNSPECIFIED;
    for (uint16_t i = 0; i < o->shnum; i++) {
        const ZcSection *s = &o->secs[i];
        if (s->type != SHT_ARM_ATTRIBUTES) continue;
        if (!arm_float_attr_section(o->data + s->offset, (size_t)s->size, &attrs)) {
            snprintf(err, errsz, "%s: invalid ARM build attributes", o->path);
            return -1;
        }
    }
    if (!attrs.has_vfp_args) {
        /* GCC omits the default base tag; FP number-model evidence tells
         * it apart from untagged or FP-neutral assembly such as crti.o. */
        if (!attrs.nodefaults && attrs.fp_model != 0) *pcs = ARM_PCS_BASE;
    } else if (attrs.vfp_args == 0) {
        *pcs = ARM_PCS_BASE;
    } else if (attrs.vfp_args == 1) {
        *pcs = ARM_PCS_VFP;
    } else if (attrs.vfp_args != 3) {
        /* Value 3 is compatible with both standards and chooses neither. */
        snprintf(err, errsz, "%s: unsupported ARM Tag_ABI_VFP_args value %u",
                 o->path, (unsigned)attrs.vfp_args);
        return -1;
    }
    return 0;
}

static uint32_t riscv_float_abi(const ZcElfObj *o) {
    size_t at = o->is_32 ? 36 : 48; /* e_flags */
    return o->size > at ? (uint32_t)(o->data[at] & 0x6) : 0;
}

static int riscv_check_float_abi(ZcElfObj *const *objects, int count,
                                 char *err, size_t errsz) {
    static const char *const names[] = {"soft", "single", "double", "quad"};
    for (int i = 1; i < count; i++) {
        uint32_t a = riscv_float_abi(objects[0]), b = riscv_float_abi(objects[i]);
        if (a == b) continue;
        snprintf(err, errsz, "%s: conflicting RISC-V float ABI (%s) with %s (%s)",
                 objects[i]->path, names[b >> 1], objects[0]->path, names[a >> 1]);
        return -1;
    }
    return 0;
}

int zc_elf_exec_flags(ZcElfObj *const *objects, int count, uint32_t *flags,
                      char *err, size_t errsz) {
    if (count > 0 && objects[0]->machine == 243 /* EM_RISCV */)
        return riscv_check_float_abi(objects, count, err, errsz);
    const ZcElfObj *first = NULL;
    ArmFloatPcs selected = ARM_PCS_UNSPECIFIED;
    for (int i = 0; i < count; i++) {
        const ZcElfObj *o = objects[i];
        ArmFloatPcs pcs;
        if (arm_float_pcs(o, &pcs, err, errsz) != 0) return -1;
        if (pcs == ARM_PCS_UNSPECIFIED) continue;
        if (first && selected != pcs) {
            snprintf(err, errsz, "%s: conflicting ARM float ABI (%s) with %s (%s)",
                     o->path, pcs == ARM_PCS_VFP ? "VFP" : "base AAPCS",
                     first->path, selected == ARM_PCS_VFP ? "VFP" : "base AAPCS");
            return -1;
        }
        if (!first) first = o;
        selected = pcs;
    }
    *flags = 0x05000000u; /* EF_ARM_EABI_VER5 */
    if (selected == ARM_PCS_VFP) *flags |= 0x400u; /* EF_ARM_ABI_FLOAT_HARD */
    if (selected == ARM_PCS_BASE) *flags |= 0x200u; /* EF_ARM_ABI_FLOAT_SOFT */
    return 0;
}

int zc_elf_obj_load(const char *path, ZcElfObj *o, char *err, size_t errsz) {
    memset(o, 0, sizeof(*o));
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errsz, "cannot open %s", path);
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        snprintf(err, errsz, "cannot seek %s", path);
        fclose(f);
        return -1;
    }
    long sz = ftell(f);
    if (sz < 0) {
        snprintf(err, errsz, "cannot size %s", path);
        fclose(f);
        return -1;
    }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc(sz ? (size_t)sz : 1);
    if (!buf) {
        snprintf(err, errsz, "out of memory");
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        snprintf(err, errsz, "short read on %s", path);
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    int rc = obj_load_core(buf, (size_t)sz, path, o, err, errsz);
    free(buf);
    return rc;
}

int zc_elf_obj_load_mem(const uint8_t *data, size_t size, const char *path,
                        ZcElfObj *o, char *err, size_t errsz) {
    memset(o, 0, sizeof(*o));
    return obj_load_core(data, size, path, o, err, errsz);
}

void zc_elf_obj_free(ZcElfObj *o) {
    if (!o) return;
    if (o->secs) {
        for (uint16_t i = 0; i < o->shnum; i++) {
            ZcSection *s = &o->secs[i];
            free(s->name);
            if (s->syms) {
                for (size_t j = 0; j < s->sym_count; j++) free(s->syms[j].name);
                free(s->syms);
            }
            free(s->relocs);
        }
        free(o->secs);
    }
    free(o->data);
    free(o->path);
    memset(o, 0, sizeof(*o));
}

ZcSection *zc_elf_find_section(ZcElfObj *o, const char *name) {
    for (uint16_t i = 0; i < o->shnum; i++) {
        if (strcmp(o->secs[i].name, name) == 0) return &o->secs[i];
    }
    return NULL;
}

const ZcSection *zc_elf_symtab(ZcElfObj *o) {
    return zc_elf_find_section(o, ".symtab");
}

const ZcSymbol *zc_elf_find_symbol(ZcElfObj *o, const char *name) {
    const ZcSection *st = zc_elf_symtab(o);
    if (!st) return NULL;
    for (size_t i = 0; i < st->sym_count; i++) {
        if (strcmp(st->syms[i].name, name) == 0) return &st->syms[i];
    }
    return NULL;
}

/* Joint 10.4c (Sprint 1522): read ELF64-LE ET_DYN .dynamic (DT_SONAME) and .dynsym. */
int zc_elf_dyn_inspect(const char *path, ZcElfDynInfo *out, char *err, size_t errsz) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errsz, "cannot open %s", path); return -1; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); snprintf(err, errsz, "cannot seek %s", path); return -1; }
    long sz = ftell(f);
    if (sz < 64) { fclose(f); snprintf(err, errsz, "%s: too small for ELF64 ET_DYN", path); return -1; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); snprintf(err, errsz, "out of memory"); return -1; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fclose(f); free(buf); snprintf(err, errsz, "short read on %s", path); return -1;
    }
    fclose(f);
    size_t len = (size_t)sz;
    if (memcmp(buf, "\x7f""ELF", 4) != 0 || buf[4] != 2 || buf[5] != 1) {
        free(buf); snprintf(err, errsz, "%s: not an ELF64 little-endian file", path); return -1;
    }
    if (le16(buf + 16) != 3 /* ET_DYN */) {
        free(buf); snprintf(err, errsz, "%s: not an ET_DYN shared library", path); return -1;
    }
    out->machine = le16(buf + 18);
    uint64_t shoff = le64(buf + 40);
    uint16_t shent = le16(buf + 58);
    uint16_t shnum = le16(buf + 60);
    if (shent < 64 || shoff + (uint64_t)shnum * shent > len) {
        free(buf); snprintf(err, errsz, "%s: invalid section header table", path); return -1;
    }
    const char *soname = NULL;
    for (uint16_t i = 0; i < shnum; i++) {
        const uint8_t *sh = buf + shoff + (uint64_t)i * shent;
        uint32_t stype = le32(sh + 4);
        uint64_t soff = le64(sh + 24);
        uint64_t ssz = le64(sh + 32);
        uint32_t slink = le32(sh + 40);
        if (soff + ssz > len || slink >= shnum) continue;
        const uint8_t *strsh = buf + shoff + (uint64_t)slink * shent;
        uint64_t stroff = le64(strsh + 24);
        uint64_t strsz = le64(strsh + 32);
        if (stroff + strsz > len) continue;
        const char *strtab = (const char *)(buf + stroff);
        if (stype == 6 /* SHT_DYNAMIC */) {
            for (uint64_t o = 0; o + 16 <= ssz; o += 16) {
                uint64_t tag = le64(buf + soff + o);
                uint64_t val = le64(buf + soff + o + 8);
                if (tag == 0) break;
                if (tag == 14 /* DT_SONAME */ && val < strsz) {
                    soname = strtab + val;
                }
            }
        } else if (stype == 11 /* SHT_DYNSYM */) {
            size_t cap = 0;
            for (uint64_t o = 24; o + 24 <= ssz; o += 24) {
                uint32_t nm = le32(buf + soff + o);
                uint16_t shndx = le16(buf + soff + o + 6);
                if (shndx == 0 || nm == 0 || nm >= strsz) continue;
                const char *s = strtab + nm;
                if (!s[0]) continue;
                if (out->sym_count >= cap) {
                    size_t nc = cap ? cap * 2 : 32;
                    char **ns = (char **)realloc(out->syms, nc * sizeof(char *));
                    if (!ns) { free(buf); zc_elf_dyn_free(out); snprintf(err, errsz, "out of memory"); return -1; }
                    out->syms = ns; cap = nc;
                }
                out->syms[out->sym_count] = strdup(s);
                if (!out->syms[out->sym_count]) { free(buf); zc_elf_dyn_free(out); snprintf(err, errsz, "out of memory"); return -1; }
                out->sym_count++;
            }
        }
    }
    if (!soname || !soname[0]) {
        const char *slash = strrchr(path, '/');
        soname = slash ? (slash + 1) : path;
    }
    out->soname = strdup(soname);
    free(buf);
    if (!out->soname) { zc_elf_dyn_free(out); snprintf(err, errsz, "out of memory"); return -1; }
    return 0;
}

void zc_elf_dyn_free(ZcElfDynInfo *d) {
    if (!d) return;
    free(d->soname);
    for (size_t i = 0; i < d->sym_count; i++) free(d->syms[i]);
    free(d->syms);
    memset(d, 0, sizeof(*d));
}
