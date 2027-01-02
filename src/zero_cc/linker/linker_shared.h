#ifndef ZERO_CC_LINKER_LINKER_SHARED_H
#define ZERO_CC_LINKER_LINKER_SHARED_H
/*
 * linker_shared.h - ZeroCC own-linker ELF64 shared-library (ET_DYN) builder.
 *
 * Joint 10 Stage 4 (Sprints 1520-1522, 1621):
 * Links x86-64, AArch64, and RISC-V 64 PIC ET_REL objects (and static PIC
 * archives such as zero_rt_pic.a) into a standalone ELF64 ET_DYN shared
 * library (.so) with strict W^X RX+RW PT_LOAD separation, .dynsym/.dynstr,
 * .gnu.hash + .hash, PT_DYNAMIC (DF_BIND_NOW), .got, .plt/.got.plt,
 * .rela.dyn/.rela.plt, and .init_array/.fini_array.
 */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char        *soname;           /* DT_SONAME (-Wl,-soname,<name>), optional */
    const char *const *needed_libs;      /* explicit DT_NEEDED library names, optional */
    int                needed_lib_count;
    const char *const *shared_libs;      /* input ET_DYN .so paths (read DT_SONAME -> DT_NEEDED) */
    int                shared_lib_count;
    bool               allow_undefined;  /* allow unresolved external symbols (10.4b+) */
} ZcSharedLinkOpts;

/* Link x86-64 PIC objects + archives into an ELF64 ET_DYN shared library.
 * Returns 0 on success, -1 with a diagnostic in err. */
int zero_cc_link_shared(const char *out_path,
                        const char *const *objects, int object_count,
                        const char *const *archives, int archive_count,
                        const ZcSharedLinkOpts *opts,
                        char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* ZERO_CC_LINKER_LINKER_SHARED_H */
