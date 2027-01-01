#ifndef ZERO_CC_LINKER_ELF_READER_H
#define ZERO_CC_LINKER_ELF_READER_H
/*
 * elf_reader.h - Minimal ELF64 little-endian object (ET_REL) reader for the
 * ZeroCC own-linker (T2).
 *
 * Parses the parts the linker needs: section headers + section name
 * resolution, the symbol table (with its strtab), and SHT_RELA relocation
 * sections (bound to their target section via sh_info). Everything is
 * copied into malloc'd buffers; zc_elf_obj_free releases them.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define ZC_ELF_MAX_SECTIONS 512
#define ZC_ELF_MAX_SYMBOLS 16384
#define ZC_ELF_MAX_RELOCS  32768

/* x86-64 relocation types used by the final or partial linker. */
enum {
    ZC_R_X86_64_NONE = 0,
    ZC_R_X86_64_64 = 1,
    ZC_R_X86_64_PC32 = 2,
    ZC_R_X86_64_GOT32 = 3,
    ZC_R_X86_64_PLT32 = 4,
    ZC_R_X86_64_RELATIVE = 8,
    ZC_R_X86_64_GOTPCRELX = 9,
    ZC_R_X86_64_32 = 10,
    ZC_R_X86_64_32S = 11,
    ZC_R_X86_64_16 = 12,
    ZC_R_X86_64_PC16 = 13,
    ZC_R_X86_64_8 = 14,
    ZC_R_X86_64_PC8 = 15,
    ZC_R_X86_64_DTPMOD64 = 16,
    ZC_R_X86_64_TPOFF32 = 23,
    ZC_R_X86_64_PC64 = 24,
    ZC_R_X86_64_GOTOFF64 = 25,
    ZC_R_X86_64_GOTPC32_TLSDESC = 34,
    ZC_R_X86_64_TLSDESC = 36
};

typedef struct {
    uint64_t offset;      /* offset within the target section */
    uint32_t sym;         /* index into the object's symtab */
    uint32_t type;        /* ZC_R_X86_64_* */
    int64_t addend;
} ZcReloc;

typedef struct {
    uint64_t value;       /* offset within st_shndx's section (0 for UND) */
    uint64_t size;
    uint8_t bind;         /* STB_LOCAL/GLOBAL/WEAK */
    uint8_t other;        /* visibility and processor-specific bits */
    uint8_t type;         /* STT_NOTYPE/OBJECT/FUNC/SECTION */
    uint16_t shndx;       /* SHN_UNDEF/ABS/COMMON or a section index */
    char *name;           /* copied, NUL-terminated */
} ZcSymbol;

typedef struct {
    char *name;           /* copied, NUL-terminated */
    uint32_t type;        /* SHT_NULL/PROGBITS/STRTAB/SYMTAB/RELA/NOBITS */
    uint64_t flags;
    uint64_t addr;
    uint64_t offset;      /* file offset (valid for PROGBITS) */
    uint64_t size;
    uint32_t link;        /* linked-to section (strtab for symtab) */
    uint32_t info;        /* for RELA/SYMTAB: target section / local syms */
    uint64_t addralign;
    uint64_t entsize;
    /* SHT_RELA: relocations against section `info` */
    ZcReloc *relocs;
    size_t reloc_count;
    /* SHT_SYMTAB */
    ZcSymbol *syms;
    size_t sym_count;
    const char *strtab;   /* into the owning obj's strtab section data */
} ZcSection;

typedef struct {
    /* Raw file image (ELF header validated) */
    uint8_t *data;
    size_t size;
    char *path;           /* for diagnostics */

    uint16_t shnum;
    uint16_t shstrndx;
    uint16_t machine;    /* e_machine (EM_X86_64=62 / EM_AARCH64=183 / EM_RISCV=243) */
    bool is_32;          /* true if ELFCLASS32 (e.g. riscv32) */
    ZcSection *secs;      /* [shnum] */

    /* Convenience lookups (indices into secs) */
    int sec_text;
    int sec_rodata;
    int sec_data;
    int sec_bss;
    int sec_symtab;
} ZcElfObj;

/* Parse an ELF64-LE ET_REL file. Returns 0 on success, -1 with a message in
 * err. The object owns all returned memory. */
int zc_elf_obj_load(const char *path, ZcElfObj *out, char *err, size_t errsz);

/* Load from memory (ar members). data is copied. */
int zc_elf_obj_load_mem(const uint8_t *data, size_t size, const char *path,
                        ZcElfObj *out, char *err, size_t errsz);

void zc_elf_obj_free(ZcElfObj *o);

/* Check that the accepted ELF inputs agree on the float ABI. Sets *flags for
 * hosted ARM32; RISC-V leaves it for the target default. */
int zc_elf_exec_flags(ZcElfObj *const *objects, int count, uint32_t *flags,
                          char *err, size_t errsz);

/* Section accessors (NULL when absent) */
ZcSection *zc_elf_find_section(ZcElfObj *o, const char *name);
const ZcSection *zc_elf_symtab(ZcElfObj *o);
const ZcSymbol *zc_elf_find_symbol(ZcElfObj *o, const char *name);

/* Joint 10.4c (Sprint 1522): minimal ELF64-LE ET_DYN inspector for -l<name>.so
 * inputs. Extracts DT_SONAME (falling back to basename) and exported .dynsym names. */
typedef struct {
    char    *soname;     /* DT_SONAME or basename(path) */
    uint16_t machine;    /* e_machine (EM_X86_64=62, ...) */
    char   **syms;       /* defined exported symbol names */
    size_t   sym_count;
} ZcElfDynInfo;

int zc_elf_dyn_inspect(const char *path, ZcElfDynInfo *out, char *err, size_t errsz);
void zc_elf_dyn_free(ZcElfDynInfo *d);

#endif /* ZERO_CC_LINKER_ELF_READER_H */
