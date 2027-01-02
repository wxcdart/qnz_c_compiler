#ifndef ZERO_CC_LINKER_LINKER_SHARED_INTERNAL_H
#define ZERO_CC_LINKER_LINKER_SHARED_INTERNAL_H
/* Internal ELF64/hash/buffer definitions for linker_shared.c (Joint 10 Stage 4). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/linker/elf_reader.h"
#include "zero_cc/linker/linker_exec_layout.h"

#define ZCS_MAX_INPUTS 1024
#define ZCS_MAX_NAME   512
#define ZCS_PAGE       0x1000ULL
#define ZCS_MAX_ALIGN  (1ULL << 24)

/* ELF64 constants */
#define ZCS_ET_DYN        3
#define ZCS_EM_X86_64     62u
#define ZCS_EM_AARCH64    183u
#define ZCS_EM_RISCV      243u
#define ZCS_PT_LOAD       1
#define ZCS_PT_DYNAMIC    2
#define ZCS_PT_GNU_STACK  0x6474e551u
#define ZCS_PF_X          1u
#define ZCS_PF_W          2u
#define ZCS_PF_R          4u

#define ZCS_SHT_NULL       0u
#define ZCS_SHT_PROGBITS   1u
#define ZCS_SHT_SYMTAB     2u
#define ZCS_SHT_STRTAB     3u
#define ZCS_SHT_RELA       4u
#define ZCS_SHT_HASH       5u
#define ZCS_SHT_DYNAMIC    6u
#define ZCS_SHT_NOBITS     8u
#define ZCS_SHT_DYNSYM     11u
#define ZCS_SHT_INIT_ARRAY 14u
#define ZCS_SHT_FINI_ARRAY 15u
#define ZCS_SHT_GNU_HASH   0x6ffffff6u

#define ZCS_SHF_WRITE      0x1ULL
#define ZCS_SHF_ALLOC      0x2ULL
#define ZCS_SHF_EXECINSTR  0x4ULL
#define ZCS_SHF_TLS        0x400ULL

#define ZCS_SHN_UNDEF   0u
#define ZCS_SHN_ABS     0xfff1u
#define ZCS_SHN_COMMON  0xfff2u

#define ZCS_STB_LOCAL   0u
#define ZCS_STB_GLOBAL  1u
#define ZCS_STB_WEAK    2u

#define ZCS_STV_DEFAULT   0u
#define ZCS_STV_INTERNAL  1u
#define ZCS_STV_HIDDEN    2u
#define ZCS_STV_PROTECTED 3u

#define ZCS_STT_NOTYPE  0u
#define ZCS_STT_OBJECT  1u
#define ZCS_STT_FUNC    2u
#define ZCS_STT_SECTION 3u

/* Dynamic tags */
#define ZCS_DT_NULL         0
#define ZCS_DT_NEEDED       1
#define ZCS_DT_PLTRELSZ     2
#define ZCS_DT_PLTGOT       3
#define ZCS_DT_HASH         4
#define ZCS_DT_STRTAB       5
#define ZCS_DT_SYMTAB       6
#define ZCS_DT_RELA         7
#define ZCS_DT_RELASZ       8
#define ZCS_DT_RELAENT      9
#define ZCS_DT_STRSZ        10
#define ZCS_DT_SYMENT       11
#define ZCS_DT_SONAME       14
#define ZCS_DT_PLTREL       20
#define ZCS_DT_JMPREL       23
#define ZCS_DT_INIT_ARRAY   25
#define ZCS_DT_FINI_ARRAY   26
#define ZCS_DT_INIT_ARRAYSZ 27
#define ZCS_DT_FINI_ARRAYSZ 28
#define ZCS_DT_FLAGS        30
#define ZCS_DT_GNU_HASH     0x6ffffef5ULL
#define ZCS_DT_RELACOUNT    0x6ffffff9ULL
#define ZCS_DT_FLAGS_1      0x6ffffffbULL

#define ZCS_DF_BIND_NOW     0x8ULL
#define ZCS_DF_1_NOW        0x1ULL
#define ZCS_PLT_STUB_SIZE   16ULL
#define ZCS_GOTPLT_HDR_SIZE 24ULL

/* x86-64 relocation types */
#define ZCS_R_X86_64_NONE          0u
#define ZCS_R_X86_64_64            1u
#define ZCS_R_X86_64_PC32          2u
#define ZCS_R_X86_64_PLT32         4u
#define ZCS_R_X86_64_GLOB_DAT      6u
#define ZCS_R_X86_64_JUMP_SLOT     7u
#define ZCS_R_X86_64_RELATIVE      8u
#define ZCS_R_X86_64_GOTPCREL      9u
#define ZCS_R_X86_64_32            10u
#define ZCS_R_X86_64_32S           11u
#define ZCS_R_X86_64_PC64          24u
#define ZCS_R_X86_64_GOTPCRELX     41u
#define ZCS_R_X86_64_REX_GOTPCRELX 42u

/* AArch64 relocation types */
#define ZCS_R_AARCH64_NONE              0u
#define ZCS_R_AARCH64_ABS32             256u
#define ZCS_R_AARCH64_ABS64             257u
#define ZCS_R_AARCH64_PREL64            260u
#define ZCS_R_AARCH64_PREL32            261u
#define ZCS_R_AARCH64_ADR_PREL_LO21     274u
#define ZCS_R_AARCH64_ADR_PREL_PG_HI21  275u
#define ZCS_R_AARCH64_ADD_ABS_LO12_NC   277u
#define ZCS_R_AARCH64_LDST8_ABS_LO12_NC 278u
#define ZCS_R_AARCH64_TSTBR14           279u
#define ZCS_R_AARCH64_CONDBR19          280u
#define ZCS_R_AARCH64_JUMP26            282u
#define ZCS_R_AARCH64_CALL26            283u
#define ZCS_R_AARCH64_LDST16_ABS_LO12_NC 284u
#define ZCS_R_AARCH64_LDST32_ABS_LO12_NC 285u
#define ZCS_R_AARCH64_LDST64_ABS_LO12_NC 286u
#define ZCS_R_AARCH64_LDST128_ABS_LO12_NC 299u
#define ZCS_R_AARCH64_ADR_GOT_PAGE      311u
#define ZCS_R_AARCH64_LD64_GOT_LO12_NC  312u
#define ZCS_R_AARCH64_GLOB_DAT          1025u
#define ZCS_R_AARCH64_JUMP_SLOT         1026u
#define ZCS_R_AARCH64_RELATIVE          1027u

/* RISC-V 64 relocation types */
#define ZCS_R_RISCV_NONE          0u
#define ZCS_R_RISCV_32            1u
#define ZCS_R_RISCV_64            2u
#define ZCS_R_RISCV_RELATIVE      3u
#define ZCS_R_RISCV_JUMP_SLOT     5u
#define ZCS_R_RISCV_BRANCH        16u
#define ZCS_R_RISCV_JAL           17u
#define ZCS_R_RISCV_CALL          18u
#define ZCS_R_RISCV_CALL_PLT      19u
#define ZCS_R_RISCV_GOT_HI20      20u
#define ZCS_R_RISCV_PCREL_HI20    23u
#define ZCS_R_RISCV_PCREL_LO12_I  24u
#define ZCS_R_RISCV_PCREL_LO12_S  25u
#define ZCS_R_RISCV_ADD32         35u
#define ZCS_R_RISCV_ADD64         36u
#define ZCS_R_RISCV_SUB32         39u
#define ZCS_R_RISCV_SUB64         40u
#define ZCS_R_RISCV_ALIGN         43u
#define ZCS_R_RISCV_RVC_BRANCH    44u
#define ZCS_R_RISCV_RVC_JUMP      45u
#define ZCS_R_RISCV_RELAX         51u

enum {
    ZCS_OUT_TEXT = 0,
    ZCS_OUT_RODATA = 1,
    ZCS_OUT_INIT_ARRAY = 2,
    ZCS_OUT_FINI_ARRAY = 3,
    ZCS_OUT_DATA = 4,
    ZCS_OUT_BSS = 5,
    ZCS_OUT_COUNT = 6
};

typedef struct {
    char     name[ZCS_MAX_NAME];
    int      obj;          /* owning object index, -1 = undef or common */
    int      sym;          /* symbol index in owning object */
    uint8_t  bind;         /* STB_GLOBAL or STB_WEAK */
    uint8_t  vis;          /* STV_DEFAULT/INTERNAL/HIDDEN/PROTECTED */
    uint8_t  stype;        /* STT_* */
    bool     is_common;
    uint64_t common_align;
    uint64_t common_off;   /* offset in .bss */
    uint64_t size;
    uint64_t vma;
    uint16_t out_shndx;    /* final output section index */
    uint32_t dynsym_idx;   /* 0 = not in .dynsym */
} ZcsSym;

typedef struct {
    int      obj;
    uint32_t insec;
    int      out_kind;     /* ZCS_OUT_* */
    uint64_t out_off;
} ZcsSecMap;

typedef struct {
    bool     is_local;
    int      gsym_idx;
    int      obj_idx;
    uint32_t lsym_idx;
    uint64_t got_off;
} ZcsGotEntry;

typedef struct {
    int      gsym_idx;     /* index in L->syms (undefined imported function) */
    uint64_t plt_off;      /* offset within .plt (multiple of 16) */
    uint64_t gotplt_off;   /* offset within .got.plt (24 + i*8) */
} ZcsPltEntry;

typedef struct {
    uint64_t r_offset;
    uint64_t r_info;
    int64_t  r_addend;
} ZcsRelaEntry;

typedef struct {
    uint32_t sym_idx;
    uint32_t hash;
    uint32_t bucket;
    uint32_t name_off;
} ZcsDynSymItem;

typedef struct {
    uint8_t *buf;
    size_t   len;
    size_t   cap;
} ZcsBuf;

typedef struct {
    uint64_t p_hi;
    int64_t  delta;
} ZcsRvHi20;

typedef struct {
    ZcElfObj    *objs[ZCS_MAX_INPUTS];
    int          obj_count;
    uint16_t     machine;
    uint32_t     e_flags;

    ZcsRvHi20   *rv_hi20;
    size_t       rv_hi20_count, rv_hi20_cap;

    ZcsSym      *syms;
    size_t       sym_count, sym_cap;

    ZcOutSec     outsec[ZCS_OUT_COUNT];
    ZcsSecMap   *map;
    size_t       map_count, map_cap;

    ZcsGotEntry *got;
    size_t       got_count, got_cap;

    ZcsPltEntry *plt;
    size_t       plt_count, plt_cap;

    ZcsRelaEntry *rela;
    size_t        rela_count, rela_cap;

    ZcsDynSymItem *dynsym_items;
    size_t         dynsym_count;
    uint32_t       gnu_symoffset;
    uint32_t       gnu_nbuckets;

    ZcsBuf       dynstr;
    ZcsBuf       gnu_hash_buf;
    ZcsBuf       sysv_hash_buf;
    ZcsBuf       dynsym_buf;
    ZcsBuf       rela_buf;
    ZcsBuf       rela_plt_buf;
    ZcsBuf       plt_buf;
    ZcsBuf       dynamic_buf;
    ZcsBuf       got_buf;
    ZcsBuf       gotplt_buf;

    uint64_t     vma_gnu_hash, vma_sysv_hash, vma_dynsym, vma_dynstr;
    uint64_t     vma_rela_dyn, vma_rela_plt, vma_plt, vma_dynamic, vma_got, vma_gotplt;
    uint64_t     rx_end, rw_start, rw_filesz, rw_memsz, rw_align;
    uint16_t     sh_text, sh_plt, sh_rodata, sh_init_array, sh_fini_array;
    uint16_t     sh_data, sh_bss, sh_dynsym, sh_dynstr, sh_dynamic, sh_gotplt;

    uint32_t     soname_off;
    uint32_t    *needed_offs;
    int          needed_count;

    bool         allow_undefined;
} ZcsLink;

static inline uint64_t zcs_align_up(uint64_t v, uint64_t a) {
    return (a <= 1) ? v : ((v + a - 1) & ~(a - 1));
}

static inline bool zcs_pow2(uint64_t v) {
    return v != 0 && (v & (v - 1)) == 0;
}

static inline void zcs_put16(uint8_t **p, uint16_t v) {
    (*p)[0] = (uint8_t)(v & 0xffu);
    (*p)[1] = (uint8_t)((v >> 8) & 0xffu);
    *p += 2;
}

static inline void zcs_put32(uint8_t **p, uint32_t v) {
    for (int i = 0; i < 4; i++) (*p)[i] = (uint8_t)((v >> (8 * i)) & 0xffu);
    *p += 4;
}

static inline void zcs_put64(uint8_t **p, uint64_t v) {
    for (int i = 0; i < 8; i++) (*p)[i] = (uint8_t)((v >> (8 * i)) & 0xffu);
    *p += 8;
}

static inline int zcs_buf_reserve(ZcsBuf *b, size_t extra) {
    if (b->len + extra <= b->cap) return 0;
    size_t nc = b->cap ? b->cap * 2 : 256;
    while (nc < b->len + extra) nc *= 2;
    uint8_t *nb = realloc(b->buf, nc);
    if (!nb) return -1;
    b->buf = nb;
    b->cap = nc;
    return 0;
}

static inline int zcs_buf_append(ZcsBuf *b, const void *data, size_t n) {
    if (zcs_buf_reserve(b, n) != 0) return -1;
    if (n > 0) memcpy(b->buf + b->len, data, n);
    b->len += n;
    return 0;
}

static inline int zcs_buf_put32(ZcsBuf *b, uint32_t v) {
    uint8_t tmp[4], *p = tmp;
    zcs_put32(&p, v);
    return zcs_buf_append(b, tmp, 4);
}

static inline int zcs_buf_put64(ZcsBuf *b, uint64_t v) {
    uint8_t tmp[8], *p = tmp;
    zcs_put64(&p, v);
    return zcs_buf_append(b, tmp, 8);
}

static inline uint32_t zcs_strtab_add(ZcsBuf *b, const char *s) {
    if (b->len == 0) {
        uint8_t nul = 0;
        if (zcs_buf_append(b, &nul, 1) != 0) return 0;
    }
    if (!s || !s[0]) return 0;
    uint32_t off = (uint32_t)b->len;
    if (zcs_buf_append(b, s, strlen(s) + 1) != 0) return 0;
    return off;
}

static inline uint32_t zcs_gnu_hash(const char *s) {
    uint32_t h = 5381u;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) h = (h << 5) + h + *p;
    return h;
}

static inline uint32_t zcs_sysv_hash(const char *s) {
    uint32_t h = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h = (h << 4) + *p;
        uint32_t g = h & 0xf0000000u;
        if (g) h ^= g >> 24;
        h &= ~g;
    }
    return h;
}

/* ELF visibility merge: most restrictive wins (INTERNAL > HIDDEN > PROTECTED > DEFAULT). */
static inline uint8_t zcs_merge_vis(uint8_t a, uint8_t b) {
    static const uint8_t rank[4] = { 0, 3, 2, 1 };
    a &= 3u; b &= 3u;
    return rank[b] > rank[a] ? b : a;
}

static inline bool zcs_supported_machine(uint16_t m) {
    return m == ZCS_EM_X86_64 || m == ZCS_EM_AARCH64 || m == ZCS_EM_RISCV;
}

static inline uint64_t zcs_page_size(uint16_t m) {
    return (m == ZCS_EM_AARCH64) ? 0x10000ULL : ZCS_PAGE;
}

static inline uint32_t zcs_rel_relative(uint16_t m) {
    if (m == ZCS_EM_AARCH64) return ZCS_R_AARCH64_RELATIVE;
    if (m == ZCS_EM_RISCV)   return ZCS_R_RISCV_RELATIVE;
    return ZCS_R_X86_64_RELATIVE;
}

static inline uint32_t zcs_rel_glob_dat(uint16_t m) {
    if (m == ZCS_EM_AARCH64) return ZCS_R_AARCH64_GLOB_DAT;
    if (m == ZCS_EM_RISCV)   return ZCS_R_RISCV_64;
    return ZCS_R_X86_64_GLOB_DAT;
}

static inline uint32_t zcs_rel_jump_slot(uint16_t m) {
    if (m == ZCS_EM_AARCH64) return ZCS_R_AARCH64_JUMP_SLOT;
    if (m == ZCS_EM_RISCV)   return ZCS_R_RISCV_JUMP_SLOT;
    return ZCS_R_X86_64_JUMP_SLOT;
}

static inline bool zcs_is_relative_type(uint32_t t) {
    return t == ZCS_R_X86_64_RELATIVE ||
           t == ZCS_R_AARCH64_RELATIVE ||
           t == ZCS_R_RISCV_RELATIVE;
}

#endif /* ZERO_CC_LINKER_LINKER_SHARED_INTERNAL_H */
