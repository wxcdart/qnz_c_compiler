#ifndef ZERO_CC_JIT_EXECUTION_H
#define ZERO_CC_JIT_EXECUTION_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#include "zero_cc/core/core.h"
#include "zero_cc/types/types.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/semantic/type.h"
#include "zero_cc/semantic/scope.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/common/mmap_adapter.h"
#include "zero_cc/driver/elf_constructors.h"

static inline int zero_cc_execute_jit(ZeroCCCompiler *c, void *context) {
    if (!c || c->diag.had_error || c->out.text_section.length == 0) return -1;

#if defined(__linux__) || defined(__APPLE__) || defined(__unix__) || defined(__posix) || defined(__MACH__) || defined(_WIN32)
    size_t page_sz = zero_get_page_size();

    /* W^X memory partitioning:
     * Code and rodata are mapped into code_page_sz and transitioned to RX (read+exec, no write).
     * Mutable data (.data) is mapped on a separate page boundary and remains RW (read+write, no exec).
     */

    /* Detour-style trampoline pool for far external calls.
     *
     * A 5-byte `call rel32` reaches only +-2GB from the JIT image.  In an
     * in-process JIT the host's libc typically lives ~128GB away (static
     * main image at ~0x400000, JIT mmap at the top of the VA space), so
     * external call sites whose target is out of rel32 range are re-aimed
     * at a trampoline that lives in this same mapping:
     *
     *     ff 25 00 00 00 00     jmp [rip+0]
     *     <8-byte absolute target>
     *
     * The pool is appended to the code region (after rodata, inside the
     * page that gets the single RX transition), so no second mapping or
     * extra W^X juggling is needed and the call site stays a normal
     * `e8 rel32` (near: patched directly, far: near the pool).
     *
     * One slot per call relocation that is not already the 11-byte
     * absolute form (is_abs_call) is a safe upper bound; usually zero
     * slots are consumed. */
    size_t tramp_slots = 0;
    for (size_t i = 0; i < c->out.reloc_count; i++) {
        if (c->out.relocs[i].is_call && !c->out.relocs[i].is_abs_call) tramp_slots++;
    }
    const size_t ZC_TRAMP_SIZE = 14; /* 6-byte jmp [rip+8] + 8-byte target */
    size_t tramp_sz = tramp_slots * ZC_TRAMP_SIZE;
    size_t tramp_base = c->out.text_section.length + c->out.rodata_section.length;

    size_t code_len = c->out.text_section.length + c->out.rodata_section.length + tramp_sz;
    size_t code_page_sz = (code_len + page_sz - 1) & ~(page_sz - 1);
    if (code_page_sz == 0) code_page_sz = page_sz;
    size_t tramp_used = 0;

    size_t data_len = c->out.data_section.length;
    /* Compute BSS size (zero-initialized globals above threshold) */
    size_t bss_len = 0;
    for (size_t i = 0; i < c->syms.global_var_count; i++) {
        if (c->syms.global_vars[i].is_bss && !c->syms.global_vars[i].is_tls) {
            size_t end = c->syms.global_vars[i].data_offset + c->syms.global_vars[i].size;
            if (end > bss_len) bss_len = end;
        }
    }
    size_t data_page_sz = (data_len + page_sz - 1) & ~(page_sz - 1);
    size_t bss_page_sz = (bss_len + page_sz - 1) & ~(page_sz - 1);
    size_t total_sz = code_page_sz + data_page_sz + bss_page_sz;

    void *mem = zero_mmap_alloc_rw(total_sz);
    if (!mem) return -1;

    size_t data_offset = code_page_sz;
    size_t bss_offset = code_page_sz + data_page_sz;

    /* Patch internal function calls and string literal RIP offsets */
    for (size_t i = 0; i < c->out.reloc_count; i++) {
        if (c->out.relocs[i].is_abs_call) {
            /* Absolute call (JIT external call to a far target, e.g. a function
             * in the main executable or a shared library >2GB from the mmap'd
             * image): patch the 8-byte imm64 with the resolved target address. */
            const char *sym = c->out.relocs[i].target_symbol;
            /* GCC __builtin_X -> X alias: the lowering only rewrites the
             * alias when X is visible in the same TU; a cross-TU target
             * (another input file, or a libc symbol such as the FORTIFY
             * __X_chk family) is only visible here, after the TU merge. */
            const char *alias = (strncmp(sym, "__builtin_", 10) == 0) ? sym + 10 : NULL;
            ZeroCCFunction *target_fn = zero_cc_find_function_by_symbol(c, sym);
            if ((!target_fn || target_fn->is_prototype) && alias)
                target_fn = zero_cc_find_function_by_symbol(c, alias);
            if (target_fn && target_fn->alias_target[0])
                target_fn = zero_cc_find_function_by_symbol(c, target_fn->alias_target);
            if (target_fn && !target_fn->is_prototype) {
                void *addr = (void *)((uintptr_t)mem + target_fn->text_offset);
                memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &addr, 8);
            } else {
                void *host_fn = zero_cc_resolve_symbol(sym);
                if (!host_fn && alias) host_fn = zero_cc_resolve_symbol(alias);
                if (host_fn) {
                    memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &host_fn, 8);
                } else {
                    /* Undefined external (JIT): the AOT linker reports
                     * "undefined reference" for this; surface the same
                     * failure as a clean compile error instead of leaving
                     * a zeroed call target that segfaults at runtime. */
                    fprintf(stderr, "Compile error: undefined reference to '%s'\n",
                            c->out.relocs[i].target_symbol);
                    zero_mmap_free(mem, total_sz);
                    return -1;
                }
            }
        } else if (c->out.relocs[i].is_call) {
            const char *sym = c->out.relocs[i].target_symbol;
            const char *alias = (strncmp(sym, "__builtin_", 10) == 0) ? sym + 10 : NULL;
            ZeroCCFunction *target_fn = zero_cc_find_function_by_symbol(c, sym);
            if ((!target_fn || target_fn->is_prototype) && alias)
                target_fn = zero_cc_find_function_by_symbol(c, alias);
            if (target_fn && target_fn->alias_target[0])
                target_fn = zero_cc_find_function_by_symbol(c, target_fn->alias_target);
            if (target_fn && !target_fn->is_prototype) {
                int32_t rel = (int32_t)(target_fn->text_offset - (c->out.relocs[i].text_patch_offset + 4));
                memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &rel, 4);
            } else {
                void *host_fn = zero_cc_resolve_symbol(sym);
                if (!host_fn && alias) host_fn = zero_cc_resolve_symbol(alias);
                if (host_fn) {
                    uintptr_t call_site = (uintptr_t)mem + c->out.relocs[i].text_patch_offset + 4;
                    intptr_t delta = (intptr_t)host_fn - (intptr_t)call_site;
                    int32_t rel = (int32_t)delta;
                    if ((intptr_t)rel == delta) {
                        /* Near external target: patch the rel32 directly. */
                        memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &rel, 4);
                    } else {
                        /* Far external target (>2GB away - the usual
                         * in-process JIT layout): install a trampoline in
                         * the pool (same mapping, hence always in rel32
                         * range) and re-aim the call at it. */
                        if (tramp_used >= tramp_slots) {
                            fprintf(stderr, "Compile error: trampoline pool exhausted for '%s'\n",
                                    c->out.relocs[i].target_symbol);
                            zero_mmap_free(mem, total_sz);
                            return -1;
                        }
                        uint8_t *tp = (uint8_t *)mem + tramp_base + tramp_used * ZC_TRAMP_SIZE;
                        tramp_used++;
                        /* 6-byte instruction -> operand rip = tp+6; disp32
                         * 0 keeps the 8-byte target immediately after the
                         * instruction (classic detour layout, 14 bytes). */
                        static const uint8_t zc_tramp_hdr[6] = { 0xff, 0x25, 0x00, 0x00, 0x00, 0x00 };
                        memcpy(tp, zc_tramp_hdr, 6);
                        memcpy(tp + 6, &host_fn, 8);
                        int32_t tp_rel = (int32_t)((uintptr_t)tp - (intptr_t)call_site);
                        memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &tp_rel, 4);
                    }
                } else {
                    /* Undefined external (JIT): clean compile error instead
                     * of a zeroed rel32 that jumps to address 0. */
                    fprintf(stderr, "Compile error: undefined reference to '%s'\n",
                            c->out.relocs[i].target_symbol);
                    zero_mmap_free(mem, total_sz);
                    return -1;
                }
            }
        } else if (strncmp(c->out.relocs[i].target_symbol, "__data_", 7) == 0) {
            /* Data reference (global variable) - calculate RIP-relative offset to data_offset */
            char var_name[128];
            snprintf(var_name, sizeof var_name, "%s",
                     c->out.relocs[i].target_symbol + 7);
            ZeroCCGlobalVar *gv = find_global_var(c, var_name);
            if (gv) {
                /* Sprint 702: rodata globals (zir rodata decls) live
                 * after text, not in the data page. */
                size_t target_addr = gv->is_rodata
                    ? (c->out.text_section.length + gv->data_offset)
                    : gv->is_bss ? (bss_offset + gv->data_offset)
                                 : (data_offset + gv->data_offset);
                int32_t rel = (int32_t)(target_addr - (c->out.relocs[i].text_patch_offset + 4));
                memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &rel, 4);
            }
        } else {
            /* Address patch for global variables, internal or external
             * function pointers. OP_MOV_GLOBAL emits mov rdst, imm64(0) and
             * records the 8-byte immediate here; patch it with the variable's
             * absolute address in the JIT data page. */
            ZeroCCGlobalVar *gv = find_global_var(c, c->out.relocs[i].target_symbol);
            if (gv) {
                uintptr_t gv_addr = (uintptr_t)((char *)mem +
                    (gv->is_rodata ? c->out.text_section.length
                     : gv->is_bss ? bss_offset : data_offset) + gv->data_offset);
                memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &gv_addr, 8);
            } else {
                ZeroCCFunction *target_fn = zero_cc_find_function_by_symbol(c, c->out.relocs[i].target_symbol);
                if (target_fn && !target_fn->is_prototype) {
                    uintptr_t fn_addr = (uintptr_t)mem + target_fn->text_offset;
                    memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &fn_addr, 8);
                } else {
                    void *host_fn = zero_cc_resolve_symbol(c->out.relocs[i].target_symbol);
                    if (host_fn) {
                        memcpy(c->out.text_section.data + c->out.relocs[i].text_patch_offset, &host_fn, 8);
                    }
                }
            }
        }
    }
    for (size_t i = 0; i < c->out.str_reloc_count; i++) {
        int32_t rel = (int32_t)((c->out.text_section.length + c->out.str_relocs[i].rodata_offset) - (c->out.str_relocs[i].text_patch_offset + 4));
        memcpy(c->out.text_section.data + c->out.str_relocs[i].text_patch_offset, &rel, 4);
    }

    /* Copy text section */
    memcpy(mem, c->out.text_section.data, c->out.text_section.length);
    /* Copy rodata section */
    if (c->out.rodata_section.length > 0) {
        memcpy((char*)mem + c->out.text_section.length, c->out.rodata_section.data, c->out.rodata_section.length);
    }
    /* Copy data section (global variables) */
    if (c->out.data_section.length > 0) {
        memcpy((char*)mem + data_offset, c->out.data_section.data, c->out.data_section.length);
    }

    /* Patch .data pointer initializers (string literals -> .rodata,
     * &global -> other global's address). The data page stays RW. */
    for (size_t i = 0; i < c->out.data_reloc_count; i++) {
        ZeroCCDataReloc *dr = &c->out.data_relocs[i];
        if (dr->data_patch_offset + 8 > data_len) continue;
        uintptr_t target;
        if (dr->target_kind == 1) {
            /* Global object target: respect BSS placement (the target's
             * data_offset is within the .bss page, not .data). The
             * (size_t)-1 sentinel means "the target's own storage base"
             * (resolve the final data_offset now). */
            ZeroCCGlobalVar *tv = &c->syms.global_vars[dr->target_global_idx];
            size_t t_off = (dr->target_data_offset == (size_t)-1)
                ? tv->data_offset : dr->target_data_offset;
            target = (uintptr_t)((char *)mem +
                (tv->is_bss ? bss_offset : data_offset) + t_off);
        } else if (dr->target_kind == 2) {
            /* Extern object defined in another TU: resolved against the
             * (merged) global registry at patch time, or host symbol if JIT. */
            ZeroCCGlobalVar *eg = find_global_var(c, dr->target_extern_name);
            target = eg ? (uintptr_t)((char *)mem +
                (eg->is_bss ? bss_offset : data_offset) + eg->data_offset + dr->target_data_offset) : 0;
            if (target == 0) {
                void *host_obj = zero_cc_resolve_symbol(dr->target_extern_name);
                if (host_obj) target = (uintptr_t)host_obj + dr->target_data_offset;
            }
        } else if (dr->target_kind == 3) {
            /* Function pointer initializer.  Local functions resolve to
             * their text offset in the JIT image; EXTERNAL ones (e.g.
             * `hooks = { malloc, free, realloc }`) have no in-image target -
             * there is no host linker in JIT mode, so resolve them against
             * the host process the same way abs-calls do. */
            target = 0;
            for (size_t fi = 0; fi < c->syms.function_count; fi++) {
                if (c->syms.functions[fi].is_prototype) continue;
                if (strcmp(c->syms.functions[fi].name, dr->target_extern_name) == 0) {
                    target = (uintptr_t)((char *)mem + c->syms.functions[fi].text_offset);
                    break;
                }
            }
            if (target == 0) {
                void *host_fn = zero_cc_resolve_symbol(dr->target_extern_name);
                if (host_fn) target = (uintptr_t)host_fn;
            }
        } else if (dr->target_kind == 4) {
            /* Absolute .data offset: address of an in-TU static local. */
            target = (uintptr_t)((char *)mem + data_offset + dr->target_data_offset);
        } else if (dr->target_kind == 5) {
            /* Code label target: address of a label within a function */
            target = (uintptr_t)((char *)mem + dr->target_data_offset);
        } else if (dr->target_kind == 6) {
            /* Code label difference: relative offset between two labels in a function */
            int64_t diff = (int64_t)dr->target_data_offset;
            size_t sz = dr->rodata_offset ? dr->rodata_offset : 4;
            memcpy((char *)mem + data_offset + dr->data_patch_offset, &diff, sz);
            continue;
        } else {
            target = (uintptr_t)((char *)mem + c->out.text_section.length + dr->rodata_offset + dr->target_data_offset);
        }
        memcpy((char *)mem + data_offset + dr->data_patch_offset, &target, 8);
    }

    /* Strict W^X Transition:
     * Transition code pages to Read+Execute (NOT writable).
     * Data pages remain Read+Write (NOT executable). */
    if (zero_mmap_make_rx(mem, code_page_sz) != 0) {
        zero_mmap_free(mem, total_sz);
        return -1;
    }

    /* Find 'main' entry point */
    ZeroCCFunction *main_fn = zero_cc_find_function(c, "main");
    size_t main_offset = main_fn ? main_fn->text_offset : 0;

    static char default_prog_name[] = "zerocc";
    static char *default_argv[] = { default_prog_name, NULL };
    int result;
    if (c->opts.sanitize_address) {
        extern void __asan_poison_global_var(void const volatile *addr, size_t size, size_t rz);
        for (size_t i = 0; i < c->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &c->syms.global_vars[i];
            if (!gv->name[0] || gv->lto_eliminated || gv->is_tls || gv->alias_target[0] || gv->size == 0) continue;
            uintptr_t addr = (uintptr_t)mem + (gv->is_bss ? bss_offset : data_offset) + gv->data_offset;
            __asan_poison_global_var((void *)addr, gv->size, 32);
        }
    }
    zc_jit_run_startup(c, (char *)mem, ZC_STARTUP_CTOR);
    if (context) {
        int (*jit_main_ctx)(void *) = (int (*)(void *))((char*)mem + main_offset);
        result = jit_main_ctx(context);
    } else {
        extern char **environ;
        int (*jit_main_args)(int, char **, char **) = (int (*)(int, char **, char **))((char*)mem + main_offset);
        int argc = c->jit.argc > 0 ? c->jit.argc : 1;
        char **argv = (c->jit.argc > 0 && c->jit.argv) ? c->jit.argv : default_argv;
        result = jit_main_args(argc, argv, environ);
    }
    if (c->opts.sanitize_address) {
        extern void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
        for (size_t i = 0; i < c->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &c->syms.global_vars[i];
            if (!gv->name[0] || gv->lto_eliminated || gv->is_tls || gv->alias_target[0] || gv->size == 0) continue;
            uintptr_t addr = (uintptr_t)mem + (gv->is_bss ? bss_offset : data_offset) + gv->data_offset;
            __asan_unpoison_memory_region((void *)addr, gv->size + 32);
        }
    }
    zero_cc_jit_atexit_run();
    zc_jit_run_startup(c, (char *)mem, ZC_STARTUP_DTOR);
    zero_mmap_free(mem, total_sz);
    return result;
#else
    (void)context;
    return 0;
#endif
}

#endif /* ZERO_CC_JIT_EXECUTION_H */
