#ifndef ZERO_CC_LINKER_LINKER_SHARED_ISA_H
#define ZERO_CC_LINKER_LINKER_SHARED_ISA_H
/*
 * linker_shared_isa.h - ISA-specific prescan, PLT stub emission, and
 * relocation patching for ZeroCC's own-linker ELF64 ET_DYN builder
 * (x86-64, AArch64, RISC-V 64).
 */
#include "zero_cc/linker/linker_shared_internal.h"

static int zcs_find_sym(const ZcsLink *L, const char *name);
static const ZcsSecMap *zcs_map_find(const ZcsLink *L, int oi, uint32_t si);
static int zcs_got_intern(ZcsLink *L, bool is_local, int gsym_idx,
                          int obj_idx, uint32_t lsym_idx);
static int zcs_plt_intern(ZcsLink *L, int gsym_idx);
static uint64_t zcs_local_sym_vma(const ZcsLink *L, int oi, uint32_t sym_idx, bool *ok);
static int zcs_rela_add(ZcsLink *L, uint64_t off, uint32_t sym_idx, uint32_t type, int64_t addend);

static inline uint32_t zcs_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void zcs_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static int zcs_isa_prescan_reloc(ZcsLink *L, const ZcElfObj *obj, const ZcSymbol *sym,
                                 const ZcReloc *rel, int oi, int gidx,
                                 bool is_local, bool target_writable, int out_kind,
                                 size_t *data_relas, char *err, size_t errsz) {
    bool is_undef = (!is_local && L->syms[gidx].obj < 0 && !L->syms[gidx].is_common);
    if (L->machine == ZCS_EM_X86_64) {
        switch (rel->type) {
        case ZCS_R_X86_64_NONE:
            return 0;
        case ZCS_R_X86_64_GOTPCREL:
        case ZCS_R_X86_64_GOTPCRELX:
        case ZCS_R_X86_64_REX_GOTPCRELX:
            if (zcs_got_intern(L, is_local, gidx, oi, rel->sym) < 0) {
                snprintf(err, errsz, "out of memory allocating GOT slot");
                return -1;
            }
            return 0;
        case ZCS_R_X86_64_64:
            if (!target_writable) {
                snprintf(err, errsz,
                         "%s: relocation R_X86_64_64 against `%s' in read-only "
                         "section cannot be used when making a shared object; "
                         "recompile with -fPIC",
                         obj->path, sym->name ? sym->name : "(local)");
                return -1;
            }
            (*data_relas)++;
            return 0;
        case ZCS_R_X86_64_PC32:
        case ZCS_R_X86_64_PLT32:
            if (is_undef) {
                if (out_kind != ZCS_OUT_TEXT) {
                    snprintf(err, errsz,
                             "%s: PC32 relocation against undefined `%s' outside .text",
                             obj->path, L->syms[gidx].name);
                    return -1;
                }
                if (zcs_plt_intern(L, gidx) < 0) {
                    snprintf(err, errsz, "out of memory allocating PLT stub");
                    return -1;
                }
            }
            return 0;
        case ZCS_R_X86_64_PC64:
            return 0;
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
    } else if (L->machine == ZCS_EM_AARCH64) {
        switch (rel->type) {
        case ZCS_R_AARCH64_NONE:
            return 0;
        case ZCS_R_AARCH64_ADR_GOT_PAGE:
        case ZCS_R_AARCH64_LD64_GOT_LO12_NC:
            if (zcs_got_intern(L, is_local, gidx, oi, rel->sym) < 0) {
                snprintf(err, errsz, "out of memory allocating GOT slot");
                return -1;
            }
            return 0;
        case ZCS_R_AARCH64_ABS64:
            if (!target_writable) {
                snprintf(err, errsz,
                         "%s: relocation R_AARCH64_ABS64 against `%s' in read-only "
                         "section cannot be used when making a shared object; "
                         "recompile with -fPIC",
                         obj->path, sym->name ? sym->name : "(local)");
                return -1;
            }
            (*data_relas)++;
            return 0;
        case ZCS_R_AARCH64_CALL26:
        case ZCS_R_AARCH64_JUMP26:
            if (is_undef) {
                if (out_kind != ZCS_OUT_TEXT) {
                    snprintf(err, errsz,
                             "%s: CALL26/JUMP26 against undefined `%s' outside .text",
                             obj->path, L->syms[gidx].name);
                    return -1;
                }
                if (zcs_plt_intern(L, gidx) < 0) {
                    snprintf(err, errsz, "out of memory allocating PLT stub");
                    return -1;
                }
            }
            return 0;
        case ZCS_R_AARCH64_PREL64:
        case ZCS_R_AARCH64_PREL32:
        case ZCS_R_AARCH64_ADR_PREL_LO21:
        case ZCS_R_AARCH64_ADR_PREL_PG_HI21:
        case ZCS_R_AARCH64_ADD_ABS_LO12_NC:
        case ZCS_R_AARCH64_LDST8_ABS_LO12_NC:
        case ZCS_R_AARCH64_LDST16_ABS_LO12_NC:
        case ZCS_R_AARCH64_LDST32_ABS_LO12_NC:
        case ZCS_R_AARCH64_LDST64_ABS_LO12_NC:
        case ZCS_R_AARCH64_LDST128_ABS_LO12_NC:
        case ZCS_R_AARCH64_TSTBR14:
        case ZCS_R_AARCH64_CONDBR19:
            if (is_undef) {
                snprintf(err, errsz,
                         "%s: PC-relative relocation against undefined `%s'; "
                         "recompile with -fPIC",
                         obj->path, L->syms[gidx].name);
                return -1;
            }
            return 0;
        case ZCS_R_AARCH64_ABS32:
            snprintf(err, errsz,
                     "%s: relocation R_AARCH64_ABS32 against `%s' cannot be used "
                     "when making a shared object; recompile with -fPIC",
                     obj->path, sym->name ? sym->name : "(local)");
            return -1;
        default:
            snprintf(err, errsz,
                     "%s: unsupported AArch64 relocation type %u in own-linker -shared",
                     obj->path, rel->type);
            return -1;
        }
    } else if (L->machine == ZCS_EM_RISCV) {
        switch (rel->type) {
        case ZCS_R_RISCV_NONE:
        case ZCS_R_RISCV_ALIGN:
        case ZCS_R_RISCV_RELAX:
            return 0;
        case ZCS_R_RISCV_GOT_HI20:
            if (zcs_got_intern(L, is_local, gidx, oi, rel->sym) < 0) {
                snprintf(err, errsz, "out of memory allocating GOT slot");
                return -1;
            }
            return 0;
        case ZCS_R_RISCV_64:
            if (!target_writable) {
                snprintf(err, errsz,
                         "%s: relocation R_RISCV_64 against `%s' in read-only "
                         "section cannot be used when making a shared object; "
                         "recompile with -fPIC",
                         obj->path, sym->name ? sym->name : "(local)");
                return -1;
            }
            (*data_relas)++;
            return 0;
        case ZCS_R_RISCV_CALL:
        case ZCS_R_RISCV_CALL_PLT:
            if (is_undef) {
                if (out_kind != ZCS_OUT_TEXT) {
                    snprintf(err, errsz,
                             "%s: CALL/CALL_PLT against undefined `%s' outside .text",
                             obj->path, L->syms[gidx].name);
                    return -1;
                }
                if (zcs_plt_intern(L, gidx) < 0) {
                    snprintf(err, errsz, "out of memory allocating PLT stub");
                    return -1;
                }
            }
            return 0;
        case ZCS_R_RISCV_PCREL_HI20:
            if (is_undef) {
                snprintf(err, errsz,
                         "%s: PC-relative relocation against undefined `%s'; "
                         "recompile with -fPIC",
                         obj->path, L->syms[gidx].name);
                return -1;
            }
            return 0;
        case ZCS_R_RISCV_PCREL_LO12_I:
        case ZCS_R_RISCV_PCREL_LO12_S:
        case ZCS_R_RISCV_BRANCH:
        case ZCS_R_RISCV_JAL:
        case ZCS_R_RISCV_RVC_BRANCH:
        case ZCS_R_RISCV_RVC_JUMP:
        case ZCS_R_RISCV_ADD32:
        case ZCS_R_RISCV_SUB32:
        case ZCS_R_RISCV_ADD64:
        case ZCS_R_RISCV_SUB64:
            return 0;
        case ZCS_R_RISCV_32:
            snprintf(err, errsz,
                     "%s: relocation R_RISCV_32 against `%s' cannot be used "
                     "when making a shared object; recompile with -fPIC",
                     obj->path, sym->name ? sym->name : "(local)");
            return -1;
        default:
            snprintf(err, errsz,
                     "%s: unsupported RISC-V relocation type %u in own-linker -shared",
                     obj->path, rel->type);
            return -1;
        }
    }
    snprintf(err, errsz, "unsupported machine %u", (unsigned)L->machine);
    return -1;
}

static int zcs_isa_emit_plt_stub(ZcsLink *L, uint64_t stub_vma, uint64_t slot_vma,
                                 uint8_t stub[16], char *err, size_t errsz) {
    if (L->machine == ZCS_EM_X86_64) {
        int64_t disp = (int64_t)slot_vma - (int64_t)(stub_vma + 10ULL);
        if (disp < INT32_MIN || disp > INT32_MAX) {
            snprintf(err, errsz, "PLT stub displacement overflow");
            return -1;
        }
        int32_t d32 = (int32_t)disp;
        static const uint8_t tmpl[16] = {
            0xf3, 0x0f, 0x1e, 0xfa,             /* endbr64 */
            0xff, 0x25, 0, 0, 0, 0,             /* jmpq *disp32(%rip) */
            0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00  /* 6-byte nop */
        };
        memcpy(stub, tmpl, 16);
        memcpy(stub + 6, &d32, 4);
        return 0;
    } else if (L->machine == ZCS_EM_AARCH64) {
        int64_t page_diff = ((int64_t)((slot_vma & ~0xFFFULL) - (stub_vma & ~0xFFFULL))) >> 12;
        if (page_diff < -(1LL << 20) || page_diff >= (1LL << 20)) {
            snprintf(err, errsz, "AArch64 PLT stub page displacement overflow");
            return -1;
        }
        uint32_t imm21 = (uint32_t)page_diff & 0x1FFFFFU;
        uint32_t w0 = 0x90000010U | ((imm21 & 3U) << 29) | ((imm21 & 0x1FFFFCU) << 3); /* adrp x16, Page(slot) */
        uint32_t w1 = 0xF9400211U | ((uint32_t)((slot_vma & 0xFF8ULL) >> 3) << 10);    /* ldr x17, [x16, :lo12:slot] */
        uint32_t w2 = 0x91000210U | ((uint32_t)(slot_vma & 0xFFFULL) << 10);           /* add x16, x16, :lo12:slot */
        uint32_t w3 = 0xD61F0220U;                                                      /* br x17 */
        zcs_wr32(stub + 0, w0);
        zcs_wr32(stub + 4, w1);
        zcs_wr32(stub + 8, w2);
        zcs_wr32(stub + 12, w3);
        return 0;
    } else if (L->machine == ZCS_EM_RISCV) {
        int64_t delta = (int64_t)slot_vma - (int64_t)stub_vma;
        if (delta < INT32_MIN || delta > INT32_MAX) {
            snprintf(err, errsz, "RISC-V PLT stub displacement overflow");
            return -1;
        }
        int32_t hi = (int32_t)((delta + 0x800) >> 12);
        int32_t lo = (int32_t)(delta & 0xFFF);
        uint32_t w0 = 0x00000E17U | ((uint32_t)hi << 12);               /* auipc t3, hi */
        uint32_t w1 = 0x000E3E03U | (((uint32_t)lo & 0xFFFU) << 20);    /* ld t3, lo(t3) */
        uint32_t w2 = 0x000E0067U;                                      /* jr t3 */
        uint32_t w3 = 0x00000013U;                                      /* nop */
        zcs_wr32(stub + 0, w0);
        zcs_wr32(stub + 4, w1);
        zcs_wr32(stub + 8, w2);
        zcs_wr32(stub + 12, w3);
        return 0;
    }
    snprintf(err, errsz, "unsupported machine %u for PLT", (unsigned)L->machine);
    return -1;
}

static int zcs_isa_precollect_rv_hi20(ZcsLink *L, char *err, size_t errsz) {
    if (L->machine != ZCS_EM_RISCV) return 0;
    for (int oi = 0; oi < L->obj_count; oi++) {
        ZcElfObj *obj = L->objs[oi];
        const ZcSection *st = zc_elf_symtab(obj);
        if (!st) continue;
        for (uint32_t si = 1; si < obj->shnum; si++) {
            const ZcSection *rsec = &obj->secs[si];
            if (rsec->type != ZCS_SHT_RELA || rsec->reloc_count == 0) continue;
            const ZcsSecMap *tmap = zcs_map_find(L, oi, rsec->info);
            if (!tmap) continue;
            const ZcOutSec *out = &L->outsec[tmap->out_kind];
            for (size_t ri = 0; ri < rsec->reloc_count; ri++) {
                const ZcReloc *rel = &rsec->relocs[ri];
                if (rel->type != ZCS_R_RISCV_PCREL_HI20 &&
                    rel->type != ZCS_R_RISCV_GOT_HI20) continue;
                const ZcSymbol *sym = &st->syms[rel->sym];
                bool is_local = (sym->bind == ZCS_STB_LOCAL);
                int gidx = is_local ? -1 : zcs_find_sym(L, sym->name);
                uint64_t P = out->vma + tmap->out_off + rel->offset;
                int64_t delta = 0;
                if (rel->type == ZCS_R_RISCV_GOT_HI20) {
                    int gi = zcs_got_intern(L, is_local, gidx, oi, rel->sym);
                    if (gi < 0) return -1;
                    uint64_t G = L->vma_got + L->got[gi].got_off;
                    delta = (int64_t)G - (int64_t)P;
                } else {
                    uint64_t S = 0;
                    if (is_local) {
                        bool ok = false;
                        S = zcs_local_sym_vma(L, oi, rel->sym, &ok);
                        if (!ok) {
                            snprintf(err, errsz, "%s: HI20 against unmapped local sym", obj->path);
                            return -1;
                        }
                    } else {
                        S = L->syms[gidx].vma;
                    }
                    delta = (int64_t)S + rel->addend - (int64_t)P;
                }
                if (L->rv_hi20_count >= L->rv_hi20_cap) {
                    size_t nc = L->rv_hi20_cap ? L->rv_hi20_cap * 2 : 64;
                    ZcsRvHi20 *nt = realloc(L->rv_hi20, nc * sizeof(*nt));
                    if (!nt) {
                        snprintf(err, errsz, "out of memory");
                        return -1;
                    }
                    L->rv_hi20 = nt;
                    L->rv_hi20_cap = nc;
                }
                L->rv_hi20[L->rv_hi20_count++] = (ZcsRvHi20){ P, delta };
            }
        }
    }
    return 0;
}

static int zcs_isa_apply_reloc(ZcsLink *L, const ZcElfObj *obj, ZcOutSec *out,
                               const ZcReloc *rel, int oi, int gidx,
                               bool is_local, uint64_t S, uint32_t dsym,
                               uint64_t off, uint64_t P, int64_t A,
                               char *err, size_t errsz) {
    if (L->machine == ZCS_EM_X86_64) {
        if (rel->type == ZCS_R_X86_64_NONE) return 0;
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
            uint64_t target_vma = S;
            if (!is_local && L->syms[gidx].obj < 0 && !L->syms[gidx].is_common) {
                int pi = zcs_plt_intern(L, gidx);
                target_vma = L->vma_plt + L->plt[pi].plt_off;
            }
            int64_t disp = (int64_t)target_vma + A - (int64_t)P;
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
        return 0;
    }

    if (L->machine == ZCS_EM_AARCH64) {
        if (rel->type == ZCS_R_AARCH64_NONE) return 0;
        if (rel->type == ZCS_R_AARCH64_ABS64) {
            if (off + 8 > out->size) return -1;
            uint64_t zero = 0;
            memcpy(out->content + off, &zero, 8);
            if (dsym > 0) {
                return zcs_rela_add(L, P, dsym, ZCS_R_AARCH64_ABS64, A);
            }
            return zcs_rela_add(L, P, 0, ZCS_R_AARCH64_RELATIVE, (int64_t)S + A);
        }
        if (rel->type == ZCS_R_AARCH64_PREL64) {
            if (off + 8 > out->size) return -1;
            uint64_t val = (uint64_t)(((int64_t)S + A) - (int64_t)P);
            memcpy(out->content + off, &val, 8);
            return 0;
        }
        if (rel->type == ZCS_R_AARCH64_PREL32) {
            if (off + 4 > out->size) return -1;
            uint32_t val = (uint32_t)(int32_t)(((int64_t)S + A) - (int64_t)P);
            memcpy(out->content + off, &val, 4);
            return 0;
        }
        if (off + 4 > out->size) return -1;
        uint8_t *site = out->content + off;
        uint32_t w = zcs_rd32(site);
        uint32_t nw = w;
        switch (rel->type) {
        case ZCS_R_AARCH64_ADR_GOT_PAGE: {
            int gi = zcs_got_intern(L, is_local, gidx, oi, rel->sym);
            uint64_t G = L->vma_got + L->got[gi].got_off;
            int64_t r = ((int64_t)((G & ~0xFFFULL) - (P & ~0xFFFULL))) >> 12;
            if (r < -(1LL << 20) || r >= (1LL << 20)) {
                snprintf(err, errsz, "%s: ADR_GOT_PAGE out of range", obj->path);
                return -1;
            }
            uint32_t imm21 = (uint32_t)r & 0x1FFFFFU;
            nw = (w & ~0x60FFFFE0U) | ((imm21 & 0x1FFFFCU) << 3) | ((imm21 & 3U) << 29);
            break;
        }
        case ZCS_R_AARCH64_LD64_GOT_LO12_NC: {
            int gi = zcs_got_intern(L, is_local, gidx, oi, rel->sym);
            uint64_t G = L->vma_got + L->got[gi].got_off;
            uint32_t lo = (uint32_t)((G & 0xFF8ULL) >> 3);
            nw = (w & ~0x003FFC00U) | (lo << 10);
            break;
        }
        case ZCS_R_AARCH64_ADR_PREL_PG_HI21: {
            int64_t r = ((int64_t)(((uint64_t)((int64_t)S + A) & ~0xFFFULL) - (P & ~0xFFFULL))) >> 12;
            if (r < -(1LL << 20) || r >= (1LL << 20)) {
                snprintf(err, errsz, "%s: ADR_PREL_PG_HI21 out of range", obj->path);
                return -1;
            }
            uint32_t imm21 = (uint32_t)r & 0x1FFFFFU;
            nw = (w & ~0x60FFFFE0U) | ((imm21 & 0x1FFFFCU) << 3) | ((imm21 & 3U) << 29);
            break;
        }
        case ZCS_R_AARCH64_ADR_PREL_LO21: {
            int64_t r = ((int64_t)S + A) - (int64_t)P;
            if (r < -(1LL << 20) || r >= (1LL << 20)) {
                snprintf(err, errsz, "%s: ADR_PREL_LO21 out of range", obj->path);
                return -1;
            }
            uint32_t imm21 = (uint32_t)r & 0x1FFFFFU;
            nw = (w & ~0x60FFFFE0U) | ((imm21 & 0x1FFFFCU) << 3) | ((imm21 & 3U) << 29);
            break;
        }
        case ZCS_R_AARCH64_ADD_ABS_LO12_NC:
        case ZCS_R_AARCH64_LDST8_ABS_LO12_NC:
            nw = (w & ~0x003FFC00U) | ((uint32_t)(((int64_t)S + A) & 0xFFF) << 10);
            break;
        case ZCS_R_AARCH64_LDST16_ABS_LO12_NC:
            nw = (w & ~0x003FFC00U) | ((uint32_t)((((int64_t)S + A) & 0xFFE) >> 1) << 10);
            break;
        case ZCS_R_AARCH64_LDST32_ABS_LO12_NC:
            nw = (w & ~0x003FFC00U) | ((uint32_t)((((int64_t)S + A) & 0xFFC) >> 2) << 10);
            break;
        case ZCS_R_AARCH64_LDST64_ABS_LO12_NC:
            nw = (w & ~0x003FFC00U) | ((uint32_t)((((int64_t)S + A) & 0xFF8) >> 3) << 10);
            break;
        case ZCS_R_AARCH64_LDST128_ABS_LO12_NC:
            nw = (w & ~0x003FFC00U) | ((uint32_t)((((int64_t)S + A) & 0xFF0) >> 4) << 10);
            break;
        case ZCS_R_AARCH64_TSTBR14: {
            int64_t d = ((int64_t)S + A) - (int64_t)P;
            if ((d & 3) != 0 || d < -(1LL << 15) || d >= (1LL << 15)) {
                snprintf(err, errsz, "%s: TSTBR14 out of range", obj->path);
                return -1;
            }
            nw = (w & ~0x0007FFE0U) | ((uint32_t)((d >> 2) & 0x3FFFU) << 5);
            break;
        }
        case ZCS_R_AARCH64_CONDBR19: {
            int64_t d = ((int64_t)S + A) - (int64_t)P;
            if ((d & 3) != 0 || d < -(1LL << 20) || d >= (1LL << 20)) {
                snprintf(err, errsz, "%s: CONDBR19 out of range", obj->path);
                return -1;
            }
            nw = (w & ~0x00FFFFE0U) | ((uint32_t)((d >> 2) & 0x7FFFFU) << 5);
            break;
        }
        case ZCS_R_AARCH64_JUMP26:
        case ZCS_R_AARCH64_CALL26: {
            uint64_t target = (uint64_t)((int64_t)S + A);
            if (!is_local && L->syms[gidx].obj < 0 && !L->syms[gidx].is_common) {
                int pi = zcs_plt_intern(L, gidx);
                target = L->vma_plt + L->plt[pi].plt_off;
            }
            int64_t d = (int64_t)target - (int64_t)P;
            if ((d & 3) != 0 || d < -(1LL << 27) || d >= (1LL << 27)) {
                snprintf(err, errsz, "%s: CALL26/JUMP26 out of range", obj->path);
                return -1;
            }
            nw = (w & ~0x3FFFFFFU) | (uint32_t)((d >> 2) & 0x3FFFFFF);
            break;
        }
        default:
            break;
        }
        zcs_wr32(site, nw);
        return 0;
    }

    if (L->machine == ZCS_EM_RISCV) {
        if (rel->type == ZCS_R_RISCV_NONE || rel->type == ZCS_R_RISCV_ALIGN ||
            rel->type == ZCS_R_RISCV_RELAX) return 0;
        if (rel->type == ZCS_R_RISCV_64) {
            if (off + 8 > out->size) return -1;
            uint64_t zero = 0;
            memcpy(out->content + off, &zero, 8);
            if (dsym > 0) {
                return zcs_rela_add(L, P, dsym, ZCS_R_RISCV_64, A);
            }
            return zcs_rela_add(L, P, 0, ZCS_R_RISCV_RELATIVE, (int64_t)S + A);
        }
        if (rel->type == ZCS_R_RISCV_ADD64 || rel->type == ZCS_R_RISCV_SUB64) {
            if (off + 8 > out->size) return -1;
            uint64_t cur = 0;
            memcpy(&cur, out->content + off, 8);
            uint64_t v = (rel->type == ZCS_R_RISCV_ADD64)
                         ? (cur + (uint64_t)((int64_t)S + A))
                         : (cur - (uint64_t)((int64_t)S + A));
            memcpy(out->content + off, &v, 8);
            return 0;
        }
        if (rel->type == ZCS_R_RISCV_RVC_BRANCH) {
            if (off + 2 > out->size) return -1;
            int64_t d = (int64_t)S + A - (int64_t)P;
            if ((d & 1) != 0 || d < -(1LL << 8) || d >= (1LL << 8)) {
                snprintf(err, errsz, "%s: R_RISCV_RVC_BRANCH out of range", obj->path);
                return -1;
            }
            uint32_t u = (uint32_t)d & 0x1FFu;
            uint16_t w16 = (uint16_t)out->content[off] | ((uint16_t)out->content[off + 1] << 8);
            uint16_t patch = (uint16_t)((((u >> 8) & 1) << 12) | (((u >> 3) & 3) << 10) |
                                        (((u >> 6) & 3) << 5)  | (((u >> 1) & 3) << 3) |
                                        (((u >> 5) & 1) << 2));
            w16 = (uint16_t)((w16 & ~0x1C7Cu) | patch);
            out->content[off] = (uint8_t)w16;
            out->content[off + 1] = (uint8_t)(w16 >> 8);
            return 0;
        }
        if (rel->type == ZCS_R_RISCV_RVC_JUMP) {
            if (off + 2 > out->size) return -1;
            int64_t d = (int64_t)S + A - (int64_t)P;
            if ((d & 1) != 0 || d < -(1LL << 11) || d >= (1LL << 11)) {
                snprintf(err, errsz, "%s: R_RISCV_RVC_JUMP out of range", obj->path);
                return -1;
            }
            uint32_t u = (uint32_t)d & 0xFFFu;
            uint16_t w16 = (uint16_t)out->content[off] | ((uint16_t)out->content[off + 1] << 8);
            uint16_t patch = (uint16_t)((((u >> 11) & 1) << 12) | (((u >> 4) & 1) << 11) |
                                        (((u >> 8) & 3) << 9)   | (((u >> 10) & 1) << 8) |
                                        (((u >> 6) & 1) << 7)   | (((u >> 7) & 1) << 6) |
                                        (((u >> 1) & 7) << 3)   | (((u >> 5) & 1) << 2));
            w16 = (uint16_t)((w16 & ~0x1FFCu) | patch);
            out->content[off] = (uint8_t)w16;
            out->content[off + 1] = (uint8_t)(w16 >> 8);
            return 0;
        }
        if (off + 4 > out->size) return -1;
        uint8_t *site = out->content + off;
        uint32_t w = zcs_rd32(site);
        uint32_t nw = w;
        switch (rel->type) {
        case ZCS_R_RISCV_ADD32:
        case ZCS_R_RISCV_SUB32:
            nw = (rel->type == ZCS_R_RISCV_ADD32)
                 ? (w + (uint32_t)(uint64_t)((int64_t)S + A))
                 : (w - (uint32_t)(uint64_t)((int64_t)S + A));
            break;
        case ZCS_R_RISCV_BRANCH: {
            int64_t d = (int64_t)S + A - (int64_t)P;
            if ((d & 1) != 0 || d < -(1LL << 12) || d >= (1LL << 12)) {
                snprintf(err, errsz, "%s: R_RISCV_BRANCH out of range", obj->path);
                return -1;
            }
            uint32_t u = (uint32_t)d & 0x1FFFu;
            nw = (w & 0x01FFF07Fu) | ((u & 0x1000u) << 19) | ((u & 0x7E0u) << 20) |
                 ((u & 0x800u) >> 4) | ((u & 0x1Eu) << 7);
            break;
        }
        case ZCS_R_RISCV_JAL: {
            int64_t d = (int64_t)S + A - (int64_t)P;
            if ((d & 1) != 0 || d < -(1LL << 20) || d >= (1LL << 20)) {
                snprintf(err, errsz, "%s: R_RISCV_JAL out of range", obj->path);
                return -1;
            }
            uint32_t u = (uint32_t)d & 0x1FFFFFu;
            nw = (w & 0xFFFu) | ((u & 0x100000u) << 11) | ((u & 0x7FEu) << 20) |
                 ((u & 0x800u) << 9) | (u & 0xFF000u);
            break;
        }
        case ZCS_R_RISCV_CALL:
        case ZCS_R_RISCV_CALL_PLT: {
            if (off + 8 > out->size) return -1;
            uint64_t target = (uint64_t)((int64_t)S + A);
            if (!is_local && L->syms[gidx].obj < 0 && !L->syms[gidx].is_common) {
                int pi = zcs_plt_intern(L, gidx);
                target = L->vma_plt + L->plt[pi].plt_off;
            }
            int64_t d = (int64_t)target - (int64_t)P;
            if (d < INT32_MIN || d > INT32_MAX) {
                snprintf(err, errsz, "%s: R_RISCV_CALL out of range", obj->path);
                return -1;
            }
            int32_t hi = (int32_t)((d + 0x800) >> 12);
            int32_t lo = (int32_t)(d & 0xFFF);
            nw = (w & 0xFFFu) | ((uint32_t)hi << 12);
            uint32_t w1 = zcs_rd32(site + 4);
            uint32_t nw1 = (w1 & 0x000FFFFFu) | (((uint32_t)lo & 0xFFFu) << 20);
            zcs_wr32(site + 4, nw1);
            break;
        }
        case ZCS_R_RISCV_GOT_HI20: {
            int gi = zcs_got_intern(L, is_local, gidx, oi, rel->sym);
            uint64_t G = L->vma_got + L->got[gi].got_off;
            int64_t delta = (int64_t)G - (int64_t)P;
            if (delta < INT32_MIN || delta > INT32_MAX) {
                snprintf(err, errsz, "%s: R_RISCV_HI20 out of range", obj->path);
                return -1;
            }
            int32_t hi = (int32_t)((delta + 0x800) >> 12);
            nw = (w & 0xFFFu) | ((uint32_t)hi << 12);
            break;
        }
        case ZCS_R_RISCV_PCREL_HI20: {
            int64_t delta = (int64_t)S + A - (int64_t)P;
            if (delta < INT32_MIN || delta > INT32_MAX) {
                snprintf(err, errsz, "%s: R_RISCV_HI20 out of range", obj->path);
                return -1;
            }
            int32_t hi = (int32_t)((delta + 0x800) >> 12);
            nw = (w & 0xFFFu) | ((uint32_t)hi << 12);
            break;
        }
        case ZCS_R_RISCV_PCREL_LO12_I:
        case ZCS_R_RISCV_PCREL_LO12_S: {
            uint64_t hi_vma = (uint64_t)((int64_t)S + A);
            int64_t delta = 0;
            bool found = false;
            for (size_t k = 0; k < L->rv_hi20_count; k++) {
                if (L->rv_hi20[k].p_hi == hi_vma) {
                    delta = L->rv_hi20[k].delta;
                    found = true;
                    break;
                }
            }
            if (!found) {
                snprintf(err, errsz, "%s: PCREL_LO12 missing matching HI20", obj->path);
                return -1;
            }
            uint32_t u = (uint32_t)delta & 0xFFFu;
            if (rel->type == ZCS_R_RISCV_PCREL_LO12_I) {
                nw = (w & 0x000FFFFFu) | (u << 20);
            } else {
                nw = (w & 0x01FFF07Fu) | ((u & 0xFE0u) << 20) | ((u & 0x1Fu) << 7);
            }
            break;
        }
        default:
            break;
        }
        zcs_wr32(site, nw);
        return 0;
    }

    return 0;
}

#endif /* ZERO_CC_LINKER_LINKER_SHARED_ISA_H */
