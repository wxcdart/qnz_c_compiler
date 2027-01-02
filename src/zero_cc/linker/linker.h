#ifndef ZERO_CC_LINKER_LINKER_H
#define ZERO_CC_LINKER_LINKER_H
/*
 * linker.h - ZeroCC's own static linker (T2).
 *
 * Links ZeroCC-emit ET_REL x86-64 objects (optionally pulled from classic
 * `ar` archives) into a directly-executable static ET_EXEC:
 *
 *   zero_cc_link_exec(out, objects, archives, err)
 *
 * Pipeline:
 *   1. load objects; extract archive members that resolve undefined symbols
 *      (greedy to fixpoint, the classic archive algorithm)
 *   2. resolve global symbols (strong/weak, commons, section symbols;
 *      duplicate strong definitions are a multiple-definition error)
 *   3. lay out sections (.text/.rodata/.data/.bss) at a fixed base with
 *      per-section alignment; split into an RX and an RW PT_LOAD
 *   4. apply relocations: R_X86_64_{64,PC32,PLT32->PC32,32,32S,RELATIVE}
 *   5. emit ET_EXEC (2 program headers, rebuilt .symtab/.strtab/.shstrtab)
 *
 * Entry point: `_start` if the inputs define one (a CRT object), otherwise
 * `main` (ZeroCC programs use the no-argument main). This is what makes the
 * own linker the first customer of zero_rt: no system libc, no crt files.
 *
 * Static PIE: `zero_cc_link_exec_pie` (x86-64 only) emits an ET_DYN image
 * laid out from base 0 with a `.rela.dyn` section; the linker's `_start`
 * stub applies the R_X86_64_RELATIVE entries at startup, turning every
 * absolute (R_X86_64_64) reference into load-time-relocatable code, so the
 * kernel may place the image at an arbitrary base.
 */
#include <stddef.h>
#include <stdbool.h>
#include "zero_cc/linker/linker_shared.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *linker_script; /* path to linker script (-T script.ld) */
    bool        baremetal;     /* baremetal mode (a board: no OS underneath) */
    bool        need_startup;  /* no runtime startup exists: do not enter at main */
    bool        is_thumb;      /* ARM Thumb / Thumb-2 mode (-mthumb) */
    bool        pie;           /* static PIE (x86-64) */
    bool        gc_sections;   /* --gc-sections: dead code/data elimination */
    bool        print_gc_sections; /* --print-gc-sections: log discarded sections */
    const char *entry_wrapper; /* entry wrapper target symbol (or NULL) */
    const char *entry_symbol;  /* entry point symbol override (-e <sym>) */
    const char **undefined_syms; /* -u <sym> list */
    int         undefined_sym_count;
} ZcLinkOpts;

/* objects/archives: input file paths (.o / .a). Either list may be empty,
 * not both. entry_wrapper: optional _start stub target symbol (e.g. zero_rt's
 * "zeroc_leak_main_wrapper" for -fsanitize=leak); NULL = auto - call
 * "zeroc_main_wrapper" when zero_rt is linked (runs atexit on a plain
 * `return` from main), else "main". Returns 0 on success, -1 with a message
 * in err. */
int zero_cc_link_exec(const char *out_path,
                      const char *const *objects, int object_count,
                      const char *const *archives, int archive_count,
                      const char *entry_wrapper,
                      char *err, size_t errsz);

/* Static-PIE (ET_DYN, self-relocating _start) link; x86-64 only. */
int zero_cc_link_exec_pie(const char *out_path,
                          const char *const *objects, int object_count,
                          const char *const *archives, int archive_count,
                          const char *entry_wrapper,
                          char *err, size_t errsz);

/* Extended link interface supporting linker scripts and baremetal CPU targets. */
int zero_cc_link_exec_ext(const char *out_path,
                          const char *const *objects, int object_count,
                          const char *const *archives, int archive_count,
                          const ZcLinkOpts *opts,
                          char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* ZERO_CC_LINKER_LINKER_H */
