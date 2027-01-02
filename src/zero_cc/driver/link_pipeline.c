/* ==========================================================================
 * link_pipeline - the driver's compile-and-link stage (Sprint 325: moved
 * out of src/main.c as a pure mechanical split; no behavior change).
 *
 * compile_and_link runs as named stages over a shared ZcLinkPipeline
 * state: pipeline_init -> pipeline_compile_inputs ->
 * pipeline_resolve_target -> pipeline_link_zerocc (ZeroCC's own linker)
 * or pipeline_link_system (gcc/cross system linker). The PE, Mach-O fat
 * and Mach-O outputs are self-contained link_* entry points dispatched
 * first. The per-TU compile helpers (read_file, jit_compile_tu,
 * compile_object_single, write_compiled_object, ...) stay in main.c and
 * are shared through link_pipeline.h.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(__unix__) || defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

#include "zero_cc.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/opt/opt_pgo.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/jit/elf_writer.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/target_traits.h"
#include "zero_cc/parser/decl_struct.h"  /* zero_cc_parse_struct_body (Sprint 114: was transitive via compile.h) */

#include "zero_cc/types/global_vars.h"
#include "zero_cc/core/multi_tu.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/linker/elf_reader.h"
#include "zero_cc/linker/ar_reader.h"
#include "zero_cc/linker/linker.h"
#include "zero_cc/linker/ar_writer.h"
#include "zero_cc/linker/pe_writer.h"
#include "zero_cc/linker/macho_writer.h"
#include "zero_cc/linker/foreign_loader.h"

void __zc_pgo_reset(void);
void __zc_pgo_set_file(const char *path);
void __zc_pgo_dump(void);

#include "zero_cc/driver/driver_opts.h"
#include "zero_cc/driver/driver_mode_table.h"
#include "zero_cc/driver/driver_sysroot.h"
#include "zero_cc/driver/driver_asm.h"
#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/driver/link_pipeline.h"
#include "zero_cc/driver/driver_arm_musl.h"

/* A freestanding-style program that brings its own _start keeps it: the
 * musl prefix's crt1.o would define a second one. */
static bool pipeline_defines_start(char (*paths)[512], int count) {
    for (int i = 0; i < count; i++) {
        ZcElfObj obj;
        char err[256];
        if (zc_elf_obj_load(paths[i], &obj, err, sizeof err) != 0) continue;
        const ZcSymbol *sym = zc_elf_find_symbol(&obj, "_start");
        bool defined = sym && sym->shndx != 0;
        zc_elf_obj_free(&obj);
        if (defined) return true;
    }
    return false;
}

static bool x86_zero_rt_archive_available(const CompileOptions *opts) {
    const char *env_var = opts->baremetal ? "ZERO_RT_BAREMETAL_A" : "ZERO_RT_A";
    const char *rt_env = getenv(env_var);
    if (rt_env && rt_env[0]) {
        return access(rt_env, R_OK) == 0;
    }

    char self[512];
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n <= 0) return false;
    self[n] = '\0';
    char *slash = strrchr(self, '/');
    if (!slash) return false;
    *slash = '\0';

    char rt_path[1024];
    const char *rt_filename = opts->baremetal ? "zero_rt_baremetal.a" : "zero_rt.a";
    snprintf(rt_path, sizeof(rt_path), "%s/../lib/%s", self, rt_filename);
    return access(rt_path, R_OK) == 0;
}

/* ---- compile_and_link as an explicit pipeline (SOLID refactor 4) ----
 * The native (ELF) compile-and-link flow runs as named stages over a
 * small shared state, each stage one function with a single job:
 *   pipeline_init            plan: target ISA, intermediate-object
 *                            strategy, dependency-file setup
 *   pipeline_compile_inputs  preprocess/compile each input (incl. LTO)
 *                            into intermediate objects and archives
 *   pipeline_resolve_target  sniff the object machine when unset and
 *                            locate the zero_rt runtime archive
 *   pipeline_link_zerocc     link with ZeroCC's own linker, or
 *   pipeline_link_system     link with the system linker (gcc/cross)
 * The Windows (PE), Mach-O fat and Mach-O outputs are self-contained
 * link_* entry points that compile_and_link dispatches to first.
 */
typedef struct {
    ZeroCCISA target_isa;
    int use_text;
    const char *output;
    char obj_paths[ZERO_CC_MAX_INPUTS][512];
    int obj_temp[ZERO_CC_MAX_INPUTS]; /* 1 = driver-created temp, safe to unlink */
    int obj_count;
    const char *arch_paths[64];
    int arch_count;
    const char *shared_paths[64];
    int shared_count;
    CompileOptions obj_opts;
    char default_link_dep_file[512];
    char rt_path[2048];
} ZcLinkPipeline;

static int link_pe_executable(CompileOptions *opts) {
    if (opts->input_count == 0) return 1;
    const char *output = opts->output_file ? opts->output_file : (opts->is_shared ? "a.dll" : "a.exe");

    bool has_obj_input = false;
    for (int i = 0; i < opts->input_count; i++) {
        const char *in = opts->input_files[i];
        size_t len = strlen(in);
        if ((len >= 2 && strcmp(in + len - 2, ".o") == 0) ||
            (len >= 4 && strcmp(in + len - 4, ".obj") == 0) ||
            (len >= 2 && strcmp(in + len - 2, ".a") == 0)) {
            has_obj_input = true;
            break;
        }
        FILE *fprobe = fopen(in, "rb");
        if (fprobe) {
            char magic[8];
            if (fread(magic, 1, 8, fprobe) == 8 && memcmp(magic, "!<arch>\n", 8) == 0) {
                has_obj_input = true;
            } else {
                fseek(fprobe, 0, SEEK_SET);
                uint16_t machine = 0;
                if (fread(&machine, 2, 1, fprobe) == 1 && machine == ZERO_CC_IMAGE_FILE_MACHINE_AMD64) {
                    has_obj_input = true;
                }
            }
            fclose(fprobe);
            if (has_obj_input) break;
        }
    }

    if (has_obj_input || opts->input_count > 1 || opts->zerocc_link) {
        char obj_paths[ZERO_CC_MAX_INPUTS][512];
        int obj_temp[ZERO_CC_MAX_INPUTS];
        int obj_count = 0;
        CompileOptions obj_opts = *opts;
        obj_opts.emit_object = 1;
        obj_opts.emit_asm = 0;
        obj_opts.output_file = NULL;
        obj_opts.verbose = 0;

        for (int i = 0; i < opts->input_count; i++) {
            const char *in = opts->input_files[i];
            size_t len = strlen(in);
            bool is_ar = (len >= 2 && strcmp(in + len - 2, ".a") == 0);
            if (!is_ar) {
                FILE *fp = fopen(in, "rb");
                if (fp) {
                    char magic[8];
                    if (fread(magic, 1, 8, fp) == 8 && memcmp(magic, "!<arch>\n", 8) == 0) {
                        is_ar = true;
                    }
                    fclose(fp);
                }
            }
            if (is_ar) {
                char err[256];
                ZcAr ar;
                if (zc_ar_open(in, &ar, err, sizeof(err)) == 0) {
                    for (size_t m = 0; m < ar.member_count; m++) {
                        if (obj_count >= ZERO_CC_MAX_INPUTS) break;
                        snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "/tmp/zerocc_pe_%d_%d_%zu.obj",
                                 getpid(), i, m);
                        FILE *fout = fopen(obj_paths[obj_count], "wb");
                        if (fout) {
                            fwrite(ar.members[m].data, 1, ar.members[m].size, fout);
                            fclose(fout);
                            obj_temp[obj_count] = 1;
                            obj_count++;
                        }
                    }
                    zc_ar_free(&ar);
                    continue;
                }
            }

            bool is_obj = (len >= 2 && strcmp(in + len - 2, ".o") == 0) ||
                          (len >= 4 && strcmp(in + len - 4, ".obj") == 0);
            if (!is_obj) {
                FILE *fp = fopen(in, "rb");
                if (fp) {
                    uint16_t machine = 0;
                    if (fread(&machine, 2, 1, fp) == 1 && machine == ZERO_CC_IMAGE_FILE_MACHINE_AMD64) {
                        is_obj = true;
                    }
                    fclose(fp);
                }
            }

            if (is_obj) {
                snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "%s", in);
                obj_temp[obj_count] = 0;
                obj_count++;
            } else {
                snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "/tmp/zerocc_pe_%d_%d.obj",
                         getpid(), obj_count);
                obj_temp[obj_count] = 1;
                int r = compile_object_single(&obj_opts, in, obj_paths[obj_count]);
                if (r != 0) {
                    for (int k = 0; k < obj_count; k++) {
                        if (obj_temp[k]) unlink(obj_paths[k]);
                    }
                    return r;
                }
                obj_count++;
            }
        }

        const char *obj_ptrs[ZERO_CC_MAX_INPUTS];
        for (int i = 0; i < obj_count; i++) obj_ptrs[i] = obj_paths[i];

        ZeroCCPeOptions pe_opts;
        memset(&pe_opts, 0, sizeof(pe_opts));
        pe_opts.is_dll = (opts->is_shared != 0);
        pe_opts.is_gui = (opts->is_windows_gui != 0);
        pe_opts.dll_name = output;
        pe_opts.emit_seh = (opts->emit_seh != 0);
        pe_opts.gc_sections = (opts->gc_sections != 0);
        pe_opts.print_gc_sections = (opts->print_gc_sections != 0);

        bool ok = zero_cc_pe_link_objects(output, obj_ptrs, (size_t)obj_count, &pe_opts);

        for (int k = 0; k < obj_count; k++) {
            if (obj_temp[k]) unlink(obj_paths[k]);
        }

        if (!ok) {
            fprintf(stderr, "zerocc: error linking PE %s: %s\n",
                    opts->is_shared ? "DLL" : "executable", output);
            return 1;
        }
        if (opts->verbose) {
            printf("Successfully generated PE32+ %s: %s\n",
                   opts->is_shared ? "DLL" : "executable", output);
        }
        return 0;
    }

    ZeroCCCompiler *comp = jit_compile_tu(opts, opts->input_files[0], 0);
    if (!comp) return 1;
    ZeroCCPeOptions pe_opts;
    memset(&pe_opts, 0, sizeof(pe_opts));
    pe_opts.is_dll = (opts->is_shared != 0);
    pe_opts.is_gui = (opts->is_windows_gui != 0);
    pe_opts.emit_seh = (opts->emit_seh != 0);
    pe_opts.dll_name = output;
    bool ok = zero_cc_pe_write_binary_from_comp(output, comp, &pe_opts);
    zero_cc_compiler_free(comp);
    if (!ok) {
        fprintf(stderr, "zerocc: error writing PE %s: %s\n", opts->is_shared ? "DLL" : "executable", output);
        return 1;
    }
    if (opts->verbose) {
        printf("Successfully generated PE32+ %s: %s\n", opts->is_shared ? "DLL" : "executable", output);
    }
    return 0;
}

static int link_fat_binary(CompileOptions *opts) {
    if (opts->input_count < 1 || !opts->output_file) {
        fprintf(stderr, "zerocc: error: --fat requires input slice(s) and -o <output>\n");
        return 1;
    }
    const char *slice_files[ZERO_CC_MAX_INPUTS];
    for (int i = 0; i < opts->input_count; i++) {
        slice_files[i] = opts->input_files[i];
    }
    if (!zero_cc_macho_write_fat(opts->output_file, slice_files, (size_t)opts->input_count)) {
        fprintf(stderr, "zerocc: error: failed to create Mach-O universal fat binary '%s'\n", opts->output_file);
        return 1;
    }
    if (opts->verbose) {
        printf("Created Mach-O universal fat binary: %s (%d slices)\n", opts->output_file, opts->input_count);
    }
    return 0;
}

static int link_macho_binary(CompileOptions *opts) {
    if (opts->input_count == 0) return 1;
    const char *output = opts->output_file ? opts->output_file : (opts->is_shared ? "a.dylib" : "a.out");

    bool has_obj_input = false;
    for (int i = 0; i < opts->input_count; i++) {
        const char *in = opts->input_files[i];
        size_t len = strlen(in);
        if ((len >= 2 && strcmp(in + len - 2, ".o") == 0) ||
            (len >= 4 && strcmp(in + len - 4, ".obj") == 0) ||
            (len >= 2 && strcmp(in + len - 2, ".a") == 0)) {
            has_obj_input = true;
            break;
        }
        FILE *fprobe = fopen(in, "rb");
        if (fprobe) {
            char magic[8];
            if (fread(magic, 1, 8, fprobe) == 8 && memcmp(magic, "!<arch>\n", 8) == 0) {
                has_obj_input = true;
            } else {
                fseek(fprobe, 0, SEEK_SET);
                uint32_t magic32 = 0;
                if (fread(&magic32, 4, 1, fprobe) == 1 && magic32 == ZERO_CC_MH_MAGIC_64) {
                    has_obj_input = true;
                }
            }
            fclose(fprobe);
            if (has_obj_input) break;
        }
    }

    if (has_obj_input || opts->input_count > 1 || opts->zerocc_link) {
        char obj_paths[ZERO_CC_MAX_INPUTS][512];
        int obj_temp[ZERO_CC_MAX_INPUTS];
        int obj_count = 0;
        CompileOptions obj_opts = *opts;
        obj_opts.emit_object = 1;
        obj_opts.emit_asm = 0;
        obj_opts.output_file = NULL;
        obj_opts.verbose = 0;

        for (int i = 0; i < opts->input_count; i++) {
            const char *in = opts->input_files[i];
            size_t len = strlen(in);
            bool is_ar = (len >= 2 && strcmp(in + len - 2, ".a") == 0);
            if (!is_ar) {
                FILE *fp = fopen(in, "rb");
                if (fp) {
                    char magic[8];
                    if (fread(magic, 1, 8, fp) == 8 && memcmp(magic, "!<arch>\n", 8) == 0) {
                        is_ar = true;
                    }
                    fclose(fp);
                }
            }
            if (is_ar) {
                char err[256];
                ZcAr ar;
                if (zc_ar_open(in, &ar, err, sizeof(err)) == 0) {
                    for (size_t m = 0; m < ar.member_count; m++) {
                        if (obj_count >= ZERO_CC_MAX_INPUTS) break;
                        snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "/tmp/zerocc_macho_%d_%d_%zu.o",
                                 getpid(), i, m);
                        FILE *fout = fopen(obj_paths[obj_count], "wb");
                        if (fout) {
                            fwrite(ar.members[m].data, 1, ar.members[m].size, fout);
                            fclose(fout);
                            obj_temp[obj_count] = 1;
                            obj_count++;
                        }
                    }
                    zc_ar_free(&ar);
                    continue;
                }
            }

            bool is_obj = (len >= 2 && strcmp(in + len - 2, ".o") == 0) ||
                          (len >= 4 && strcmp(in + len - 4, ".obj") == 0);
            if (!is_obj) {
                FILE *fp = fopen(in, "rb");
                if (fp) {
                    uint32_t magic = 0;
                    if (fread(&magic, 4, 1, fp) == 1 && magic == ZERO_CC_MH_MAGIC_64) {
                        is_obj = true;
                    }
                    fclose(fp);
                }
            }

            if (is_obj) {
                snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "%s", in);
                obj_temp[obj_count] = 0;
                obj_count++;
            } else {
                snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "/tmp/zerocc_macho_%d_%d.o",
                         getpid(), obj_count);
                obj_temp[obj_count] = 1;
                int r = compile_object_single(&obj_opts, in, obj_paths[obj_count]);
                if (r != 0) {
                    for (int k = 0; k < obj_count; k++) {
                        if (obj_temp[k]) unlink(obj_paths[k]);
                    }
                    return r;
                }
                obj_count++;
            }
        }

        const char *obj_ptrs[ZERO_CC_MAX_INPUTS];
        for (int i = 0; i < obj_count; i++) obj_ptrs[i] = obj_paths[i];

        ZeroCCMachoOptions macho_opts;
        memset(&macho_opts, 0, sizeof(macho_opts));
        macho_opts.is_dylib = (opts->is_shared != 0);
        macho_opts.dylib_name = output;
        macho_opts.gc_sections = (opts->gc_sections != 0);
        macho_opts.print_gc_sections = (opts->print_gc_sections != 0);
        macho_opts.macos_version_min = opts->macos_version_min;
        ZeroCCISA target_isa = parse_target_arch(opts->target_arch);
        macho_opts.cputype = (target_isa == ISA_AARCH64) ? ZERO_CC_CPU_TYPE_ARM64 : ZERO_CC_CPU_TYPE_X86_64;

        bool ok = zero_cc_macho_link_objects(output, obj_ptrs, (size_t)obj_count, &macho_opts);

        for (int k = 0; k < obj_count; k++) {
            if (obj_temp[k]) unlink(obj_paths[k]);
        }

        if (!ok) {
            fprintf(stderr, "zerocc: error linking Mach-O %s: %s\n",
                    opts->is_shared ? "dylib" : "executable", output);
            return 1;
        }
        if (opts->verbose) {
            printf("Successfully generated Mach-O 64 %s: %s\n",
                   opts->is_shared ? "dylib" : "executable", output);
        }
        return 0;
    }

    /* Single C source file fast-path */
    ZeroCCCompiler *comp = jit_compile_tu(opts, opts->input_files[0], 0);
    if (!comp) return 1;
    ZeroCCMachoOptions macho_opts;
    memset(&macho_opts, 0, sizeof(macho_opts));
    macho_opts.is_dylib = (opts->is_shared != 0);
    macho_opts.dylib_name = output;
    macho_opts.macos_version_min = opts->macos_version_min;
    macho_opts.cputype = (comp->tgt.isa == ISA_AARCH64) ? ZERO_CC_CPU_TYPE_ARM64 : ZERO_CC_CPU_TYPE_X86_64;
    bool ok = zero_cc_macho_write_binary_from_comp(output, comp, &macho_opts);
    zero_cc_compiler_free(comp);
    if (!ok) {
        fprintf(stderr, "zerocc: error writing Mach-O %s: %s\n", opts->is_shared ? "dylib" : "executable", output);
        return 1;
    }
    if (opts->verbose) {
        printf("Successfully generated Mach-O 64 %s: %s\n", opts->is_shared ? "dylib" : "executable", output);
    }
    return 0;
}

static void pipeline_init(CompileOptions *opts, ZcLinkPipeline *pipe) {
    pipe->output = opts->output_file ? opts->output_file : "a.out";

    /* Get target ISA (also decides the intermediate-object strategy below). */
    ZeroCCISA target_isa = parse_target_arch(opts->target_arch);
    opts->zerocc_rt_linked = target_isa == ISA_X86_64 &&
        !opts->no_zerocc_rt && x86_zero_rt_archive_available(opts);
    if (opts->sysroot_path[0] && target_isa == ISA_X86_64 && !opts->no_zerocc_rt) {
        /* Task 7.3: the sysroot's libzerort.a carries the same complex ABI. */
        char rtp[1100];
        snprintf(rtp, sizeof rtp, "%s/lib/libzerort.a", opts->sysroot_path);
        if (access(rtp, R_OK) == 0) opts->zerocc_rt_linked = 1;
    }

    /* All target ISAs (x86-64, aarch64, riscv64, riscv32) default to direct
     * RAW binary object emission via elf_writer, validated by the 44/44 cross-ISA
     * QEMU gate.
     *
     * ZC_TEXT_AOT=1 serves as an escape hatch to route through text assembly +
     * the system cross-assembler. */
    int use_text = (getenv("ZC_TEXT_AOT") != NULL);

    /* T1: one intermediate object per input file; the system linker
     * combines them. (With ZC_TEXT_AOT the intermediates are .s files, which
     * gcc assembles and links in one step.) */
    if (opts->verbose) {
        printf("Generating intermediate %s...\n",
               use_text ? "assembly (per input)" : "object file(s)");
    }

    CompileOptions obj_opts = *opts;
    obj_opts.emit_object = !use_text;
    obj_opts.emit_asm = use_text;
    obj_opts.output_file = NULL;  /* explicit per-TU path passed below */
    obj_opts.verbose = 0;  /* Suppress verbose during object generation */

    if (opts->gen_deps) {
        if (!obj_opts.dep_target && !opts->dep_source_target && opts->output_file) {
            obj_opts.dep_target = opts->output_file;
        }
        if (!obj_opts.dep_file) {
            const char *ref = opts->output_file ? opts->output_file : "a.out";
            const char *dot = strrchr(ref, '.');
            if (dot) {
                size_t len = dot - ref;
                snprintf(pipe->default_link_dep_file, sizeof(pipe->default_link_dep_file), "%.*s.d", (int)len, ref);
            } else {
                snprintf(pipe->default_link_dep_file, sizeof(pipe->default_link_dep_file), "%s.d", ref);
            }
            obj_opts.dep_file = pipe->default_link_dep_file;
        }
    }

    pipe->target_isa = target_isa;
    pipe->use_text = use_text;
    pipe->obj_opts = obj_opts;
}

static int pipeline_compile_inputs(CompileOptions *opts, ZcLinkPipeline *pipe) {
    int use_text = pipe->use_text;
    char (*obj_paths)[512] = pipe->obj_paths;
    int *obj_temp = pipe->obj_temp;
    int obj_count = pipe->obj_count;
    const char **arch_paths = pipe->arch_paths;
    int arch_count = pipe->arch_count;
    CompileOptions obj_opts = pipe->obj_opts;

    if (opts->lto && !use_text) {
        ZeroCCLTOContext lto;
        zero_cc_lto_init(&lto);

        for (int i = 0; i < opts->input_count; i++) {
            const char *in = opts->input_files[i];
            size_t len = strlen(in);

            if (len >= 2 && strcmp(in + len - 2, ".a") == 0) {
                ZcAr ar;
                char ar_err[256];
                if (zc_ar_open(in, &ar, ar_err, sizeof(ar_err)) == 0) {
                    bool has_lto_member = false;
                    bool has_non_lto_member = false;
                    for (size_t m = 0; m < ar.member_count; m++) {
                        ZcElfObj mobj;
                        char m_err[256];
                        const char *mname = ar.members[m].name ? ar.members[m].name : in;
                        if (zc_elf_obj_load_mem(ar.members[m].data, ar.members[m].size,
                                                mname, &mobj, m_err, sizeof(m_err)) != 0) {
                            continue;
                        }
                        ZcSection *sec = zc_elf_find_section(&mobj, ".zc.lto");
                        if (sec && sec->size > 0 && sec->offset + sec->size <= mobj.size) {
                            has_lto_member = true;
                            char *lbuf = (char *)malloc(sec->size + 1);
                            if (lbuf) {
                                memcpy(lbuf, mobj.data + sec->offset, sec->size);
                                lbuf[sec->size] = '\0';
                                ZeroCCCompiler *tu = lto_compile_tu_phase1(opts, mname, lbuf, lto.tu_count);
                                free(lbuf);
                                if (!tu || zero_cc_lto_add_tu(&lto, tu) != 0) {
                                    if (tu) zero_cc_compiler_free(tu);
                                    if (lto.had_error) fprintf(stderr, "zerocc: error: %s\n", lto.error_msg);
                                    zc_elf_obj_free(&mobj);
                                    zc_ar_free(&ar);
                                    zero_cc_lto_cleanup(&lto);
                                    for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                                    return 1;
                                }
                            }
                        } else {
                            has_non_lto_member = true;
                            const ZcSection *symtab = zc_elf_symtab(&mobj);
                            if (symtab) {
                                for (size_t s = 0; s < symtab->sym_count; s++) {
                                    const ZcSymbol *sym = &symtab->syms[s];
                                    if (sym->shndx == SHN_UNDEF && sym->name && sym->name[0]) {
                                        zero_cc_lto_add_ext_root(&lto, sym->name);
                                    }
                                }
                            }
                        }
                        zc_elf_obj_free(&mobj);
                    }
                    if ((has_non_lto_member || !has_lto_member) && arch_count < 64) {
                        arch_paths[arch_count++] = in;
                    }
                    zc_ar_free(&ar);
                } else {
                    if (arch_count < 64) arch_paths[arch_count++] = in;
                }
                continue;
            }

            if (len >= 3 && (strcmp(in + len - 3, ".so") == 0 || strstr(in, ".so.") != NULL)) {
                if (pipe->shared_count < 64) pipe->shared_paths[pipe->shared_count++] = in;
                continue;
            }
            if (len >= 2 && strcmp(in + len - 2, ".o") == 0) {
                ZcElfObj oobj;
                char o_err[256];
                if (zc_elf_obj_load(in, &oobj, o_err, sizeof(o_err)) == 0) {
                    ZcSection *sec = zc_elf_find_section(&oobj, ".zc.lto");
                    if (sec && sec->size > 0 && sec->offset + sec->size <= oobj.size) {
                        char *lbuf = (char *)malloc(sec->size + 1);
                        if (lbuf) {
                            memcpy(lbuf, oobj.data + sec->offset, sec->size);
                            lbuf[sec->size] = '\0';
                            ZeroCCCompiler *tu = lto_compile_tu_phase1(opts, in, lbuf, lto.tu_count);
                            free(lbuf);
                            if (!tu || zero_cc_lto_add_tu(&lto, tu) != 0) {
                                if (tu) zero_cc_compiler_free(tu);
                                if (lto.had_error) fprintf(stderr, "zerocc: error: %s\n", lto.error_msg);
                                zc_elf_obj_free(&oobj);
                                zero_cc_lto_cleanup(&lto);
                                for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                                return 1;
                            }
                        }
                    } else {
                        const ZcSection *symtab = zc_elf_symtab(&oobj);
                        if (symtab) {
                            for (size_t s = 0; s < symtab->sym_count; s++) {
                                const ZcSymbol *sym = &symtab->syms[s];
                                if (sym->shndx == SHN_UNDEF && sym->name && sym->name[0]) {
                                    zero_cc_lto_add_ext_root(&lto, sym->name);
                                }
                            }
                        }
                        if (obj_count < ZERO_CC_MAX_INPUTS) {
                            snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "%s", in);
                            obj_temp[obj_count] = 0;
                            obj_count++;
                        }
                    }
                    zc_elf_obj_free(&oobj);
                } else if (obj_count < ZERO_CC_MAX_INPUTS) {
                    snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "%s", in);
                    obj_temp[obj_count] = 0;
                    obj_count++;
                }
                continue;
            }

            if (len >= 4 && strcmp(in + len - 4, ".zir") == 0) {
                fprintf(stderr, "zerocc: error: %s: textual IR input is "
                                "not supported with -flto yet\n", in);
                zero_cc_lto_cleanup(&lto);
                for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                return 1;
            }
            char *source = read_file(in);
            if (!source) {
                zero_cc_lto_cleanup(&lto);
                for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                return 1;
            }
            char *prep = preprocess_with_options(source, opts, in, obj_opts.dep_target);
            free(source);
            if (!prep) {
                zero_cc_lto_cleanup(&lto);
                for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                return 1;
            }
            ZeroCCCompiler *tu = lto_compile_tu_phase1(opts, in, prep, lto.tu_count);
            free(prep);
            if (!tu || zero_cc_lto_add_tu(&lto, tu) != 0) {
                if (tu) zero_cc_compiler_free(tu);
                if (lto.had_error) fprintf(stderr, "zerocc: error: %s\n", lto.error_msg);
                zero_cc_lto_cleanup(&lto);
                for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                return 1;
            }
        }

        if (lto.tu_count > 0) {
            if (zero_cc_lto_analyze(&lto) != 0 || zero_cc_lto_optimize_and_lower(&lto) != 0) {
                fprintf(stderr, "zerocc: error: %s\n",
                        lto.error_msg[0] ? lto.error_msg : "LTO optimization failed");
                zero_cc_lto_cleanup(&lto);
                for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                return 1;
            }
            for (int t = 0; t < lto.tu_count; t++) {
                if (obj_count >= ZERO_CC_MAX_INPUTS) {
                    fprintf(stderr, "zerocc: error: too many object files after LTO\n");
                    zero_cc_lto_cleanup(&lto);
                    for (int k = 0; k < obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                    return 1;
                }
                snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "/tmp/zerocc_%d_lto_%d.o",
                         getpid(), t);
                obj_temp[obj_count] = 1;
                int wr = write_compiled_object(lto.tus[t], &obj_opts, obj_paths[obj_count], NULL);
                if (wr != 0) {
                    zero_cc_lto_cleanup(&lto);
                    for (int k = 0; k <= obj_count; k++) if (obj_temp[k]) unlink(obj_paths[k]);
                    return wr;
                }
                obj_count++;
            }
        }
        zero_cc_lto_cleanup(&lto);
    } else {
        for (int i = 0; i < opts->input_count; i++) {
            const char *in = opts->input_files[i];
            size_t len = strlen(in);
            /* T2: pass through prebuilt objects and archives to the linker. */
            if (len >= 2 && strcmp(in + len - 2, ".a") == 0) {
                if (opts->zerocc_link && arch_count < 64) {
                    arch_paths[arch_count++] = in;
                } else if (use_text) {
                    fprintf(stderr, "Error: %s: archive input with -S is not "
                            "supported\n", in);
                    return 1;
                } else {
                    /* System linker: pass the archive through in the link cmd. */
                    if (arch_count < 64) arch_paths[arch_count++] = in;
                }
                continue;
            }
            if (len >= 3 && (strcmp(in + len - 3, ".so") == 0 || strstr(in, ".so.") != NULL)) {
                if (pipe->shared_count < 64) pipe->shared_paths[pipe->shared_count++] = in;
                continue;
            }
            if (len >= 2 && strcmp(in + len - 2, ".o") == 0) {
                snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "%s", in);
                obj_temp[obj_count] = 0;
                obj_count++;
                continue;
            }
            snprintf(obj_paths[obj_count], sizeof(obj_paths[0]), "/tmp/zerocc_%d_%d%s",
                     getpid(), obj_count, use_text ? ".s" : ".o");
            obj_temp[obj_count] = 1;
            int r = compile_object_single(&obj_opts, opts->input_files[i],
                                          obj_paths[obj_count]);
            if (r != 0) {
                fprintf(stderr, "Error: Compilation to object file failed\n");
                return r;
            }
            obj_count++;
        }
    }

    pipe->obj_count = obj_count;
    pipe->arch_count = arch_count;
    return 0;
}

static void pipeline_resolve_target(CompileOptions *opts, ZcLinkPipeline *pipe) {
    ZeroCCISA target_isa = pipe->target_isa;
    char (*obj_paths)[512] = pipe->obj_paths;
    int obj_count = pipe->obj_count;
    char *rt_path = pipe->rt_path;

    /* If target_arch wasn't explicitly set and we have input objects,
     * inspect the first ELF object to determine target_isa for linking. */
    if (!opts->target_arch && obj_count > 0) {
        FILE *f = fopen(obj_paths[0], "rb");
        if (f) {
            uint8_t hdr[20];
            if (fread(hdr, 1, 20, f) == 20 && hdr[0] == 0x7f && hdr[1] == 'E' &&
                hdr[2] == 'L' && hdr[3] == 'F') {
                uint16_t mach = (uint16_t)hdr[18] | ((uint16_t)hdr[19] << 8);
                if (mach == 40) target_isa = ISA_AARCH32;      /* EM_ARM */
                else if (mach == 183) target_isa = ISA_AARCH64;
                else if (mach == 243) target_isa = (hdr[4] == 1) ? ISA_RISCV32 : ISA_RISCV64;
                else if (mach == 62) target_isa = ISA_X86_64;
            }
            fclose(f);
        }
    }

    /* zero_rt runtime archive: build/lib/zero_rt.a, zero_rt_aarch64.a, or
     * zero_rt_riscv64.a next to this binary, or $ZERO_RT_A / $ZERO_RT_AARCH64_A /
     * $ZERO_RT_RISCV64_A. Auto-linked with --zerocc-link and provided as a
     * fallback archive after -lc -lm for the host/cross linker. */
    const char *rt_filename = "zero_rt.a";
    const char *env_var = "ZERO_RT_A";
    if (opts->is_shared && target_isa == ISA_X86_64) {
        /* Joint 10 Stage 2: shared libraries link ONLY the PIC hidden-visibility
         * compiler-support subset (zero_rt_pic.a), never full zero_rt.a (which
         * also defines malloc/errno/stdio and would collide with host libc). */
        rt_filename = "zero_rt_pic.a";
        env_var = "ZERO_RT_PIC_A";
    } else if (opts->baremetal) {
        rt_filename = "zero_rt_baremetal.a";
        env_var = "ZERO_RT_BAREMETAL_A";
        if (target_isa == ISA_RISCV32) {
            rt_filename = "zero_rt_baremetal_rv32.a";
            env_var = "ZERO_RT_BAREMETAL_RV32_A";
        } else if (target_isa == ISA_AARCH32) {
            if (opts->v6m) {
                rt_filename = "zero_rt_baremetal_v6m.a";
                env_var = "ZERO_RT_BAREMETAL_V6M_A";
            } else if (opts->is_thumb) {
                rt_filename = "zero_rt_baremetal_thumb.a";
                env_var = "ZERO_RT_BAREMETAL_THUMB_A";
            } else {
                rt_filename = "zero_rt_baremetal_arm.a";
                env_var = "ZERO_RT_BAREMETAL_ARM_A";
            }
        } else if (target_isa == ISA_RISCV64) {
            rt_filename = "zero_rt_baremetal_riscv64.a";
            env_var = "ZERO_RT_BAREMETAL_RISCV64_A";
        } else if (target_isa == ISA_AARCH64) {
            rt_filename = "zero_rt_baremetal_aarch64.a";
            env_var = "ZERO_RT_BAREMETAL_AARCH64_A";
        }
    } else {
        if (target_isa == ISA_AARCH64) {
            rt_filename = "zero_rt_aarch64.a";
            env_var = "ZERO_RT_AARCH64_A";
        } else if (target_isa == ISA_AARCH32) {
            rt_filename = "zero_rt_aarch32.a";
            env_var = "ZERO_RT_AARCH32_A";
        } else if (target_isa == ISA_RISCV64) {
            rt_filename = "zero_rt_riscv64.a";
            env_var = "ZERO_RT_RISCV64_A";
        } else if (target_isa == ISA_RISCV32) {
            rt_filename = "zero_rt_riscv32.a";
            env_var = "ZERO_RT_RISCV32_A";
        }
    }

    const char *rt_env = getenv(env_var);
    if (rt_env && rt_env[0]) {
        snprintf(rt_path, sizeof pipe->rt_path, "%s", rt_env);
    } else if (target_isa == ISA_X86_64 || target_isa == ISA_AARCH64 ||
               target_isa == ISA_AARCH32 ||
               target_isa == ISA_RISCV64 || target_isa == ISA_RISCV32) {
        char self[512];
        ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
        if (n > 0) {
            self[n] = 0;
            char *slash = strrchr(self, '/');
            if (slash) {
                *slash = '\0';
                snprintf(rt_path, sizeof pipe->rt_path, "%s/../lib/%s",
                         self, rt_filename);
            }
        }
    }

    /* Task 7.3: with a bundled sysroot the runtime archive is the sysroot's
     * slim libzerort.a (compiler-support members only): the full zero_rt.a
     * also defines malloc/free/stdio, which collide with the musl libc.a. */
    if (opts->sysroot_path[0] &&
        zc_driver_mode_select(opts)->runtime == ZC_RUNTIME_OWN_LINK &&
        !opts->baremetal) {
        rt_path[0] = '\0';
        char rtp[1100], exe[1024];
        snprintf(rtp, sizeof rtp, "%s/lib/libzerort.a", opts->sysroot_path);
        /* A bare RV32 musl prefix ships no libzerort.a; make builds the
         * same compiler-support subset next to zero_rt_riscv32.a. */
        if (opts->rv32_musl_prefix && zc_exe_dir(exe, sizeof exe))
            snprintf(rtp, sizeof rtp, "%s/../lib/zero_rt_riscv32_%ssupport.a",
                     exe, opts->no_fpu ? "soft_" : "");
        /* Keep the expected path even when missing (Sprint 979): use
         * sites access()-check before linking it, and the missing-archive
         * diagnostic needs the path to name. */
        snprintf(rt_path, sizeof pipe->rt_path, "%s", rtp);
    }

    pipe->target_isa = target_isa;
}

/* Sprint 979: a missing zero_rt archive used to be silently omitted from
 * the link, surfacing only as undefined references to compiler-support
 * helpers (zc_shl128_v, zc_ext80_complex_product, zc_shl64, ...) on a
 * cold tree where only the compiler binary was built. Name the expected
 * archive and the remedy when a link fails without it. */
static void pipeline_note_missing_rt(CompileOptions *opts, ZcLinkPipeline *pipe) {
    if (opts->no_zerocc_rt || !pipe->rt_path[0]) return;
    if (access(pipe->rt_path, R_OK) == 0) return;
    fprintf(stderr,
            "Error: zero_rt archive not found at %s; compiler-support "
            "symbols (zc_*) cannot resolve. Build it (make all) or point "
            "the matching ZERO_RT_*_A environment variable at it.\n",
            pipe->rt_path);
}

static int pipeline_link_zerocc(CompileOptions *opts, ZcLinkPipeline *pipe) {
    ZeroCCISA target_isa = pipe->target_isa;
    int use_text = pipe->use_text;
    char (*obj_paths)[512] = pipe->obj_paths;
    int *obj_temp = pipe->obj_temp;
    int obj_count = pipe->obj_count;
    const char **arch_paths = pipe->arch_paths;
    int arch_count = pipe->arch_count;
    char *rt_path = pipe->rt_path;
    const char *output = pipe->output;

    if (target_isa != ISA_X86_64 && target_isa != ISA_AARCH64 &&
        target_isa != ISA_AARCH32 && target_isa != ISA_RISCV64 &&
        target_isa != ISA_RISCV32) {
        fprintf(stderr,
                "Error: --zerocc-link currently links x86-64, aarch64, "
                "riscv64, and riscv32 objects only\n");
        for (int i = 0; i < obj_count; i++) unlink(obj_paths[i]);
        return 1;
    }
    if (use_text) {
        fprintf(stderr, "Error: --zerocc-link cannot combine with "
                "ZC_TEXT_AOT\n");
        for (int i = 0; i < obj_count; i++) unlink(obj_paths[i]);
        return 1;
    }
    /* Joint 5 slice 2 (Sprint 1475): features the mode table says this
     * mode cannot run are diagnosed by name before linking, instead of
     * surfacing as a generic linker section error. */
    {
        const ZcDriverModeRow *row = zc_driver_mode_select(opts);
        static const char *const known[] = {
            ".text", ".rodata", ".data", ".bss", ".init_array",
            ".fini_array", ".preinit_array", ".eh_frame", ".note",
            ".comment", ".debug", ".zc.", ".gnu.", ".sdata", ".sbss",
            ".isr_vector", ".vectors", ".noinit", NULL
        };
        for (int i = 0; i < obj_count; i++) {
            ZcElfObj obj;
            char err[256];
            if (zc_elf_obj_load(obj_paths[i], &obj, err, sizeof err) != 0)
                continue; /* linker reports malformed inputs */
            const char *bad = NULL;
            for (int si = 1; si < obj.shnum && !bad; si++) {
                const ZcSection *sec = &obj.secs[si];
                if (!sec->name || !sec->size) continue;
                if ((!row->tls || target_isa != ISA_X86_64) &&
                    (strcmp(sec->name, ".tdata") == 0 ||
                     strcmp(sec->name, ".tbss") == 0))
                    bad = "_Thread_local (TLS)";
                else if (!row->custom_sections && (sec->flags & 0x2) &&
                         sec->type == 1) { /* SHF_ALLOC + SHT_PROGBITS */
                    bool ok = false;
                    for (int k = 0; known[k]; k++)
                        if (strncmp(sec->name, known[k], strlen(known[k])) == 0)
                            ok = true;
                    if (!ok) bad = "custom";
                }
                if (bad) {
                    char feature[160];
                    snprintf(feature, sizeof feature, "%s section '%s'",
                             bad, sec->name);
                    zc_driver_mode_unsupported(row, feature);
                }
            }
            zc_elf_obj_free(&obj);
            if (bad) {
                for (int j = 0; j < obj_count; j++)
                    if (obj_temp[j]) unlink(obj_paths[j]);
                return 1;
            }
        }
    }
    if (opts->verbose) {
        printf("Linking with ZeroCC's own linker...\n");
    }
    char link_err[1024];
    if (opts->is_shared) {
        if (target_isa != ISA_X86_64 && target_isa != ISA_AARCH64 && target_isa != ISA_RISCV64) {
            fprintf(stderr, "Error: -shared with --zerocc-link supports x86-64, aarch64, and riscv64 ELF64 only\n");
            for (int i = 0; i < obj_count; i++) if (obj_temp[i]) unlink(obj_paths[i]);
            return 1;
        }
        const char *objs_ref[ZERO_CC_MAX_INPUTS];
        for (int i = 0; i < obj_count; i++) objs_ref[i] = obj_paths[i];
        static char resolved_so[32][1024];
        static char resolved_ar[32][1024];
        int n_rso = 0, n_rar = 0;
        const char *shared_in[96];
        int shared_in_count = 0;
        for (int i = 0; i < pipe->shared_count && shared_in_count < 96; i++) {
            shared_in[shared_in_count++] = pipe->shared_paths[i];
        }
        for (int li = 0; li < opts->lib_count; li++) {
            const char *lflag = opts->libs[li];
            const char *lname = (strncmp(lflag, "-l", 2) == 0) ? (lflag + 2) : lflag;
            if (!lname || !lname[0]) continue;
            for (int pi = 0; pi < opts->lib_path_count; pi++) {
                char cand[1024];
                snprintf(cand, sizeof(cand), "%s/lib%s.so", opts->lib_paths[pi], lname);
                if (access(cand, R_OK) == 0 && n_rso < 32 && shared_in_count < 96) {
                    snprintf(resolved_so[n_rso], sizeof(resolved_so[0]), "%s", cand);
                    shared_in[shared_in_count++] = resolved_so[n_rso++];
                    break;
                }
                snprintf(cand, sizeof(cand), "%s/lib%s.a", opts->lib_paths[pi], lname);
                if (access(cand, R_OK) == 0 && n_rar < 32 && arch_count < 64) {
                    snprintf(resolved_ar[n_rar], sizeof(resolved_ar[0]), "%s", cand);
                    arch_paths[arch_count++] = resolved_ar[n_rar++];
                    break;
                }
            }
        }
        if (!opts->no_zerocc_rt && target_isa == ISA_X86_64 &&
            rt_path[0] && access(rt_path, R_OK) == 0 && arch_count < 64) {
            arch_paths[arch_count++] = rt_path;
        }
        ZcSharedLinkOpts sopts = {0};
        sopts.soname = opts->soname;
        sopts.shared_libs = shared_in;
        sopts.shared_lib_count = shared_in_count;
        sopts.allow_undefined = true;
        int lr = zero_cc_link_shared(output, objs_ref, obj_count,
                                     arch_paths, arch_count,
                                     &sopts, link_err, sizeof(link_err));
        for (int i = 0; i < obj_count; i++) if (obj_temp[i]) unlink(obj_paths[i]);
        if (lr != 0) {
            fprintf(stderr, "Error: own-linker -shared failed: %s\n", link_err);
            return 1;
        }
        return 0;
    }
    const char *objs_ref[ZERO_CC_MAX_INPUTS + 4];
    int ref_count = 0;
    char sys_crt1[1100];
    char sys_asan_heap[1100];
    char sys_libc[1100], sys_libm[1100], sys_libgcc[1100];
    const char *sys_archs[3] = { NULL, NULL, NULL };
    if (opts->sysroot_path[0] && !opts->baremetal) {
        /* Task 7.3: crt1 first, then user objects; libc/libm as archives
         * (pulled on demand).  No host path involved.  crti.o/crtn.o are
         * shipped in the sysroot for system-linker use but not linked
         * here: they only carry legacy .init/.fini sections, which the
         * own linker does not merge and musl's init_array start-up does
         * not need. */
        snprintf(sys_crt1, sizeof sys_crt1, "%s/lib/crt1.o", opts->sysroot_path);
        snprintf(sys_libc, sizeof sys_libc, "%s/lib/libc.a", opts->sysroot_path);
        snprintf(sys_libm, sizeof sys_libm, "%s/lib/libm.a", opts->sysroot_path);
        snprintf(sys_libgcc, sizeof sys_libgcc, "%s/lib/libgcc.a", opts->sysroot_path);
        if (access(sys_crt1, R_OK) != 0) {
            fprintf(stderr, "Error: bundled sysroot %s has no lib/crt1.o "
                    "(build the per-ISA musl archives: tools/toolchain/"
                    "build_sysroot.sh / make sysroot-cross)\n", opts->sysroot_path);
            for (int i = 0; i < obj_count; i++) if (obj_temp[i]) unlink(obj_paths[i]);
            return 1;
        }
        if (!opts->rv32_musl_prefix ||
            !pipeline_defines_start(obj_paths, obj_count))
            objs_ref[ref_count++] = sys_crt1;
        sys_archs[0] = sys_libc;
        if (access(sys_libm, R_OK) == 0) sys_archs[1] = sys_libm;
        /* A musl prefix's libgcc.a carries debug sections the built-in
         * linker cannot place; zero_rt's support members replace it. */
        if (!opts->rv32_musl_prefix && access(sys_libgcc, R_OK) == 0) sys_archs[2] = sys_libgcc;
        if (opts->verbose) printf("Linking bundled sysroot: %s\n", opts->sysroot_path);
    }
    for (int i = 0; i < obj_count; i++) objs_ref[ref_count++] = obj_paths[i];
    if (zc_bundled_asan(opts, target_isa)) {
        snprintf(sys_asan_heap, sizeof sys_asan_heap, "%s/lib/asan_heap_musl.o", opts->sysroot_path);
        if (access(sys_asan_heap, R_OK) != 0) {
            fprintf(stderr, "Error: bundled sysroot %s has no native heap ASan runtime\n", opts->sysroot_path);
            for (int i = 0; i < obj_count; i++) if (obj_temp[i]) unlink(obj_paths[i]);
            return 1;
        }
        /* Eager input: even allocations reached from inside libc must see
         * the replacement before the archive resolver processes libc.a. */
        objs_ref[ref_count++] = sys_asan_heap;
        if (opts->verbose) printf("Linking bundled heap ASan: %s\n", sys_asan_heap);
    }

    /* -fsanitize=leak (Sprint 169): the leak report lives in the
     * freestanding zero_rt heap, so the stub must route main through
     * zeroc_leak_main_wrapper (which enables the atexit report). The
     * flag is a no-op for host-linked / JIT builds - the host allocator
     * cannot be inspected (use the host LSan/Valgrind there). */
    const char *entry_wrapper = NULL;
    if (opts->sanitize_leak && !opts->sysroot_path[0]) {
        if (!opts->no_zerocc_rt && rt_path[0] && access(rt_path, R_OK) == 0) {
            entry_wrapper = "zeroc_leak_main_wrapper";
        } else {
            fprintf(stderr,
                    "zerocc: note: -fsanitize=leak is freestanding-only "
                    "and zero_rt is not linked (--no-zerocc-rt or zero_rt "
                    "missing); the atexit leak report is disabled\n");
        }
    }

    static char resolved_libs[32][1024];
    int resolved_lib_count = 0;
    for (int li = 0; li < opts->lib_count; li++) {
        const char *lflag = opts->libs[li];
        const char *lname = (strncmp(lflag, "-l", 2) == 0) ? (lflag + 2) : lflag;
        if (!lname || !lname[0]) continue;
        bool found = false;
        for (int pi = 0; pi < opts->lib_path_count; pi++) {
            if (resolved_lib_count >= 32) break;
            snprintf(resolved_libs[resolved_lib_count], sizeof(resolved_libs[0]),
                     "%s/lib%s.a", opts->lib_paths[pi], lname);
            if (access(resolved_libs[resolved_lib_count], R_OK) == 0) {
                if (arch_count < 64) {
                    arch_paths[arch_count++] = resolved_libs[resolved_lib_count];
                }
                resolved_lib_count++;
                found = true;
                break;
            }
        }
        if (!found && opts->sysroot_path[0] &&
            strcmp(lname, "c") != 0 && strcmp(lname, "m") != 0 &&
            strcmp(lname, "pthread") != 0 && strcmp(lname, "dl") != 0 &&
            strcmp(lname, "rt") != 0 && resolved_lib_count < 32) {
            snprintf(resolved_libs[resolved_lib_count], sizeof(resolved_libs[0]),
                     "%s/lib/lib%s.a", opts->sysroot_path, lname);
            if (access(resolved_libs[resolved_lib_count], R_OK) == 0) {
                if (arch_count < 64) {
                    arch_paths[arch_count++] = resolved_libs[resolved_lib_count];
                }
                resolved_lib_count++;
            }
        }
    }

    for (int k = 0; k < 3; k++)
        if (sys_archs[k] && arch_count < 64) arch_paths[arch_count++] = sys_archs[k];

    if (!opts->no_zerocc_rt && rt_path[0] && access(rt_path, R_OK) == 0
        && arch_count < 64) {
        arch_paths[arch_count++] = rt_path;
        if (opts->verbose) printf("Linking zero_rt: %s\n", rt_path);
    }

    /* Task 7.1b: zero_rt_riscv32.a now provides __*di3 directly in
     * int128.o, so only fall back to the external musl-cross libgcc.a
     * shim when zero_rt is disabled (--no-zerocc-rt). */
    if (!opts->baremetal && opts->no_zerocc_rt && target_isa == ISA_RISCV32 && arch_count < 64) {
        char musl_prefix[512];
        char gcc_path[600];
        if (zc_rv32_musl_prefix(musl_prefix, sizeof musl_prefix, true) == ZC_RV32_MUSL_OK) {
            snprintf(gcc_path, sizeof gcc_path, "%s/lib/libgcc.a", musl_prefix);
            if (access(gcc_path, R_OK) == 0) {
                arch_paths[arch_count++] = gcc_path;
                if (opts->verbose) printf("Linking rv32 libgcc shim: %s\n", gcc_path);
            }
        }
    }

    ZcLinkOpts lopts = {0};
    lopts.linker_script = opts->linker_script;
    lopts.baremetal = opts->baremetal ? true : false;
    /* `make` builds no bare-metal runtime for AArch64 or RV64. */
    lopts.need_startup = opts->baremetal && !opts->no_zerocc_rt &&
        (target_isa == ISA_AARCH64 || target_isa == ISA_RISCV64) &&
        !(pipe->rt_path[0] && access(pipe->rt_path, R_OK) == 0);
    lopts.is_thumb = opts->is_thumb || opts->v6m; /* ARMv6-M is Thumb only */
    lopts.entry_wrapper = entry_wrapper;
    lopts.pie = opts->zerocc_link_pie ? true : false;
    lopts.gc_sections = (opts->gc_sections || (opts->lto && !opts->gc_sections_explicit)) ? true : false;
    lopts.print_gc_sections = opts->print_gc_sections ? true : false;
    lopts.entry_symbol = opts->entry_symbol;
    lopts.undefined_syms = opts->undefined_syms;
    lopts.undefined_sym_count = opts->undefined_sym_count;

    int lr = zero_cc_link_exec_ext(output, objs_ref, ref_count,
                                   arch_paths, arch_count,
                                   &lopts, link_err,
                                   sizeof link_err);
    for (int i = 0; i < obj_count; i++) {
        if (obj_temp[i] && !getenv("ZC_KEEP_OBJ")) unlink(obj_paths[i]);
    }
    if (lr != 0) {
        fprintf(stderr, "Error: linking failed: %s\n", link_err);
        pipeline_note_missing_rt(opts, pipe);
        return 1;
    }
    return 0;
}

static int pipeline_link_system(CompileOptions *opts, ZcLinkPipeline *pipe) {
    ZeroCCISA target_isa = pipe->target_isa;
    char (*obj_paths)[512] = pipe->obj_paths;
    int obj_count = pipe->obj_count;
    const char **arch_paths = pipe->arch_paths;
    int arch_count = pipe->arch_count;
    char *rt_path = pipe->rt_path;
    const char *output = pipe->output;

    char all_objs[65536] = "";
    for (int i = 0; i < obj_count; i++) {
        strncat(all_objs, " ", sizeof(all_objs) - strlen(all_objs) - 1);
        strncat(all_objs, obj_paths[i], sizeof(all_objs) - strlen(all_objs) - 1);
    }
    for (int i = 0; i < arch_count; i++) {
        strncat(all_objs, " ", sizeof(all_objs) - strlen(all_objs) - 1);
        strncat(all_objs, arch_paths[i], sizeof(all_objs) - strlen(all_objs) - 1);
    }
    for (int i = 0; i < pipe->shared_count; i++) {
        strncat(all_objs, " ", sizeof(all_objs) - strlen(all_objs) - 1);
        strncat(all_objs, pipe->shared_paths[i], sizeof(all_objs) - strlen(all_objs) - 1);
    }

    if (opts->verbose) {
        printf("Linking with system linker...\n");
    }

    /* Invoke system linker (gcc) to create executable. cmd is sized to
     * hold all_objs (up to ZERO_CC_MAX_INPUTS temp paths) plus flags/libs. */
    char cmd[131072];

    /* Select appropriate linker based on target ISA.  (RV32 is NOT here:
     * it has no stock cross musl and links through the explicit-musl
     * command below, which discovers its prefix - see zc_rv32_musl_prefix.) */
    const char *linker = "gcc";
    const char *abi_flags = "-no-pie";
    char arm_flags[160];
    const char *static_flag = "";   /* cross targets need a static binary to run under QEMU */
    if (target_isa == ISA_X86_64) {
        if (opts->is_shared) abi_flags = "-shared -Wl,-z,text";
        else if (opts->link_pie) abi_flags = "-pie";
    } else if (target_isa == ISA_AARCH64) {
        linker = "aarch64-linux-gnu-gcc";
        abi_flags = opts->is_shared ? "-mabi=lp64 -march=armv8-a -shared -Wl,-z,text"
                  : opts->link_pie  ? "-mabi=lp64 -march=armv8-a -pie"
                                    : "-mabi=lp64 -march=armv8-a";
        static_flag = opts->is_shared ? "" : "-static";
    } else if (target_isa == ISA_RISCV64) {
        linker = "riscv64-linux-gnu-gcc";
        /* Sprint 693: assembling/linking inputs that use RVV or the
         * Zvfhmin converts needs the matching -march, or GNU as
         * rejects vfwcvt/vfncvt in text inputs. */
        abi_flags = opts->is_shared ? "-mabi=lp64d -march=rv64gc -shared -Wl,-z,text"
                  : (opts->has_zvfhmin && opts->has_rvv) ? "-mabi=lp64d -march=rv64gcv_zvfhmin"
                  : opts->has_zvfhmin ? "-mabi=lp64d -march=rv64gc_zvfhmin"
                  : opts->has_rvv     ? "-mabi=lp64d -march=rv64gcv"
                                      : "-mabi=lp64d -march=rv64gc";
        static_flag = opts->is_shared ? "" : "-static";
    } else if (target_isa == ISA_AARCH32) {
        linker = "arm-linux-gnueabihf-gcc";
        /* Joint 10.5c: -shared/-pie forward to the system linker. */
        const char *pic_link = opts->is_shared ? " -shared -Wl,-z,text"
                             : opts->link_pie ? " -pie" : "";
        if (opts->is_thumb) {
            snprintf(arm_flags, sizeof(arm_flags), "-mthumb%s", pic_link);
        } else {
            snprintf(arm_flags, sizeof(arm_flags), "-mabi=aapcs-linux -march=armv7ve %s%s",
                     zero_cc_get_target_traits(target_isa)->system_cc_float_flag, pic_link);
        }
        abi_flags = arm_flags;
        static_flag = opts->is_shared ? "" : "-static";
    }

    char lib_args[1024] = "";
    for (int i = 0; i < opts->lib_path_count; i++) {
        strncat(lib_args, " -L", sizeof(lib_args) - strlen(lib_args) - 1);
        strncat(lib_args, opts->lib_paths[i], sizeof(lib_args) - strlen(lib_args) - 1);
    }
    for (int i = 0; i < opts->lib_count; i++) {
        strncat(lib_args, " ", sizeof(lib_args) - strlen(lib_args) - 1);
        strncat(lib_args, opts->libs[i], sizeof(lib_args) - strlen(lib_args) - 1);
    }

    char gc_args[1024] = "";
    if (opts->gc_sections || (opts->lto && !opts->gc_sections_explicit)) {
        strncat(gc_args, " -Wl,--gc-sections", sizeof(gc_args) - strlen(gc_args) - 1);
    }
    if (opts->print_gc_sections) {
        strncat(gc_args, " -Wl,--print-gc-sections", sizeof(gc_args) - strlen(gc_args) - 1);
    }
    if (opts->entry_symbol) {
        char e_buf[256];
        snprintf(e_buf, sizeof(e_buf), " -Wl,-e,%s", opts->entry_symbol);
        strncat(gc_args, e_buf, sizeof(gc_args) - strlen(gc_args) - 1);
    }
    if (opts->soname) {
        char s_buf[256];
        snprintf(s_buf, sizeof(s_buf), " -Wl,-soname,%s", opts->soname);
        strncat(gc_args, s_buf, sizeof(gc_args) - strlen(gc_args) - 1);
    }
    for (int i = 0; i < opts->undefined_sym_count; i++) {
        char u_buf[256];
        snprintf(u_buf, sizeof(u_buf), " -Wl,-u,%s", opts->undefined_syms[i]);
        strncat(gc_args, u_buf, sizeof(gc_args) - strlen(gc_args) - 1);
    }

    if (target_isa == ISA_RISCV32 && opts->is_shared) {
        snprintf(cmd, sizeof(cmd),
                 "riscv64-linux-gnu-gcc -march=rv32gc %s -shared -Wl,-z,text -nostdlib "
                 "%s -o %s%s%s 2>&1",
                 zero_cc_get_target_traits(target_isa)->system_cc_float_flag, all_objs, output, lib_args, gc_args);
    } else if (target_isa == ISA_RISCV32) {
        char musl_prefix[512];
        if (zc_rv32_musl_prefix(musl_prefix, sizeof musl_prefix, true) != ZC_RV32_MUSL_OK) {
            fprintf(stderr,
                    "Error: no usable hard-float (ilp32d) RV32 musl-cross prefix.  "
                    "Set ZC_RV32_MUSL to a prefix containing lib/ (crt1.o, crti.o, libc.a, "
                    "libgcc.a, crtn.o), or run tools/toolchain/setup_musl_cross.sh "
                    "--arch riscv32 --ccbin riscv64-linux-gnu-gcc --extra "
                    "'-march=rv32gc -mabi=ilp32d' --host riscv32-linux-musl.\n");
            for (int i = 0; i < obj_count; i++) unlink(obj_paths[i]);
            return 1;
        }
        /* zero_rt_riscv32.a as a fallback archive after libc (parity with
         * the other ISAs' system link): supplies zero_rt-only symbols
         * (threads, __int128 math, zero_san __zerocsan_report, ...).  It
         * never shadows musl (listed after libc.a). */
        char rt_arg[2100] = "";
        if (!opts->no_zerocc_rt && (!opts->is_shared || target_isa == ISA_X86_64) &&
            rt_path[0] && access(rt_path, R_OK) == 0) {
            snprintf(rt_arg, sizeof(rt_arg), " %s", rt_path);
        }
        snprintf(cmd, sizeof(cmd),
                 "riscv64-linux-gnu-gcc -march=rv32gc %s -static -no-pie -Wl,-m,elf32lriscv -nostdlib "
                 "%s/lib/crt1.o %s/lib/crti.o "
                 "%s "
                 "%s/lib/libc.a %s/lib/libgcc.a%s %s/lib/crtn.o "
                 "-o %s%s%s 2>&1",
                 zero_cc_get_target_traits(target_isa)->system_cc_float_flag,
                 musl_prefix, musl_prefix,
                 all_objs,
                 musl_prefix, musl_prefix, rt_arg, musl_prefix,
                 output, lib_args, gc_args);
    } else {
        char rt_arg[2100] = "";
        if (!opts->no_zerocc_rt && (!opts->is_shared || target_isa == ISA_X86_64) &&
            rt_path[0] && access(rt_path, R_OK) == 0) {
            snprintf(rt_arg, sizeof(rt_arg), " %s", rt_path);
        }
        char pgo_arg[1024] = "";
        if (opts->profile_generate) {
            char self_exe[512];
            ssize_t n_self = readlink("/proc/self/exe", self_exe, sizeof(self_exe) - 1);
            if (n_self > 0) {
                self_exe[n_self] = '\0';
                char *slash = strrchr(self_exe, '/');
                if (slash) {
                    *slash = '\0';
                    char pgo_obj[1024];
                    snprintf(pgo_obj, sizeof(pgo_obj), "%s/../obj/src/zero_cc/jit/pgo_runtime.o", self_exe);
                    if (access(pgo_obj, R_OK) == 0) {
                        snprintf(pgo_arg, sizeof(pgo_arg), " %.1020s", pgo_obj);
                    }
                }
            }
        }
        if (opts->sanitize_address) {
            char self_exe[1024];
            ssize_t n_self = readlink("/proc/self/exe", self_exe, sizeof(self_exe) - 1);
            if (n_self > 0) {
                self_exe[n_self] = '\0';
                char *slash = strrchr(self_exe, '/');
                if (slash) {
                    *slash = '\0';
                    ZeroCCISA asan_isa = parse_target_arch(opts->target_arch);
                    const char *rt_dir = "zero_rt";
                    if (asan_isa == ISA_AARCH64) rt_dir = "zero_rt_aarch64";
                    else if (asan_isa == ISA_AARCH32) rt_dir = "zero_rt_aarch32";
                    else if (asan_isa == ISA_RISCV64) rt_dir = "zero_rt_riscv64";
                    else if (asan_isa == ISA_RISCV32) rt_dir = "zero_rt_riscv32";
                    static const char *const asan_objs[] = {"asan.o", "os.o", "exit.o"};
                    for (size_t ai = 0; ai < 3; ai++) {
                        char asan_obj[1024];
                        snprintf(asan_obj, sizeof(asan_obj), "%.900s/../obj/%.60s/%.40s", self_exe, rt_dir, asan_objs[ai]);
                        if (access(asan_obj, R_OK) == 0) {
                            strncat(pgo_arg, " ", sizeof(pgo_arg) - strlen(pgo_arg) - 1);
                            strncat(pgo_arg, asan_obj, sizeof(pgo_arg) - strlen(pgo_arg) - 1);
                        }
                    }
                }
            }
        }
        const char *defsym_arg = opts->is_shared ? "" : " -Wl,--defsym=link_error=0";
        if (target_isa != ISA_AARCH32 || opts->is_shared || opts->link_pie) {
            snprintf(cmd, sizeof(cmd),
                     "%s %s %s%s -o %s %s%s -lc -lm%s%s%s 2>&1",
                     linker, abi_flags, static_flag, defsym_arg, output, all_objs, pgo_arg, rt_arg,
                     lib_args, gc_args);
        } else if (!zc_arm_musl_link_cmd(cmd, sizeof cmd, linker, abi_flags, output, all_objs,
                                         pgo_arg, rt_arg, lib_args, gc_args)) {
            for (int i = 0; i < obj_count; i++) unlink(obj_paths[i]);
            return 1;
        }
    }

    if (opts->verbose) {
        printf("  %s\n", cmd);
    }

    int ret = system(cmd);

    /* Clean up temporary object files */
    for (int i = 0; i < obj_count; i++) {
        if (!getenv("ZC_KEEP_OBJ")) unlink(obj_paths[i]);
    }

    if (ret != 0) {
        fprintf(stderr, "Error: Linking failed\n");
        pipeline_note_missing_rt(opts, pipe);
        return 1;
    }

    if (opts->verbose) {
        printf("%s created: %s\n", opts->is_shared ? "Shared library" : "Executable", output);
    }

    return 0;
}

int compile_and_link(CompileOptions *opts) {
    if (opts->is_pe) return link_pe_executable(opts);
    if (opts->is_fat) return link_fat_binary(opts);
    if (opts->is_macho) return link_macho_binary(opts);

    ZcLinkPipeline pipe;
    memset(&pipe, 0, sizeof pipe);
    pipeline_init(opts, &pipe);
    int cr = pipeline_compile_inputs(opts, &pipe);
    if (cr != 0) return cr;
    pipeline_resolve_target(opts, &pipe);
    if (opts->zerocc_link) return pipeline_link_zerocc(opts, &pipe);
    return pipeline_link_system(opts, &pipe);
}
