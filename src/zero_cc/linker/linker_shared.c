/* linker_shared.c - ZeroCC own-linker ELF64 x86-64 ET_DYN shared-library builder.
 *
 * Joint 10 Stage 4a (Sprint 1520):
 * Produces a standard ELF64 x86-64 shared object loadable by both glibc ld.so
 * and zero_rt/dlfcn/dynlink.c with zero DT_TEXTREL and strict W^X segments:
 *   PT_LOAD #0 (PF_R | PF_X): Ehdr, Phdrs, .gnu.hash, .hash, .dynsym, .dynstr,
 *                             .rela.dyn, .text, .rodata
 *   PT_LOAD #1 (PF_R | PF_W): .init_array, .fini_array, .dynamic, .got, .data, .bss
 *   PT_DYNAMIC (PF_R | PF_W): points to .dynamic
 *   PT_GNU_STACK (PF_R | PF_W): non-executable stack marker
 */
#include "zero_cc/linker/linker_shared.h"

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "zero_cc/linker/elf_reader.h"
#include "zero_cc/linker/ar_reader.h"
#include "zero_cc/linker/linker_exec_layout.h"

#define ZCS_MAX_INPUTS 1024
#define ZCS_MAX_NAME   512
#define ZCS_PAGE       0x1000ULL
#define ZCS_MAX_ALIGN  (1ULL << 24)

/* ELF64 constants */
#define ZCS_ET_DYN        3
#define ZCS_EM_X86_64     62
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
#define ZCS_DT_HASH         4
#define ZCS_DT_STRTAB       5
#define ZCS_DT_SYMTAB       6
#define ZCS_DT_RELA         7
#define ZCS_DT_RELASZ       8
#define ZCS_DT_RELAENT      9
#define ZCS_DT_STRSZ        10
#define ZCS_DT_SYMENT       11
#define ZCS_DT_SONAME       14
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

/* x86-64 relocation types */
#define ZCS_R_X86_64_NONE        0u
#define ZCS_R_X86_64_64          1u
#define ZCS_R_X86_64_PC32        2u
#define ZCS_R_X86_64_PLT32       4u
#define ZCS_R_X86_64_GLOB_DAT    6u
#define ZCS_R_X86_64_JUMP_SLOT   7u
#define ZCS_R_X86_64_RELATIVE    8u
#define ZCS_R_X86_64_GOTPCREL    9u
#define ZCS_R_X86_64_32          10u
#define ZCS_R_X86_64_32S         11u
#define ZCS_R_X86_64_PC64        24u
#define ZCS_R_X86_64_GOTPCRELX   41u
#define ZCS_R_X86_64_REX_GOTPCRELX 42u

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
    uint16_t out_shndx;    /* final output section index (for .dynsym/.symtab) */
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
    int      gsym_idx;     /* when !is_local */
    int      obj_idx;      /* when is_local */
    uint32_t lsym_idx;     /* when is_local */
    uint64_t got_off;      /* offset within .got (multiple of 8) */
} ZcsGotEntry;

typedef struct {
    uint64_t r_offset;
    uint64_t r_info;
    int64_t  r_addend;
} ZcsRelaEntry;

typedef struct {
    uint32_t sym_idx;      /* index in L->syms */
    uint32_t hash;
    uint32_t bucket;
    uint32_t name_off;     /* offset in .dynstr */
} ZcsDynSymItem;

typedef struct {
    uint8_t *buf;
    size_t   len;
    size_t   cap;
} ZcsBuf;

typedef struct {
    ZcElfObj    *objs[ZCS_MAX_INPUTS];
    int          obj_count;

    ZcsSym      *syms;
    size_t       sym_count, sym_cap;

    ZcOutSec     outsec[ZCS_OUT_COUNT];
    ZcsSecMap   *map;
    size_t       map_count, map_cap;

    ZcsGotEntry *got;
    size_t       got_count, got_cap;

    ZcsRelaEntry *rela;
    size_t        rela_count, rela_cap;

    ZcsDynSymItem *dynsym_items; /* [1..dynsym_count-1], index 0 is STN_UNDEF */
    size_t         dynsym_count; /* includes index 0 */
    uint32_t       gnu_symoffset;
    uint32_t       gnu_nbuckets;

    ZcsBuf       dynstr;
    ZcsBuf       gnu_hash_buf;
    ZcsBuf       sysv_hash_buf;
    ZcsBuf       dynsym_buf;
    ZcsBuf       rela_buf;
    ZcsBuf       dynamic_buf;
    ZcsBuf       got_buf;

    /* Output section VMAs and section-header indices */
    uint64_t     vma_gnu_hash, vma_sysv_hash, vma_dynsym, vma_dynstr;
    uint64_t     vma_rela_dyn, vma_dynamic, vma_got;
    uint64_t     rx_end, rw_start, rw_filesz, rw_memsz, rw_align;
    uint16_t     sh_text, sh_rodata, sh_init_array, sh_fini_array;
    uint16_t     sh_data, sh_bss, sh_dynsym, sh_dynstr, sh_dynamic;

    uint32_t     soname_off;
    uint32_t    *needed_offs;
    int          needed_count;

    bool         allow_undefined;
} ZcsLink;

static uint64_t zcs_align_up(uint64_t v, uint64_t a) {
    if (a <= 1) return v;
    return (v + a - 1) & ~(a - 1);
}

static bool zcs_pow2(uint64_t v) {
    return v != 0 && (v & (v - 1)) == 0;
}

static void zcs_put16(uint8_t **p, uint16_t v) {
    (*p)[0] = (uint8_t)(v & 0xffu);
    (*p)[1] = (uint8_t)((v >> 8) & 0xffu);
    *p += 2;
}

static void zcs_put32(uint8_t **p, uint32_t v) {
    for (int i = 0; i < 4; i++) (*p)[i] = (uint8_t)((v >> (8 * i)) & 0xffu);
    *p += 4;
}

static void zcs_put64(uint8_t **p, uint64_t v) {
    for (int i = 0; i < 8; i++) (*p)[i] = (uint8_t)((v >> (8 * i)) & 0xffu);
    *p += 8;
}

static int zcs_buf_reserve(ZcsBuf *b, size_t extra) {
    if (b->len + extra <= b->cap) return 0;
    size_t nc = b->cap ? b->cap : 256;
    while (nc < b->len + extra) nc *= 2;
    uint8_t *nb = realloc(b->buf, nc);
    if (!nb) return -1;
    b->buf = nb;
    b->cap = nc;
    return 0;
}

static int zcs_buf_append(ZcsBuf *b, const void *data, size_t n) {
    if (zcs_buf_reserve(b, n) != 0) return -1;
    if (n > 0) memcpy(b->buf + b->len, data, n);
    b->len += n;
    return 0;
}

static int zcs_buf_put32(ZcsBuf *b, uint32_t v) {
    uint8_t tmp[4];
    uint8_t *p = tmp;
    zcs_put32(&p, v);
    return zcs_buf_append(b, tmp, 4);
}

static int zcs_buf_put64(ZcsBuf *b, uint64_t v) {
    uint8_t tmp[8];
    uint8_t *p = tmp;
    zcs_put64(&p, v);
    return zcs_buf_append(b, tmp, 8);
}

static uint32_t zcs_strtab_add(ZcsBuf *b, const char *s) {
    if (b->len == 0) {
        uint8_t nul = 0;
        if (zcs_buf_append(b, &nul, 1) != 0) return 0;
    }
    if (!s || !s[0]) return 0;
    uint32_t off = (uint32_t)b->len;
    if (zcs_buf_append(b, s, strlen(s) + 1) != 0) return 0;
    return off;
}

static uint32_t zcs_gnu_hash(const char *s) {
    uint32_t h = 5381u;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h = (h << 5) + h + *p;
    }
    return h;
}

static uint32_t zcs_sysv_hash(const char *s) {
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
static uint8_t zcs_merge_vis(uint8_t a, uint8_t b) {
    static const uint8_t rank[4] = { 0, 3, 2, 1 }; /* DEF=0, INT=3, HID=2, PROT=1 */
    a &= 3u;
    b &= 3u;
    return rank[b] > rank[a] ? b : a;
}

static int zcs_find_sym(const ZcsLink *L, const char *name) {
    for (size_t i = 0; i < L->sym_count; i++) {
        if (strcmp(L->syms[i].name, name) == 0) return (int)i;
    }
    return -1;
}

static int zcs_get_or_add_sym(ZcsLink *L, const char *name) {
    int idx = zcs_find_sym(L, name);
    if (idx >= 0) return idx;
    if (L->sym_count >= L->sym_cap) {
        size_t nc = L->sym_cap ? L->sym_cap * 2 : 256;
        ZcsSym *ns = realloc(L->syms, nc * sizeof(*ns));
        if (!ns) return -1;
        L->syms = ns;
        L->sym_cap = nc;
    }
    ZcsSym *s = &L->syms[L->sym_count];
    memset(s, 0, sizeof(*s));
    snprintf(s->name, sizeof(s->name), "%s", name);
    s->obj = -1;
    s->sym = -1;
    s->bind = ZCS_STB_GLOBAL;
    s->vis = ZCS_STV_DEFAULT;
    return (int)(L->sym_count++);
}

static int zcs_register_obj_syms(ZcsLink *L, int oi, char *err, size_t errsz) {
    const ZcSection *st = zc_elf_symtab(L->objs[oi]);
    if (!st) return 0;
    for (size_t si = 1; si < st->sym_count; si++) {
        const ZcSymbol *sym = &st->syms[si];
        if (sym->bind == ZCS_STB_LOCAL || !sym->name || !sym->name[0]) continue;
        int gidx = zcs_get_or_add_sym(L, sym->name);
        if (gidx < 0) {
            snprintf(err, errsz, "out of memory registering symbol '%s'", sym->name);
            return -1;
        }
        ZcsSym *g = &L->syms[gidx];
        g->vis = zcs_merge_vis(g->vis, sym->other & 3u);
        if (sym->shndx == ZCS_SHN_UNDEF) {
            if (g->obj < 0 && !g->is_common && sym->bind == ZCS_STB_WEAK) {
                g->bind = ZCS_STB_WEAK;
            }
            continue;
        }
        if (sym->shndx == ZCS_SHN_COMMON) {
            uint64_t al = sym->value ? sym->value : 1;
            if (!zcs_pow2(al) || al > ZCS_MAX_ALIGN) {
                snprintf(err, errsz, "invalid COMMON alignment for '%s'", sym->name);
                return -1;
            }
            if (g->obj < 0) {
                g->is_common = true;
                if (al > g->common_align) g->common_align = al;
                if (sym->size > g->size) g->size = sym->size;
                g->stype = ZCS_STT_OBJECT;
                g->bind = sym->bind;
            }
            continue;
        }
        /* Defined symbol */
        bool inc_weak = (sym->bind == ZCS_STB_WEAK);
        if (g->obj >= 0) {
            bool cur_weak = (g->bind == ZCS_STB_WEAK);
            if (!cur_weak && !inc_weak) {
                snprintf(err, errsz, "multiple definition of `%s'", sym->name);
                return -1;
            }
            if (!cur_weak && inc_weak) continue;
            if (cur_weak && inc_weak) continue;
        }
        g->obj = oi;
        g->sym = (int)si;
        g->is_common = false;
        g->bind = sym->bind;
        g->stype = sym->type;
        g->size = sym->size;
    }
    return 0;
}

static int zcs_load_object(ZcsLink *L, const char *path, char *err, size_t errsz) {
    if (L->obj_count >= ZCS_MAX_INPUTS) {
        snprintf(err, errsz, "too many input objects (max %d)", ZCS_MAX_INPUTS);
        return -1;
    }
    ZcElfObj *o = calloc(1, sizeof(*o));
    if (!o) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    if (zc_elf_obj_load(path, o, err, errsz) != 0) {
        free(o);
        return -1;
    }
    if (o->machine != ZCS_EM_X86_64 || o->is_32) {
        snprintf(err, errsz, "%s: own-linker shared library supports x86-64 ELF64 only", path);
        zc_elf_obj_free(o);
        free(o);
        return -1;
    }
    int oi = L->obj_count++;
    L->objs[oi] = o;
    return zcs_register_obj_syms(L, oi, err, errsz);
}

static int zcs_extract_archives(ZcsLink *L, const char *const *archives, int archive_count,
                                char *err, size_t errsz) {
    if (archive_count <= 0) return 0;
    ZcAr *ars = calloc((size_t)archive_count, sizeof(*ars));
    uint8_t **used = calloc((size_t)archive_count, sizeof(*used));
    if (!ars || !used) {
        free(ars); free(used);
        snprintf(err, errsz, "out of memory loading archives");
        return -1;
    }
    int rc = -1;
    for (int a = 0; a < archive_count; a++) {
        if (zc_ar_open(archives[a], &ars[a], err, errsz) != 0) goto cleanup;
        if (ars[a].member_count > 0) {
            used[a] = calloc(ars[a].member_count, 1);
            if (!used[a]) {
                snprintf(err, errsz, "out of memory");
                goto cleanup;
            }
        }
    }
    bool progress = true;
    while (progress) {
        progress = false;
        for (int a = 0; a < archive_count; a++) {
            for (size_t m = 0; m < ars[a].member_count; m++) {
                if (used[a][m]) continue;
                const ZcArMember *mem = &ars[a].members[m];
                if (mem->size < 16 || memcmp(mem->data, "\x7f""ELF", 4) != 0) {
                    used[a][m] = 1;
                    continue;
                }
                ZcElfObj probe;
                memset(&probe, 0, sizeof(probe));
                char perr[256];
                if (zc_elf_obj_load_mem(mem->data, mem->size, mem->name,
                                        &probe, perr, sizeof(perr)) != 0) {
                    used[a][m] = 1;
                    continue;
                }
                bool needed = false;
                const ZcSection *st = zc_elf_symtab(&probe);
                if (st && probe.machine == ZCS_EM_X86_64 && !probe.is_32) {
                    for (size_t si = 1; si < st->sym_count; si++) {
                        const ZcSymbol *sym = &st->syms[si];
                        if (sym->bind == ZCS_STB_LOCAL || sym->shndx == ZCS_SHN_UNDEF) continue;
                        if (!sym->name || !sym->name[0]) continue;
                        int gidx = zcs_find_sym(L, sym->name);
                        if (gidx >= 0 && L->syms[gidx].obj < 0 && !L->syms[gidx].is_common) {
                            needed = true;
                            break;
                        }
                    }
                }
                if (!needed) {
                    zc_elf_obj_free(&probe);
                    continue;
                }
                if (L->obj_count >= ZCS_MAX_INPUTS) {
                    zc_elf_obj_free(&probe);
                    snprintf(err, errsz, "too many extracted archive members");
                    goto cleanup;
                }
                ZcElfObj *kept = malloc(sizeof(*kept));
                if (!kept) {
                    zc_elf_obj_free(&probe);
                    snprintf(err, errsz, "out of memory");
                    goto cleanup;
                }
                *kept = probe;
                int oi = L->obj_count++;
                L->objs[oi] = kept;
                used[a][m] = 1;
                if (zcs_register_obj_syms(L, oi, err, errsz) != 0) goto cleanup;
                progress = true;
            }
        }
    }
    rc = 0;
cleanup:
    for (int a = 0; a < archive_count; a++) {
        zc_ar_free(&ars[a]);
        free(used[a]);
    }
    free(ars);
    free(used);
    return rc;
}

/* Classify an input alloc section into one of ZCS_OUT_*. */
static int zcs_classify_sec(const ZcSection *sec, uint32_t *prio_out) {
    if (prio_out) *prio_out = 65536u;
    if (sec->type == ZCS_SHT_INIT_ARRAY || strncmp(sec->name, ".init_array", 11) == 0) {
        const char *suf = sec->name + 11;
        if (suf[0] == '.' && suf[1] && prio_out) *prio_out = (uint32_t)strtoul(suf + 1, NULL, 10);
        return ZCS_OUT_INIT_ARRAY;
    }
    if (sec->type == ZCS_SHT_FINI_ARRAY || strncmp(sec->name, ".fini_array", 11) == 0) {
        const char *suf = sec->name + 11;
        if (suf[0] == '.' && suf[1] && prio_out) *prio_out = (uint32_t)strtoul(suf + 1, NULL, 10);
        return ZCS_OUT_FINI_ARRAY;
    }
    if (sec->type == ZCS_SHT_NOBITS || strncmp(sec->name, ".bss", 4) == 0) return ZCS_OUT_BSS;
    if ((sec->flags & ZCS_SHF_EXECINSTR) || strncmp(sec->name, ".text", 5) == 0) return ZCS_OUT_TEXT;
    if ((sec->flags & ZCS_SHF_WRITE) || strncmp(sec->name, ".data", 5) == 0) return ZCS_OUT_DATA;
    return ZCS_OUT_RODATA;
}

static int zcs_map_add(ZcsLink *L, int oi, uint32_t si, int out_kind, uint64_t out_off) {
    if (L->map_count >= L->map_cap) {
        size_t nc = L->map_cap ? L->map_cap * 2 : 64;
        ZcsSecMap *nm = realloc(L->map, nc * sizeof(*nm));
        if (!nm) return -1;
        L->map = nm;
        L->map_cap = nc;
    }
    L->map[L->map_count++] = (ZcsSecMap){ oi, si, out_kind, out_off };
    return 0;
}

static const ZcsSecMap *zcs_map_find(const ZcsLink *L, int oi, uint32_t si) {
    for (size_t i = 0; i < L->map_count; i++) {
        if (L->map[i].obj == oi && L->map[i].insec == si) return &L->map[i];
    }
    return NULL;
}

typedef struct {
    int      obj;
    uint32_t sec;
    uint32_t prio;
    size_t   order;
} ZcsArrItem;

static int zcs_arr_cmp(const void *a, const void *b) {
    const ZcsArrItem *x = a, *y = b;
    if (x->prio != y->prio) return x->prio < y->prio ? -1 : 1;
    return x->order < y->order ? -1 : (x->order > y->order ? 1 : 0);
}

static int zcs_place_one_sec(ZcsLink *L, int oi, uint32_t si, int out_kind,
                             char *err, size_t errsz) {
    const ZcElfObj *obj = L->objs[oi];
    const ZcSection *sec = &obj->secs[si];
    ZcOutSec *os = &L->outsec[out_kind];
    uint64_t al = sec->addralign ? sec->addralign : 1;
    if (!zcs_pow2(al) || al > ZCS_MAX_ALIGN) {
        snprintf(err, errsz, "%s:%s: invalid section alignment", obj->path, sec->name);
        return -1;
    }
    if (al > os->max_align) os->max_align = al;
    uint64_t off = zcs_align_up(os->cursor, al);
    if (out_kind == ZCS_OUT_BSS) {
        if (outsec_nobits_extend(os, off + sec->size) != 0) {
            snprintf(err, errsz, "out of memory placing .bss");
            return -1;
        }
    } else {
        if (outsec_zero_extend(os, off) != 0) {
            snprintf(err, errsz, "out of memory aligning %s", sec->name);
            return -1;
        }
        if (sec->size > 0) {
            if (sec->offset + sec->size > obj->size) {
                snprintf(err, errsz, "%s:%s: truncated section", obj->path, sec->name);
                return -1;
            }
            if (outsec_add(os, obj->data + sec->offset, (size_t)sec->size) != 0) {
                snprintf(err, errsz, "out of memory copying %s", sec->name);
                return -1;
            }
        }
    }
    return zcs_map_add(L, oi, si, out_kind, off);
}

static int zcs_merge_sections(ZcsLink *L, char *err, size_t errsz) {
    static const char *names[ZCS_OUT_COUNT] = {
        ".text", ".rodata", ".init_array", ".fini_array", ".data", ".bss"
    };
    for (int k = 0; k < ZCS_OUT_COUNT; k++) {
        snprintf(L->outsec[k].name, sizeof(L->outsec[k].name), "%s", names[k]);
        L->outsec[k].exec = (k == ZCS_OUT_TEXT);
        L->outsec[k].write = (k >= ZCS_OUT_INIT_ARRAY);
        L->outsec[k].nobits = (k == ZCS_OUT_BSS);
        L->outsec[k].max_align = (k == ZCS_OUT_TEXT) ? 16 : 8;
    }
    ZcsArrItem *arrs[2] = { NULL, NULL };
    size_t arr_n[2] = { 0, 0 }, arr_cap[2] = { 0, 0 };

    for (int oi = 0; oi < L->obj_count; oi++) {
        const ZcElfObj *obj = L->objs[oi];
        for (uint32_t si = 1; si < obj->shnum; si++) {
            const ZcSection *sec = &obj->secs[si];
            if (!(sec->flags & ZCS_SHF_ALLOC)) continue;
            if (sec->flags & ZCS_SHF_TLS) {
                snprintf(err, errsz,
                         "%s:%s: TLS sections in own-linker -shared are not supported yet",
                         obj->path, sec->name);
                free(arrs[0]); free(arrs[1]);
                return -1;
            }
            uint32_t prio = 65536u;
            int kind = zcs_classify_sec(sec, &prio);
            if (kind == ZCS_OUT_INIT_ARRAY || kind == ZCS_OUT_FINI_ARRAY) {
                int ai = (kind == ZCS_OUT_INIT_ARRAY) ? 0 : 1;
                if (arr_n[ai] >= arr_cap[ai]) {
                    size_t nc = arr_cap[ai] ? arr_cap[ai] * 2 : 8;
                    ZcsArrItem *na = realloc(arrs[ai], nc * sizeof(*na));
                    if (!na) {
                        free(arrs[0]); free(arrs[1]);
                        snprintf(err, errsz, "out of memory");
                        return -1;
                    }
                    arrs[ai] = na;
                    arr_cap[ai] = nc;
                }
                arrs[ai][arr_n[ai]] = (ZcsArrItem){ oi, si, prio, arr_n[ai] };
                arr_n[ai]++;
                continue;
            }
            if (zcs_place_one_sec(L, oi, si, kind, err, errsz) != 0) {
                free(arrs[0]); free(arrs[1]);
                return -1;
            }
        }
    }
    for (int ai = 0; ai < 2; ai++) {
        if (arr_n[ai] > 1) qsort(arrs[ai], arr_n[ai], sizeof(*arrs[ai]), zcs_arr_cmp);
        int kind = (ai == 0) ? ZCS_OUT_INIT_ARRAY : ZCS_OUT_FINI_ARRAY;
        for (size_t i = 0; i < arr_n[ai]; i++) {
            if (zcs_place_one_sec(L, arrs[ai][i].obj, arrs[ai][i].sec, kind, err, errsz) != 0) {
                free(arrs[0]); free(arrs[1]);
                return -1;
            }
        }
        free(arrs[ai]);
    }
    /* Allocate SHN_COMMON symbols in .bss */
    for (size_t i = 0; i < L->sym_count; i++) {
        ZcsSym *s = &L->syms[i];
        if (!s->is_common) continue;
        uint64_t al = s->common_align ? s->common_align : 1;
        ZcOutSec *bss = &L->outsec[ZCS_OUT_BSS];
        if (al > bss->max_align) bss->max_align = al;
        uint64_t off = zcs_align_up(bss->cursor, al);
        s->common_off = off;
        if (outsec_nobits_extend(bss, off + s->size) != 0) {
            snprintf(err, errsz, "out of memory allocating COMMON '%s'", s->name);
            return -1;
        }
    }
    for (int k = 0; k < ZCS_OUT_COUNT; k++) outsec_derive_and_freeze(&L->outsec[k]);
    return 0;
}

static int zcs_dyn_cmp(const void *a, const void *b) {
    const ZcsDynSymItem *x = a, *y = b;
    if (x->bucket != y->bucket) return x->bucket < y->bucket ? -1 : 1;
    if (x->hash != y->hash) return x->hash < y->hash ? -1 : 1;
    return x->sym_idx < y->sym_idx ? -1 : (x->sym_idx > y->sym_idx ? 1 : 0);
}

static int zcs_build_dynsym_and_hashes(ZcsLink *L, const ZcSharedLinkOpts *opts,
                                       char *err, size_t errsz) {
    /* 1. Count unhashed (undefined) and hashed (exported defined) dynamic symbols */
    size_t n_undef = 0, n_hashed = 0;
    for (size_t i = 0; i < L->sym_count; i++) {
        const ZcsSym *s = &L->syms[i];
        bool is_def = (s->obj >= 0 || s->is_common);
        if (!is_def) {
            if (!L->allow_undefined && s->bind != ZCS_STB_WEAK) {
                snprintf(err, errsz, "undefined reference to `%s'", s->name);
                return -1;
            }
            n_undef++;
        } else if (s->vis == ZCS_STV_DEFAULT || s->vis == ZCS_STV_PROTECTED) {
            n_hashed++;
        }
    }
    L->dynsym_count = 1 + n_undef + n_hashed;
    L->gnu_symoffset = (uint32_t)(1 + n_undef);
    L->gnu_nbuckets = n_hashed > 0 ? (uint32_t)n_hashed : 1u;

    L->dynsym_items = calloc(L->dynsym_count, sizeof(*L->dynsym_items));
    if (!L->dynsym_items) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }

    size_t ui = 1, hi = L->gnu_symoffset;
    for (size_t i = 0; i < L->sym_count; i++) {
        const ZcsSym *s = &L->syms[i];
        bool is_def = (s->obj >= 0 || s->is_common);
        if (!is_def) {
            L->dynsym_items[ui++] = (ZcsDynSymItem){ (uint32_t)i, 0, 0, 0 };
        } else if (s->vis == ZCS_STV_DEFAULT || s->vis == ZCS_STV_PROTECTED) {
            uint32_t h = zcs_gnu_hash(s->name);
            L->dynsym_items[hi++] = (ZcsDynSymItem){
                (uint32_t)i, h, h % L->gnu_nbuckets, 0
            };
        }
    }
    if (n_hashed > 1) {
        qsort(L->dynsym_items + L->gnu_symoffset, n_hashed,
              sizeof(*L->dynsym_items), zcs_dyn_cmp);
    }

    /* 2. Populate .dynstr and assign final dynsym_idx */
    (void)zcs_strtab_add(&L->dynstr, "");
    for (size_t i = 1; i < L->dynsym_count; i++) {
        uint32_t si = L->dynsym_items[i].sym_idx;
        L->syms[si].dynsym_idx = (uint32_t)i;
        L->dynsym_items[i].name_off = zcs_strtab_add(&L->dynstr, L->syms[si].name);
    }
    if (opts && opts->soname && opts->soname[0]) {
        L->soname_off = zcs_strtab_add(&L->dynstr, opts->soname);
    }
    if (opts && opts->needed_lib_count > 0 && opts->needed_libs) {
        L->needed_offs = calloc((size_t)opts->needed_lib_count, sizeof(uint32_t));
        if (!L->needed_offs) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        L->needed_count = opts->needed_lib_count;
        for (int i = 0; i < opts->needed_lib_count; i++) {
            L->needed_offs[i] = zcs_strtab_add(&L->dynstr, opts->needed_libs[i]);
        }
    }

    /* 3. Build .gnu.hash */
    uint32_t bloom_sz = 1u;
    while (bloom_sz * 32u < (uint32_t)n_hashed && bloom_sz < 1024u) bloom_sz *= 2u;
    uint32_t bloom_shift = 6u;
    uint64_t *bloom = calloc(bloom_sz, sizeof(uint64_t));
    uint32_t *buckets = calloc(L->gnu_nbuckets, sizeof(uint32_t));
    uint32_t *chains = n_hashed ? calloc(n_hashed, sizeof(uint32_t)) : NULL;
    if (!bloom || !buckets || (n_hashed && !chains)) {
        free(bloom); free(buckets); free(chains);
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    for (size_t k = 0; k < n_hashed; k++) {
        const ZcsDynSymItem *it = &L->dynsym_items[L->gnu_symoffset + k];
        uint32_t h = it->hash;
        uint32_t b = it->bucket;
        bloom[(h / 64u) % bloom_sz] |=
            (1ULL << (h % 64u)) | (1ULL << ((h >> bloom_shift) % 64u));
        if (buckets[b] == 0) buckets[b] = (uint32_t)(L->gnu_symoffset + k);
        uint32_t cval = h & ~1u;
        bool is_last = (k + 1 == n_hashed) ||
                       (L->dynsym_items[L->gnu_symoffset + k + 1].bucket != b);
        if (is_last) cval |= 1u;
        chains[k] = cval;
    }
    zcs_buf_put32(&L->gnu_hash_buf, L->gnu_nbuckets);
    zcs_buf_put32(&L->gnu_hash_buf, L->gnu_symoffset);
    zcs_buf_put32(&L->gnu_hash_buf, bloom_sz);
    zcs_buf_put32(&L->gnu_hash_buf, bloom_shift);
    for (uint32_t i = 0; i < bloom_sz; i++) zcs_buf_put64(&L->gnu_hash_buf, bloom[i]);
    for (uint32_t i = 0; i < L->gnu_nbuckets; i++) zcs_buf_put32(&L->gnu_hash_buf, buckets[i]);
    for (size_t k = 0; k < n_hashed; k++) zcs_buf_put32(&L->gnu_hash_buf, chains[k]);
    free(bloom); free(buckets); free(chains);

    /* 4. Build SysV .hash (ensures dynlink.c gets symtab_count directly from DT_HASH) */
    uint32_t s_nbuck = L->dynsym_count > 1 ? (uint32_t)L->dynsym_count : 1u;
    uint32_t s_nchain = (uint32_t)L->dynsym_count;
    uint32_t *sb = calloc(s_nbuck, sizeof(uint32_t));
    uint32_t *sc = calloc(s_nchain, sizeof(uint32_t));
    if (!sb || !sc) {
        free(sb); free(sc);
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    for (size_t i = L->gnu_symoffset; i < L->dynsym_count; i++) {
        uint32_t h = zcs_sysv_hash(L->syms[L->dynsym_items[i].sym_idx].name) % s_nbuck;
        sc[i] = sb[h];
        sb[h] = (uint32_t)i;
    }
    zcs_buf_put32(&L->sysv_hash_buf, s_nbuck);
    zcs_buf_put32(&L->sysv_hash_buf, s_nchain);
    for (uint32_t i = 0; i < s_nbuck; i++) zcs_buf_put32(&L->sysv_hash_buf, sb[i]);
    for (uint32_t i = 0; i < s_nchain; i++) zcs_buf_put32(&L->sysv_hash_buf, sc[i]);
    free(sb); free(sc);
    return 0;
}

static int zcs_got_intern(ZcsLink *L, bool is_local, int gsym_idx,
                          int obj_idx, uint32_t lsym_idx) {
    for (size_t i = 0; i < L->got_count; i++) {
        const ZcsGotEntry *e = &L->got[i];
        if (e->is_local != is_local) continue;
        if (!is_local && e->gsym_idx == gsym_idx) return (int)i;
        if (is_local && e->obj_idx == obj_idx && e->lsym_idx == lsym_idx) return (int)i;
    }
    if (L->got_count >= L->got_cap) {
        size_t nc = L->got_cap ? L->got_cap * 2 : 32;
        ZcsGotEntry *ng = realloc(L->got, nc * sizeof(*ng));
        if (!ng) return -1;
        L->got = ng;
        L->got_cap = nc;
    }
    size_t idx = L->got_count++;
    L->got[idx] = (ZcsGotEntry){ is_local, gsym_idx, obj_idx, lsym_idx, idx * 8ULL };
    return (int)idx;
}

static int zcs_prescan_relocs(ZcsLink *L, size_t *rela_slots_out,
                              char *err, size_t errsz) {
    size_t data_relas = 0;
    for (int oi = 0; oi < L->obj_count; oi++) {
        ZcElfObj *obj = L->objs[oi];
        const ZcSection *st = zc_elf_symtab(obj);
        if (!st) continue;
        for (uint32_t si = 1; si < obj->shnum; si++) {
            const ZcSection *rsec = &obj->secs[si];
            if (rsec->type != ZCS_SHT_RELA || rsec->reloc_count == 0) continue;
            const ZcsSecMap *tmap = zcs_map_find(L, oi, rsec->info);
            if (!tmap) continue;
            bool target_writable = (tmap->out_kind >= ZCS_OUT_INIT_ARRAY);
            for (size_t ri = 0; ri < rsec->reloc_count; ri++) {
                const ZcReloc *rel = &rsec->relocs[ri];
                if (rel->type == ZCS_R_X86_64_NONE) continue;
                if (rel->sym >= st->sym_count) {
                    snprintf(err, errsz, "%s: out-of-range reloc symbol index", obj->path);
                    return -1;
                }
                const ZcSymbol *sym = &st->syms[rel->sym];
                int gidx = -1;
                bool is_local = (sym->bind == ZCS_STB_LOCAL);
                if (!is_local) {
                    gidx = zcs_find_sym(L, sym->name);
                    if (gidx < 0) {
                        snprintf(err, errsz, "%s: unresolved symbol `%s'", obj->path, sym->name);
                        return -1;
                    }
                }
                switch (rel->type) {
                case ZCS_R_X86_64_GOTPCREL:
                case ZCS_R_X86_64_GOTPCRELX:
                case ZCS_R_X86_64_REX_GOTPCRELX:
                    if (zcs_got_intern(L, is_local, gidx, oi, rel->sym) < 0) {
                        snprintf(err, errsz, "out of memory allocating GOT slot");
                        return -1;
                    }
                    break;
                case ZCS_R_X86_64_64:
                    if (!target_writable) {
                        snprintf(err, errsz,
                                 "%s: relocation R_X86_64_64 against `%s' in read-only "
                                 "section cannot be used when making a shared object; "
                                 "recompile with -fPIC",
                                 obj->path, sym->name ? sym->name : "(local)");
                        return -1;
                    }
                    data_relas++;
                    break;
                case ZCS_R_X86_64_PC32:
                case ZCS_R_X86_64_PLT32:
                case ZCS_R_X86_64_PC64:
                    break;
                case ZCS_R_X86_64_32:
                case ZCS_R_X86_64_32S:
                    snprintf(err, errsz,
                             "%s: relocation R_X86_64_32(S) against `%s' cannot be used "
                             "when making a shared object; recompile with -fPIC",
                             obj->path, sym->name ? sym->name : "(local)");
                    return -1;
                default:
                    snprintf(err, errsz,
                             "%s: unsupported x86-64 relocation type %u in own-linker -shared",
                             obj->path, rel->type);
                    return -1;
                }
            }
        }
    }
    *rela_slots_out = L->got_count + data_relas;
    return 0;
}

static size_t zcs_dynamic_entry_count(const ZcsLink *L, size_t rela_slots) {
    size_t n = 0;
    n += (size_t)L->needed_count;                  /* DT_NEEDED */
    if (L->soname_off) n++;                        /* DT_SONAME */
    if (L->outsec[ZCS_OUT_INIT_ARRAY].size) n += 2;/* DT_INIT_ARRAY + SZ */
    if (L->outsec[ZCS_OUT_FINI_ARRAY].size) n += 2;/* DT_FINI_ARRAY + SZ */
    n += 6; /* DT_HASH, DT_GNU_HASH, DT_STRTAB, DT_SYMTAB, DT_STRSZ, DT_SYMENT */
    if (rela_slots > 0) n += 4; /* DT_RELA, DT_RELASZ, DT_RELAENT, DT_RELACOUNT */
    n += 3; /* DT_FLAGS, DT_FLAGS_1, DT_NULL */
    return n;
}

static uint64_t zcs_local_sym_vma(const ZcsLink *L, int oi, uint32_t sym_idx, bool *ok) {
    ZcElfObj *obj = L->objs[oi];
    const ZcSection *st = zc_elf_symtab(obj);
    const ZcSymbol *sym = &st->syms[sym_idx];
    if (sym->shndx == ZCS_SHN_ABS) { *ok = true; return sym->value; }
    const ZcsSecMap *m = zcs_map_find(L, oi, sym->shndx);
    if (!m) { *ok = false; return 0; }
    *ok = true;
    return L->outsec[m->out_kind].vma + m->out_off + sym->value;
}

static int zcs_rela_add(ZcsLink *L, uint64_t off, uint32_t sym_idx, uint32_t type, int64_t addend) {
    if (L->rela_count >= L->rela_cap) {
        size_t nc = L->rela_cap ? L->rela_cap * 2 : 32;
        ZcsRelaEntry *nr = realloc(L->rela, nc * sizeof(*nr));
        if (!nr) return -1;
        L->rela = nr;
        L->rela_cap = nc;
    }
    uint64_t info = ((uint64_t)sym_idx << 32) | (uint64_t)type;
    L->rela[L->rela_count++] = (ZcsRelaEntry){ off, info, addend };
    return 0;
}

/* Sort R_X86_64_RELATIVE entries first so DT_RELACOUNT is exact. */
static int zcs_rela_cmp(const void *a, const void *b) {
    const ZcsRelaEntry *x = a, *y = b;
    int xr = ((uint32_t)x->r_info == ZCS_R_X86_64_RELATIVE) ? 0 : 1;
    int yr = ((uint32_t)y->r_info == ZCS_R_X86_64_RELATIVE) ? 0 : 1;
    if (xr != yr) return xr - yr;
    return x->r_offset < y->r_offset ? -1 : (x->r_offset > y->r_offset ? 1 : 0);
}

static void zcs_assign_layout(ZcsLink *L, size_t rela_slots) {
    /* PT_LOAD #0 (PF_R | PF_X): Ehdr (64) + 4 Phdrs (224) = 0x120 */
    uint64_t cur = 64ULL + 4ULL * 56ULL;

    cur = zcs_align_up(cur, 8); L->vma_gnu_hash = cur; cur += L->gnu_hash_buf.len;
    cur = zcs_align_up(cur, 4); L->vma_sysv_hash = cur; cur += L->sysv_hash_buf.len;
    cur = zcs_align_up(cur, 8); L->vma_dynsym = cur; cur += L->dynsym_count * 24ULL;
    L->vma_dynstr = cur; cur += L->dynstr.len;
    cur = zcs_align_up(cur, 8); L->vma_rela_dyn = cur; cur += rela_slots * 24ULL;

    cur = zcs_align_up(cur, L->outsec[ZCS_OUT_TEXT].max_align);
    L->outsec[ZCS_OUT_TEXT].vma = cur;
    cur += L->outsec[ZCS_OUT_TEXT].size;

    if (L->outsec[ZCS_OUT_RODATA].size > 0) {
        cur = zcs_align_up(cur, L->outsec[ZCS_OUT_RODATA].max_align);
        L->outsec[ZCS_OUT_RODATA].vma = cur;
        cur += L->outsec[ZCS_OUT_RODATA].size;
    }
    L->rx_end = cur;

    /* PT_LOAD #1 (PF_R | PF_W): strict page boundary after RX */
    uint64_t rw_al = ZCS_PAGE;
    for (int k = ZCS_OUT_INIT_ARRAY; k < ZCS_OUT_COUNT; k++) {
        if (L->outsec[k].max_align > rw_al) rw_al = L->outsec[k].max_align;
    }
    L->rw_align = rw_al;
    L->rw_start = zcs_align_up(L->rx_end, rw_al);
    cur = L->rw_start;

    if (L->outsec[ZCS_OUT_INIT_ARRAY].size > 0) {
        cur = zcs_align_up(cur, 8);
        L->outsec[ZCS_OUT_INIT_ARRAY].vma = cur;
        cur += L->outsec[ZCS_OUT_INIT_ARRAY].size;
    }
    if (L->outsec[ZCS_OUT_FINI_ARRAY].size > 0) {
        cur = zcs_align_up(cur, 8);
        L->outsec[ZCS_OUT_FINI_ARRAY].vma = cur;
        cur += L->outsec[ZCS_OUT_FINI_ARRAY].size;
    }
    cur = zcs_align_up(cur, 8);
    L->vma_dynamic = cur;
    cur += zcs_dynamic_entry_count(L, rela_slots) * 16ULL;

    cur = zcs_align_up(cur, 8);
    L->vma_got = cur;
    cur += L->got_count * 8ULL;

    if (L->outsec[ZCS_OUT_DATA].size > 0) {
        cur = zcs_align_up(cur, L->outsec[ZCS_OUT_DATA].max_align);
        L->outsec[ZCS_OUT_DATA].vma = cur;
        cur += L->outsec[ZCS_OUT_DATA].size;
    }
    L->rw_filesz = cur - L->rw_start;

    if (L->outsec[ZCS_OUT_BSS].memsz > 0) {
        cur = zcs_align_up(cur, L->outsec[ZCS_OUT_BSS].max_align);
        L->outsec[ZCS_OUT_BSS].vma = cur;
        cur += L->outsec[ZCS_OUT_BSS].memsz;
    }
    L->rw_memsz = cur - L->rw_start;
}

static int zcs_finalize_syms_and_relocs(ZcsLink *L, char *err, size_t errsz) {
    /* 1. Compute final VMA and output section index for every global symbol */
    for (size_t i = 0; i < L->sym_count; i++) {
        ZcsSym *g = &L->syms[i];
        if (g->is_common) {
            g->vma = L->outsec[ZCS_OUT_BSS].vma + g->common_off;
            g->out_shndx = L->sh_bss;
            continue;
        }
        if (g->obj < 0) {
            g->vma = 0;
            g->out_shndx = ZCS_SHN_UNDEF;
            continue;
        }
        const ZcSection *st = zc_elf_symtab(L->objs[g->obj]);
        const ZcSymbol *sym = &st->syms[g->sym];
        if (sym->shndx == ZCS_SHN_ABS) {
            g->vma = sym->value;
            g->out_shndx = ZCS_SHN_ABS;
            continue;
        }
        const ZcsSecMap *m = zcs_map_find(L, g->obj, sym->shndx);
        if (!m) {
            snprintf(err, errsz, "symbol `%s' in unmapped section", g->name);
            return -1;
        }
        g->vma = L->outsec[m->out_kind].vma + m->out_off + sym->value;
        switch (m->out_kind) {
        case ZCS_OUT_TEXT:       g->out_shndx = L->sh_text; break;
        case ZCS_OUT_RODATA:     g->out_shndx = L->sh_rodata; break;
        case ZCS_OUT_INIT_ARRAY: g->out_shndx = L->sh_init_array; break;
        case ZCS_OUT_FINI_ARRAY: g->out_shndx = L->sh_fini_array; break;
        case ZCS_OUT_DATA:       g->out_shndx = L->sh_data; break;
        case ZCS_OUT_BSS:        g->out_shndx = L->sh_bss; break;
        default:                 g->out_shndx = ZCS_SHN_ABS; break;
        }
    }

    /* 2. Emit .got relocations (GLOB_DAT for dynamic symbols, RELATIVE for local/hidden) */
    if (L->got_count > 0) {
        if (zcs_buf_reserve(&L->got_buf, L->got_count * 8) != 0) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        memset(L->got_buf.buf, 0, L->got_count * 8);
        L->got_buf.len = L->got_count * 8;
        for (size_t i = 0; i < L->got_count; i++) {
            const ZcsGotEntry *ge = &L->got[i];
            uint64_t slot_vma = L->vma_got + ge->got_off;
            if (!ge->is_local && L->syms[ge->gsym_idx].dynsym_idx > 0) {
                if (zcs_rela_add(L, slot_vma, L->syms[ge->gsym_idx].dynsym_idx,
                                 ZCS_R_X86_64_GLOB_DAT, 0) != 0) return -1;
            } else {
                uint64_t tvma = 0;
                if (!ge->is_local) {
                    tvma = L->syms[ge->gsym_idx].vma;
                } else {
                    bool ok = false;
                    tvma = zcs_local_sym_vma(L, ge->obj_idx, ge->lsym_idx, &ok);
                    if (!ok) {
                        snprintf(err, errsz, "GOT reloc against unmapped local symbol");
                        return -1;
                    }
                }
                if (zcs_rela_add(L, slot_vma, 0, ZCS_R_X86_64_RELATIVE, (int64_t)tvma) != 0)
                    return -1;
            }
        }
    }

    /* 3. Apply section relocations */
    for (int oi = 0; oi < L->obj_count; oi++) {
        ZcElfObj *obj = L->objs[oi];
        const ZcSection *st = zc_elf_symtab(obj);
        if (!st) continue;
        for (uint32_t si = 1; si < obj->shnum; si++) {
            const ZcSection *rsec = &obj->secs[si];
            if (rsec->type != ZCS_SHT_RELA || rsec->reloc_count == 0) continue;
            const ZcsSecMap *tmap = zcs_map_find(L, oi, rsec->info);
            if (!tmap) continue;
            ZcOutSec *out = &L->outsec[tmap->out_kind];
            for (size_t ri = 0; ri < rsec->reloc_count; ri++) {
                const ZcReloc *rel = &rsec->relocs[ri];
                if (rel->type == ZCS_R_X86_64_NONE) continue;
                const ZcSymbol *sym = &st->syms[rel->sym];
                bool is_local = (sym->bind == ZCS_STB_LOCAL);
                int gidx = is_local ? -1 : zcs_find_sym(L, sym->name);
                uint64_t S = 0;
                uint32_t dsym = 0;
                if (is_local) {
                    bool ok = false;
                    S = zcs_local_sym_vma(L, oi, rel->sym, &ok);
                    if (!ok) {
                        snprintf(err, errsz, "%s: reloc against unmapped local sym", obj->path);
                        return -1;
                    }
                } else {
                    S = L->syms[gidx].vma;
                    dsym = L->syms[gidx].dynsym_idx;
                }
                uint64_t off = tmap->out_off + rel->offset;
                uint64_t P = out->vma + off;
                int64_t A = rel->addend;

                if (rel->type == ZCS_R_X86_64_GOTPCREL ||
                    rel->type == ZCS_R_X86_64_GOTPCRELX ||
                    rel->type == ZCS_R_X86_64_REX_GOTPCRELX) {
                    int gi = zcs_got_intern(L, is_local, gidx, oi, rel->sym);
                    uint64_t G = L->vma_got + L->got[gi].got_off;
                    int64_t disp = (int64_t)G + A - (int64_t)P;
                    if (disp < INT32_MIN || disp > INT32_MAX || off + 4 > out->size) {
                        snprintf(err, errsz, "%s: GOTPCREL displacement overflow", obj->path);
                        return -1;
                    }
                    int32_t d32 = (int32_t)disp;
                    memcpy(out->content + off, &d32, 4);
                } else if (rel->type == ZCS_R_X86_64_PC32 || rel->type == ZCS_R_X86_64_PLT32) {
                    if (!is_local && L->syms[gidx].obj < 0 && !L->syms[gidx].is_common) {
                        snprintf(err, errsz,
                                 "%s: undefined external call/ref `%s' (needs PLT)",
                                 obj->path, L->syms[gidx].name);
                        return -1;
                    }
                    int64_t disp = (int64_t)S + A - (int64_t)P;
                    if (disp < INT32_MIN || disp > INT32_MAX || off + 4 > out->size) {
                        snprintf(err, errsz, "%s: PC32/PLT32 displacement overflow", obj->path);
                        return -1;
                    }
                    int32_t d32 = (int32_t)disp;
                    memcpy(out->content + off, &d32, 4);
                } else if (rel->type == ZCS_R_X86_64_PC64) {
                    int64_t disp = (int64_t)S + A - (int64_t)P;
                    if (off + 8 > out->size) return -1;
                    memcpy(out->content + off, &disp, 8);
                } else if (rel->type == ZCS_R_X86_64_64) {
                    if (off + 8 > out->size) return -1;
                    uint64_t zero = 0;
                    memcpy(out->content + off, &zero, 8);
                    if (dsym > 0) {
                        if (zcs_rela_add(L, P, dsym, ZCS_R_X86_64_64, A) != 0) return -1;
                    } else {
                        if (zcs_rela_add(L, P, 0, ZCS_R_X86_64_RELATIVE, (int64_t)S + A) != 0)
                            return -1;
                    }
                }
            }
        }
    }

    if (L->rela_count > 1) qsort(L->rela, L->rela_count, sizeof(*L->rela), zcs_rela_cmp);
    return 0;
}

static int zcs_serialize_dyn_tables(ZcsLink *L, size_t rela_slots) {
    /* 1. .dynsym */
    uint8_t zero24[24] = {0};
    if (zcs_buf_append(&L->dynsym_buf, zero24, 24) != 0) return -1;
    for (size_t i = 1; i < L->dynsym_count; i++) {
        const ZcsDynSymItem *it = &L->dynsym_items[i];
        const ZcsSym *g = &L->syms[it->sym_idx];
        uint8_t rec[24];
        uint8_t *p = rec;
        zcs_put32(&p, it->name_off);
        *p++ = (uint8_t)((g->bind << 4) | (g->stype & 0xfu));
        *p++ = g->vis & 3u;
        zcs_put16(&p, g->out_shndx);
        zcs_put64(&p, g->vma);
        zcs_put64(&p, g->size);
        if (zcs_buf_append(&L->dynsym_buf, rec, 24) != 0) return -1;
    }

    /* 2. .rela.dyn */
    uint64_t relacount = 0;
    for (size_t i = 0; i < L->rela_count; i++) {
        if ((uint32_t)L->rela[i].r_info == ZCS_R_X86_64_RELATIVE) relacount++;
        zcs_buf_put64(&L->rela_buf, L->rela[i].r_offset);
        zcs_buf_put64(&L->rela_buf, L->rela[i].r_info);
        zcs_buf_put64(&L->rela_buf, (uint64_t)L->rela[i].r_addend);
    }

    /* 3. .dynamic */
    #define ADD_DYN(tag, val) do { \
        if (zcs_buf_put64(&L->dynamic_buf, (uint64_t)(tag)) != 0 || \
            zcs_buf_put64(&L->dynamic_buf, (uint64_t)(val)) != 0) return -1; \
    } while (0)

    for (int i = 0; i < L->needed_count; i++) ADD_DYN(ZCS_DT_NEEDED, L->needed_offs[i]);
    if (L->soname_off) ADD_DYN(ZCS_DT_SONAME, L->soname_off);
    if (L->outsec[ZCS_OUT_INIT_ARRAY].size > 0) {
        ADD_DYN(ZCS_DT_INIT_ARRAY, L->outsec[ZCS_OUT_INIT_ARRAY].vma);
        ADD_DYN(ZCS_DT_INIT_ARRAYSZ, L->outsec[ZCS_OUT_INIT_ARRAY].size);
    }
    if (L->outsec[ZCS_OUT_FINI_ARRAY].size > 0) {
        ADD_DYN(ZCS_DT_FINI_ARRAY, L->outsec[ZCS_OUT_FINI_ARRAY].vma);
        ADD_DYN(ZCS_DT_FINI_ARRAYSZ, L->outsec[ZCS_OUT_FINI_ARRAY].size);
    }
    ADD_DYN(ZCS_DT_HASH, L->vma_sysv_hash);
    ADD_DYN(ZCS_DT_GNU_HASH, L->vma_gnu_hash);
    ADD_DYN(ZCS_DT_STRTAB, L->vma_dynstr);
    ADD_DYN(ZCS_DT_SYMTAB, L->vma_dynsym);
    ADD_DYN(ZCS_DT_STRSZ, L->dynstr.len);
    ADD_DYN(ZCS_DT_SYMENT, 24ULL);
    if (rela_slots > 0) {
        ADD_DYN(ZCS_DT_RELA, L->vma_rela_dyn);
        ADD_DYN(ZCS_DT_RELASZ, L->rela_buf.len);
        ADD_DYN(ZCS_DT_RELAENT, 24ULL);
        ADD_DYN(ZCS_DT_RELACOUNT, relacount);
    }
    ADD_DYN(ZCS_DT_FLAGS, ZCS_DF_BIND_NOW);
    ADD_DYN(ZCS_DT_FLAGS_1, ZCS_DF_1_NOW);
    ADD_DYN(ZCS_DT_NULL, 0ULL);
    #undef ADD_DYN
    return 0;
}

typedef struct {
    const char *name;
    uint32_t    name_off;
    uint32_t    type;
    uint64_t    flags;
    uint64_t    addr;
    uint64_t    offset;
    uint64_t    size;
    uint32_t    link;
    uint32_t    info;
    uint64_t    addralign;
    uint64_t    entsize;
} ZcsShdrSpec;

static int zcs_write_elf(ZcsLink *L, const char *out_path, size_t rela_slots,
                         char *err, size_t errsz) {
    /* Build section header table specs */
    ZcsShdrSpec sh[20];
    memset(sh, 0, sizeof(sh));
    uint16_t nsh = 1; /* 0 = SHT_NULL */
    uint16_t sh_gnu_hash = nsh++;
    uint16_t sh_hash = nsh++;
    L->sh_dynsym = nsh++;
    L->sh_dynstr = nsh++;
    uint16_t sh_rela = (rela_slots > 0) ? nsh++ : 0;
    L->sh_text = nsh++;
    L->sh_rodata = (L->outsec[ZCS_OUT_RODATA].size > 0) ? nsh++ : 0;
    L->sh_init_array = (L->outsec[ZCS_OUT_INIT_ARRAY].size > 0) ? nsh++ : 0;
    L->sh_fini_array = (L->outsec[ZCS_OUT_FINI_ARRAY].size > 0) ? nsh++ : 0;
    L->sh_dynamic = nsh++;
    uint16_t sh_got = (L->got_count > 0) ? nsh++ : 0;
    L->sh_data = (L->outsec[ZCS_OUT_DATA].size > 0) ? nsh++ : 0;
    L->sh_bss = (L->outsec[ZCS_OUT_BSS].memsz > 0) ? nsh++ : 0;
    uint16_t sh_shstrtab = nsh++;

    if (zcs_finalize_syms_and_relocs(L, err, errsz) != 0) return -1;
    if (zcs_serialize_dyn_tables(L, rela_slots) != 0) {
        snprintf(err, errsz, "out of memory serializing dynamic tables");
        return -1;
    }

    ZcsBuf shstr = {0};
    (void)zcs_strtab_add(&shstr, "");

    #define SET_SH(idx, nm, ty, fl, ad, of, sz, lk, inf, al, es) do { \
        if (idx) { \
            sh[idx] = (ZcsShdrSpec){ nm, zcs_strtab_add(&shstr, nm), \
                ty, fl, ad, of, sz, lk, inf, al, es }; \
        } \
    } while (0)

    SET_SH(sh_gnu_hash, ".gnu.hash", ZCS_SHT_GNU_HASH, ZCS_SHF_ALLOC,
           L->vma_gnu_hash, L->vma_gnu_hash, L->gnu_hash_buf.len, L->sh_dynsym, 0, 8, 0);
    SET_SH(sh_hash, ".hash", ZCS_SHT_HASH, ZCS_SHF_ALLOC,
           L->vma_sysv_hash, L->vma_sysv_hash, L->sysv_hash_buf.len, L->sh_dynsym, 0, 4, 4);
    SET_SH(L->sh_dynsym, ".dynsym", ZCS_SHT_DYNSYM, ZCS_SHF_ALLOC,
           L->vma_dynsym, L->vma_dynsym, L->dynsym_buf.len, L->sh_dynstr, 1, 8, 24);
    SET_SH(L->sh_dynstr, ".dynstr", ZCS_SHT_STRTAB, ZCS_SHF_ALLOC,
           L->vma_dynstr, L->vma_dynstr, L->dynstr.len, 0, 0, 1, 0);
    SET_SH(sh_rela, ".rela.dyn", ZCS_SHT_RELA, ZCS_SHF_ALLOC,
           L->vma_rela_dyn, L->vma_rela_dyn, L->rela_buf.len, L->sh_dynsym, 0, 8, 24);
    SET_SH(L->sh_text, ".text", ZCS_SHT_PROGBITS, ZCS_SHF_ALLOC | ZCS_SHF_EXECINSTR,
           L->outsec[ZCS_OUT_TEXT].vma, L->outsec[ZCS_OUT_TEXT].vma,
           L->outsec[ZCS_OUT_TEXT].size, 0, 0, L->outsec[ZCS_OUT_TEXT].max_align, 0);
    SET_SH(L->sh_rodata, ".rodata", ZCS_SHT_PROGBITS, ZCS_SHF_ALLOC,
           L->outsec[ZCS_OUT_RODATA].vma, L->outsec[ZCS_OUT_RODATA].vma,
           L->outsec[ZCS_OUT_RODATA].size, 0, 0, L->outsec[ZCS_OUT_RODATA].max_align, 0);
    SET_SH(L->sh_init_array, ".init_array", ZCS_SHT_INIT_ARRAY, ZCS_SHF_ALLOC | ZCS_SHF_WRITE,
           L->outsec[ZCS_OUT_INIT_ARRAY].vma, L->outsec[ZCS_OUT_INIT_ARRAY].vma,
           L->outsec[ZCS_OUT_INIT_ARRAY].size, 0, 0, 8, 8);
    SET_SH(L->sh_fini_array, ".fini_array", ZCS_SHT_FINI_ARRAY, ZCS_SHF_ALLOC | ZCS_SHF_WRITE,
           L->outsec[ZCS_OUT_FINI_ARRAY].vma, L->outsec[ZCS_OUT_FINI_ARRAY].vma,
           L->outsec[ZCS_OUT_FINI_ARRAY].size, 0, 0, 8, 8);
    SET_SH(L->sh_dynamic, ".dynamic", ZCS_SHT_DYNAMIC, ZCS_SHF_ALLOC | ZCS_SHF_WRITE,
           L->vma_dynamic, L->vma_dynamic, L->dynamic_buf.len, L->sh_dynstr, 0, 8, 16);
    SET_SH(sh_got, ".got", ZCS_SHT_PROGBITS, ZCS_SHF_ALLOC | ZCS_SHF_WRITE,
           L->vma_got, L->vma_got, L->got_buf.len, 0, 0, 8, 8);
    SET_SH(L->sh_data, ".data", ZCS_SHT_PROGBITS, ZCS_SHF_ALLOC | ZCS_SHF_WRITE,
           L->outsec[ZCS_OUT_DATA].vma, L->outsec[ZCS_OUT_DATA].vma,
           L->outsec[ZCS_OUT_DATA].size, 0, 0, L->outsec[ZCS_OUT_DATA].max_align, 0);
    SET_SH(L->sh_bss, ".bss", ZCS_SHT_NOBITS, ZCS_SHF_ALLOC | ZCS_SHF_WRITE,
           L->outsec[ZCS_OUT_BSS].vma, L->rw_start + L->rw_filesz,
           L->outsec[ZCS_OUT_BSS].memsz, 0, 0, L->outsec[ZCS_OUT_BSS].max_align, 0);

    uint64_t shstr_off = L->rw_start + L->rw_filesz;
    SET_SH(sh_shstrtab, ".shstrtab", ZCS_SHT_STRTAB, 0, 0, shstr_off, shstr.len, 0, 0, 1, 0);
    #undef SET_SH

    uint64_t shoff = zcs_align_up(shstr_off + shstr.len, 8);
    uint64_t total_sz = shoff + (uint64_t)nsh * 64ULL;
    uint8_t *img = calloc(1, (size_t)total_sz);
    if (!img) {
        free(shstr.buf);
        snprintf(err, errsz, "out of memory allocating ELF image");
        return -1;
    }

    /* ELF64 header */
    uint8_t *p = img;
    p[0] = 0x7f; p[1] = 'E'; p[2] = 'L'; p[3] = 'F';
    p[4] = 2; p[5] = 1; p[6] = 1; p[7] = 0; p += 16;
    zcs_put16(&p, ZCS_ET_DYN);
    zcs_put16(&p, ZCS_EM_X86_64);
    zcs_put32(&p, 1);
    zcs_put64(&p, 0);           /* e_entry = 0 for shared library */
    zcs_put64(&p, 64);          /* e_phoff */
    zcs_put64(&p, shoff);       /* e_shoff */
    zcs_put32(&p, 0);           /* e_flags */
    zcs_put16(&p, 64);          /* e_ehsize */
    zcs_put16(&p, 56);          /* e_phentsize */
    zcs_put16(&p, 4);           /* e_phnum */
    zcs_put16(&p, 64);          /* e_shentsize */
    zcs_put16(&p, nsh);         /* e_shnum */
    zcs_put16(&p, sh_shstrtab); /* e_shstrndx */

    /* Program headers: PT_LOAD(RX), PT_LOAD(RW), PT_DYNAMIC, PT_GNU_STACK(RW) */
    #define PUT_PHDR(ty, fl, of, va, fs, ms, al) do { \
        zcs_put32(&p, ty); zcs_put32(&p, fl); zcs_put64(&p, of); \
        zcs_put64(&p, va); zcs_put64(&p, va); zcs_put64(&p, fs); \
        zcs_put64(&p, ms); zcs_put64(&p, al); \
    } while (0)
    PUT_PHDR(ZCS_PT_LOAD, ZCS_PF_R | ZCS_PF_X, 0, 0, L->rx_end, L->rx_end, ZCS_PAGE);
    PUT_PHDR(ZCS_PT_LOAD, ZCS_PF_R | ZCS_PF_W, L->rw_start, L->rw_start,
             L->rw_filesz, L->rw_memsz, L->rw_align);
    PUT_PHDR(ZCS_PT_DYNAMIC, ZCS_PF_R | ZCS_PF_W, L->vma_dynamic, L->vma_dynamic,
             L->dynamic_buf.len, L->dynamic_buf.len, 8);
    PUT_PHDR(ZCS_PT_GNU_STACK, ZCS_PF_R | ZCS_PF_W, 0, 0, 0, 0, 16);
    #undef PUT_PHDR

    /* Copy section payloads */
    if (L->gnu_hash_buf.len)  memcpy(img + L->vma_gnu_hash, L->gnu_hash_buf.buf, L->gnu_hash_buf.len);
    if (L->sysv_hash_buf.len) memcpy(img + L->vma_sysv_hash, L->sysv_hash_buf.buf, L->sysv_hash_buf.len);
    if (L->dynsym_buf.len)    memcpy(img + L->vma_dynsym, L->dynsym_buf.buf, L->dynsym_buf.len);
    if (L->dynstr.len)        memcpy(img + L->vma_dynstr, L->dynstr.buf, L->dynstr.len);
    if (L->rela_buf.len)      memcpy(img + L->vma_rela_dyn, L->rela_buf.buf, L->rela_buf.len);
    for (int k = 0; k < ZCS_OUT_BSS; k++) {
        if (L->outsec[k].size > 0) {
            memcpy(img + L->outsec[k].vma, L->outsec[k].content, (size_t)L->outsec[k].size);
        }
    }
    if (L->dynamic_buf.len) memcpy(img + L->vma_dynamic, L->dynamic_buf.buf, L->dynamic_buf.len);
    if (L->got_buf.len)     memcpy(img + L->vma_got, L->got_buf.buf, L->got_buf.len);
    if (shstr.len)          memcpy(img + shstr_off, shstr.buf, shstr.len);

    /* Section headers */
    p = img + shoff;
    for (uint16_t i = 0; i < nsh; i++) {
        zcs_put32(&p, sh[i].name_off);
        zcs_put32(&p, sh[i].type);
        zcs_put64(&p, sh[i].flags);
        zcs_put64(&p, sh[i].addr);
        zcs_put64(&p, sh[i].offset);
        zcs_put64(&p, sh[i].size);
        zcs_put32(&p, sh[i].link);
        zcs_put32(&p, sh[i].info);
        zcs_put64(&p, sh[i].addralign);
        zcs_put64(&p, sh[i].entsize);
    }

    FILE *f = fopen(out_path, "wb");
    if (!f) {
        free(img); free(shstr.buf);
        snprintf(err, errsz, "cannot open `%s' for writing", out_path);
        return -1;
    }
    bool ok = (fwrite(img, 1, (size_t)total_sz, f) == (size_t)total_sz);
    if (fclose(f) != 0) ok = false;
    free(img);
    free(shstr.buf);
    if (!ok) {
        snprintf(err, errsz, "short write to `%s'", out_path);
        return -1;
    }
    (void)chmod(out_path, 0755);
    return 0;
}

int zero_cc_link_shared(const char *out_path,
                        const char *const *objects, int object_count,
                        const char *const *archives, int archive_count,
                        const ZcSharedLinkOpts *opts,
                        char *err, size_t errsz) {
    if (object_count <= 0 && archive_count <= 0) {
        snprintf(err, errsz, "no input files to link");
        return -1;
    }
    ZcsLink *L = calloc(1, sizeof(*L));
    if (!L) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    L->allow_undefined = opts ? opts->allow_undefined : false;

    int rc = -1;
    size_t rela_slots = 0;
    for (int i = 0; i < object_count; i++) {
        if (zcs_load_object(L, objects[i], err, errsz) != 0) goto done;
    }
    if (archive_count > 0 && zcs_extract_archives(L, archives, archive_count, err, errsz) != 0) {
        goto done;
    }
    if (L->obj_count == 0) {
        snprintf(err, errsz, "no input objects for shared library");
        goto done;
    }
    if (zcs_merge_sections(L, err, errsz) != 0) goto done;
    if (zcs_build_dynsym_and_hashes(L, opts, err, errsz) != 0) goto done;
    if (zcs_prescan_relocs(L, &rela_slots, err, errsz) != 0) goto done;
    zcs_assign_layout(L, rela_slots);
    if (zcs_write_elf(L, out_path, rela_slots, err, errsz) != 0) goto done;
    rc = 0;

done:
    for (int i = 0; i < L->obj_count; i++) {
        zc_elf_obj_free(L->objs[i]);
        free(L->objs[i]);
    }
    for (int k = 0; k < ZCS_OUT_COUNT; k++) free(L->outsec[k].content);
    free(L->syms);
    free(L->map);
    free(L->got);
    free(L->rela);
    free(L->dynsym_items);
    free(L->dynstr.buf);
    free(L->gnu_hash_buf.buf);
    free(L->sysv_hash_buf.buf);
    free(L->dynsym_buf.buf);
    free(L->rela_buf.buf);
    free(L->dynamic_buf.buf);
    free(L->got_buf.buf);
    free(L->needed_offs);
    free(L);
    return rc;
}
