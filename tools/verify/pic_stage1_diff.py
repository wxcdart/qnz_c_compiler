#!/usr/bin/env python3
"""Joint 10 Stage 1 (PIC-lite) Differential Verification Gate (Sprint 1510).

Verifies x86-64 ELF PIC-lite (-fPIC/-fPIE/-shared/-pie) end-to-end:
  1. readelf relocation contract & raw (-c) vs text (-S) parity at -O0..-O3:
       - zero R_X86_64_64 relocations in .text
       - static/hidden symbols -> R_X86_64_PC32
       - default/protected/weak/extern address loads -> R_X86_64_REX_GOTPCRELX
       - direct calls -> R_X86_64_PLT32
       - capturing nested-function trampolines -> zero R_X86_64_64 in .text
  2. Differential shared library (.so) execution vs
       `gcc -shared -fPIC -fno-semantic-interposition` at -O0..-O3:
       - ET_DYN ELF header, zero DT_TEXTREL
       - identical stdout & exit code across globals, pointers, ctors/dtors,
         visibility, weak symbols, string literals, and nested callbacks
  3. dlopen smoke:
       - system glibc dlopen/dlsym/dladdr/dlclose on a zerocc-built .so
       - ZeroCC in-process loader (zero_rt/dlfcn/dynlink.c: zc_dlopen/zc_dlsym/
         zc_dladdr/zc_dlclose) on the same zerocc-built .so
  4. -fPIE -pie executable & driver flag contract:
       - ET_DYN PIE with zero DT_TEXTREL and correct execution
       - zero warnings on x86-64 ELF -fPIC/-fPIE/-fno-semantic-interposition
       - non-x86-64 ELF (--target aarch64) still warns on -fPIC and refuses -shared
       - -shared -static and -shared --zerocc-link refuse loudly
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

REPO = find_repo_root()
DYNLINK_C = REPO / "zero_rt" / "dlfcn" / "dynlink.c"

RELOC_PROBE_SRC = r"""
extern int ext_var;
extern int ext_fn(int);

static int loc_var = 11;
__attribute__((visibility("hidden"))) int hid_var = 22;
__attribute__((visibility("protected"))) int prot_var = 33;
int def_var = 44;
__attribute__((weak)) int weak_var = 55;

static int loc_fn(int x) { return x + 2; }
int def_fn(int x) { return x + 1; }

int *p_loc(void) { return &loc_var; }
int *p_hid(void) { return &hid_var; }
int *p_prot(void) { return &prot_var; }
int *p_def(void) { return &def_var; }
int *p_weak(void) { return &weak_var; }
int *p_ext(void) { return &ext_var; }

int (*f_loc(void))(int) { return &loc_fn; }
int (*f_def(void))(int) { return &def_fn; }
int (*f_ext(void))(int) { return &ext_fn; }

const char *get_banner(void) { return "zerocc-pic-stage1"; }

int call_all(int x) {
    return loc_fn(x) + def_fn(x) + ext_fn(x);
}

int nested_callback(int base, int x) {
    int add_base(int v) { return base + v; }
    int (* volatile fp)(int) = add_base;
    return fp(x);
}
"""

DIFF_SO_SRC = r"""
extern int host_bias;
extern int host_scale(int x);

static int loc_counter = 10;
__attribute__((visibility("hidden"))) int hid_factor = 3;
__attribute__((visibility("protected"))) int prot_offset = 7;
int exported_val = 100;
__attribute__((weak)) int weak_val = 5;

int *exported_ptr = &exported_val;
int g_ctor_tag = 0;

__attribute__((constructor))
static void lib_init(void) {
    g_ctor_tag = 77;
    loc_counter += 5;
}

static int helper_local(int x) {
    return x * hid_factor + loc_counter;
}

int exported_fn(int x) {
    return helper_local(x) + prot_offset + weak_val;
}

typedef int (*op_fn)(int);
static op_fn ops[2] = { helper_local, exported_fn };

const char *lib_label(void) {
    return "pic-lite-ok";
}

int lib_nested_apply(int bias, int x) {
    int inner(int v) { return bias * 2 + v; }
    int (* volatile fp)(int) = inner;
    return fp(x);
}

int lib_compute(int x) {
    int a = ops[0](x);
    int b = ops[1](x);
    int c = *exported_ptr + host_bias + host_scale(x);
    int d = lib_nested_apply(x + 1, 9);
    return a + b + c + d + g_ctor_tag;
}
"""

DIFF_HARNESS_SRC = r"""
#include <stdio.h>

int host_bias = 13;
int host_scale(int x) { return x * 4 + 1; }

extern int exported_val;
extern int *exported_ptr;
extern int g_ctor_tag;
extern const char *lib_label(void);
extern int lib_compute(int x);

int main(void) {
    int r1 = lib_compute(5);
    exported_val = 200;
    int r2 = lib_compute(6);
    printf("%s ctor=%d ptr=%d r1=%d r2=%d\n",
           lib_label(), g_ctor_tag, *exported_ptr, r1, r2);
    return 0;
}
"""

DLOPEN_SO_SRC = r"""
int g_ctor_val = 10;
int g_dtor_val = 99;
int g_target_val = 42;
int *g_reloc_ptr = &g_target_val;

__attribute__((constructor)) void dl_init(void) {
    g_ctor_val = 100;
}

__attribute__((destructor)) void dl_fini(void) {
    g_dtor_val = 0;
}

static int dl_internal_add(int a, int b) {
    return a + b;
}

const char *dl_tag(void) {
    return "dlopen-ok";
}

int dl_calc(int x) {
    return dl_internal_add(x, *g_reloc_ptr) + g_ctor_val;
}
"""

SYS_DLOPEN_RUNNER = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    void *h = dlopen(argv[1], RTLD_NOW);
    if (!h) {
        fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 2;
    }
    int *ctor = (int *)dlsym(h, "g_ctor_val");
    int **pp = (int **)dlsym(h, "g_reloc_ptr");
    int (*calc)(int) = (int (*)(int))dlsym(h, "dl_calc");
    const char *(*tag)(void) = (const char *(*)(void))dlsym(h, "dl_tag");
    if (!ctor || *ctor != 100 || !pp || !*pp || **pp != 42 || !calc || !tag) {
        fprintf(stderr, "dlsym checks failed\n");
        return 3;
    }
    int res = calc(8);
    if (res != 150 || strcmp(tag(), "dlopen-ok") != 0) {
        fprintf(stderr, "unexpected result: res=%d tag=%s\n", res, tag());
        return 4;
    }
    Dl_info info;
    if (!dladdr((const void *)calc, &info) || !info.dli_sname ||
        strcmp(info.dli_sname, "dl_calc") != 0) {
        fprintf(stderr, "dladdr mismatch: %s\n", info.dli_sname ? info.dli_sname : "(null)");
        return 5;
    }
    if (dlclose(h) != 0) {
        fprintf(stderr, "dlclose failed\n");
        return 6;
    }
    printf("sys-dlopen PASS %d %s\n", res, "dlopen-ok");
    return 0;
}
"""

ZC_DLOPEN_RUNNER = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include "zero_rt/dlfcn/dynlink.h"

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    void *h = zc_dlopen(argv[1], RTLD_NOW);
    if (!h) {
        fprintf(stderr, "zc_dlopen failed: %s\n", zc_dlerror_msg());
        return 2;
    }
    int *ctor = (int *)zc_dlsym(h, "g_ctor_val");
    int **pp = (int **)zc_dlsym(h, "g_reloc_ptr");
    int (*calc)(int) = (int (*)(int))zc_dlsym(h, "dl_calc");
    const char *(*tag)(void) = (const char *(*)(void))zc_dlsym(h, "dl_tag");
    if (!ctor || *ctor != 100 || !pp || !*pp || **pp != 42 || !calc || !tag) {
        fprintf(stderr, "zc_dlsym checks failed\n");
        return 3;
    }
    int res = calc(8);
    if (res != 150 || strcmp(tag(), "dlopen-ok") != 0) {
        fprintf(stderr, "unexpected result: res=%d tag=%s\n", res, tag());
        return 4;
    }
    Dl_info info;
    if (!zc_dladdr((const void *)calc, &info) || !info.dli_sname ||
        strcmp(info.dli_sname, "dl_calc") != 0) {
        fprintf(stderr, "zc_dladdr mismatch: %s\n", info.dli_sname ? info.dli_sname : "(null)");
        return 5;
    }
    if (zc_dlclose(h) != 0) {
        fprintf(stderr, "zc_dlclose failed\n");
        return 6;
    }
    printf("zc-dlopen PASS %d %s\n", res, "dlopen-ok");
    return 0;
}
"""

PIE_SRC = r"""
#include <stdio.h>

static int loc_x = 19;
int glob_y = 23;
int *glob_p = &glob_y;

static int add_both(void) {
    return loc_x + *glob_p;
}

int main(void) {
    printf("pie=%d\n", add_both());
    return 0;
}
"""


def run(cmd, cwd=None, timeout=60):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)


def parse_text_relocs(obj_path):
    """Return list of (rtype, symbol) entries from .rela.text / .rela..text."""
    r = run(["readelf", "-rW", str(obj_path)])
    if r.returncode != 0:
        raise RuntimeError(f"readelf -rW failed on {obj_path}: {r.stderr}")
    relocs = []
    in_text = False
    for line in r.stdout.splitlines():
        m = re.match(r"^Relocation section '([^']+)'", line)
        if m:
            sec = m.group(1)
            in_text = sec in (".rela.text", ".rela..text")
            continue
        if not in_text:
            continue
        parts = line.split()
        if len(parts) >= 5 and parts[2].startswith("R_X86_64_"):
            relocs.append((parts[2], parts[4]))
    return relocs


def check_elf_dyn_no_textrel(path):
    hdr = run(["readelf", "-h", str(path)])
    if hdr.returncode != 0 or not re.search(r"Type:\s+DYN\b", hdr.stdout):
        return False, f"expected ET_DYN, got:\n{hdr.stdout}{hdr.stderr}"
    dyn = run(["readelf", "-d", str(path)])
    if dyn.returncode != 0:
        return False, f"readelf -d failed: {dyn.stderr}"
    if "TEXTREL" in dyn.stdout:
        return False, f"unexpected DT_TEXTREL in {path}:\n{dyn.stdout}"
    return True, "ok"


def main():
    ap = argparse.ArgumentParser(description="Joint 10 Stage 1 PIC-lite verification gate")
    ap.add_argument("--zerocc", default=str(REPO / "build" / "bin" / "zerocc"))
    ap.add_argument("--opt-levels", nargs="+", type=int, default=[0, 1, 2, 3])
    args = ap.parse_args()

    zerocc = str(Path(args.zerocc).resolve())
    if not os.path.isfile(zerocc):
        print(f"FAIL: zerocc binary not found at {zerocc}", file=sys.stderr)
        return 1

    passed = 0
    failed = 0

    def record(name, ok, detail=""):
        nonlocal passed, failed
        if ok:
            passed += 1
            print(f"  PASS  {name}")
        else:
            failed += 1
            print(f"  FAIL  {name}: {detail}")

    with tempfile.TemporaryDirectory(prefix="zerocc_pic1_") as td:
        td_path = Path(td)

        # ---- 1. Relocation contract & raw vs text parity ----
        probe_c = td_path / "reloc_probe.c"
        probe_c.write_text(RELOC_PROBE_SRC)

        want_local_reloc = {
            "loc_var": "R_X86_64_PC32",
            "loc_fn": "R_X86_64_PC32",
        }
        want_data_reloc = {
            "hid_var": "R_X86_64_PC32",
            "prot_var": "R_X86_64_REX_GOTPCRELX",
            "def_var": "R_X86_64_REX_GOTPCRELX",
            "weak_var": "R_X86_64_REX_GOTPCRELX",
            "ext_var": "R_X86_64_REX_GOTPCRELX",
            "def_fn": "R_X86_64_REX_GOTPCRELX",
            "ext_fn": "R_X86_64_REX_GOTPCRELX",
        }
        want_call_syms = {"def_fn", "ext_fn"}

        for opt in args.opt_levels:
            oflag = f"-O{opt}"
            raw_o = td_path / f"probe_raw_O{opt}.o"
            asm_s = td_path / f"probe_asm_O{opt}.s"
            asm_o = td_path / f"probe_asm_O{opt}.o"

            r1 = run([zerocc, "-fPIC", oflag, "-c", str(probe_c), "-o", str(raw_o)])
            r2 = run([zerocc, "-fPIC", oflag, "-S", str(probe_c), "-o", str(asm_s)])
            r3 = run(["gcc", "-c", str(asm_s), "-o", str(asm_o)]) if r2.returncode == 0 else None

            if r1.returncode != 0 or r2.returncode != 0 or (r3 and r3.returncode != 0):
                record(f"reloc-contract {oflag}", False,
                       f"compile failed: raw={r1.stderr!r} asm={r2.stderr!r} as={r3.stderr if r3 else ''!r}")
                continue

            raw_relocs = parse_text_relocs(raw_o)
            asm_relocs = parse_text_relocs(asm_o)
            asm_text = asm_s.read_text()

            abs64 = [x for x in raw_relocs if x[0] == "R_X86_64_64"] + \
                    [x for x in asm_relocs if x[0] == "R_X86_64_64"]
            record(f"zero-R_X86_64_64-in-text {oflag}", len(abs64) == 0,
                   f"found forbidden R_X86_64_64: {abs64}")

            raw_by_sym = {}
            for rt, sym in raw_relocs:
                raw_by_sym.setdefault(sym, set()).add(rt)
            asm_by_sym = {}
            for rt, sym in asm_relocs:
                asm_by_sym.setdefault(sym, set()).add(rt)

            errs = []
            # STB_LOCAL symbols: raw .o emits R_X86_64_PC32 against the symbol;
            # GNU as folds STB_LOCAL leaq sym(%rip) to section-relative .data /
            # intra-.text displacement, so verify the text .s mnemonic directly.
            for sym, want_rt in want_local_reloc.items():
                got_raw = raw_by_sym.get(sym, set())
                if want_rt not in got_raw:
                    errs.append(f"raw {sym}: want {want_rt} in {got_raw}")
                if f"leaq\t{sym}(%rip)" not in asm_text:
                    errs.append(f"asm {sym}: missing 'leaq\\t{sym}(%rip)'")
            for sym, want_rt in want_data_reloc.items():
                got_raw = raw_by_sym.get(sym, set())
                got_asm = asm_by_sym.get(sym, set())
                if want_rt not in got_raw:
                    errs.append(f"raw {sym}: want {want_rt} in {got_raw}")
                if want_rt not in got_asm:
                    errs.append(f"asm {sym}: want {want_rt} in {got_asm}")
            for sym in want_call_syms:
                if "R_X86_64_PLT32" not in raw_by_sym.get(sym, set()):
                    errs.append(f"raw call {sym}: missing R_X86_64_PLT32 in {raw_by_sym.get(sym)}")
                if "R_X86_64_PLT32" not in asm_by_sym.get(sym, set()):
                    errs.append(f"asm call {sym}: missing R_X86_64_PLT32 in {asm_by_sym.get(sym)}")
            # Exact parity across all non-local probe symbols
            for sym in want_data_reloc:
                if raw_by_sym.get(sym) != asm_by_sym.get(sym):
                    errs.append(f"raw vs asm mismatch for {sym}: raw={raw_by_sym.get(sym)} asm={asm_by_sym.get(sym)}")

            record(f"reloc-contract-and-raw-text-parity {oflag}", len(errs) == 0, "; ".join(errs))

        # ---- 2. Differential shared library vs gcc -shared -fPIC -fno-semantic-interposition ----
        diff_so_c = td_path / "diff_lib.c"
        diff_so_c.write_text(DIFF_SO_SRC)
        harness_c = td_path / "harness.c"
        harness_c.write_text(DIFF_HARNESS_SRC)

        ref_so = td_path / "libref.so"
        ref_exe = td_path / "ref_exe"
        r_ref_so = run(["gcc", "-shared", "-fPIC", "-fno-semantic-interposition", "-O2",
                        str(diff_so_c), "-o", str(ref_so)])
        r_ref_exe = run(["gcc", str(harness_c), "-L" + str(td_path), "-lref",
                         "-Wl,-rpath," + str(td_path), "-o", str(ref_exe)])
        r_ref_run = run([str(ref_exe)]) if r_ref_so.returncode == 0 and r_ref_exe.returncode == 0 else None
        if not r_ref_run or r_ref_run.returncode != 0:
            record("gcc-reference-shared-lib", False,
                   f"so={r_ref_so.stderr!r} exe={r_ref_exe.stderr!r}")
        else:
            ref_out = r_ref_run.stdout
            record("gcc-reference-shared-lib", True)
            for opt in args.opt_levels:
                oflag = f"-O{opt}"
                zc_so = td_path / f"libzc_O{opt}.so"
                zc_exe = td_path / f"zc_exe_O{opt}"
                r_so = run([zerocc, "-shared", "-fPIC", "-fno-semantic-interposition",
                            oflag, str(diff_so_c), "-o", str(zc_so)])
                if r_so.returncode != 0:
                    record(f"diff-shared {oflag}", False, f"build .so failed: {r_so.stdout}{r_so.stderr}")
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(zc_so)
                if not ok_elf:
                    record(f"diff-shared {oflag}", False, msg_elf)
                    continue
                r_lk = run(["gcc", str(harness_c), "-L" + str(td_path), f"-lzc_O{opt}",
                            "-Wl,-rpath," + str(td_path), "-o", str(zc_exe)])
                if r_lk.returncode != 0:
                    record(f"diff-shared {oflag}", False, f"link harness failed: {r_lk.stderr}")
                    continue
                r_run = run([str(zc_exe)])
                ok = (r_run.returncode == 0 and r_run.stdout == ref_out)
                record(f"diff-shared {oflag}", ok,
                       f"rc={r_run.returncode} got={r_run.stdout!r} want={ref_out!r}")

        # ---- 3. dlopen smoke (system dlopen AND zero_rt/dlfcn/dynlink.c) ----
        dl_so_c = td_path / "dl_lib.c"
        dl_so_c.write_text(DLOPEN_SO_SRC)
        dl_so = td_path / "libdlsmoke.so"
        r_dl_so = run([zerocc, "-shared", "-fPIC", "-O2", str(dl_so_c), "-o", str(dl_so)])
        if r_dl_so.returncode != 0:
            record("dlopen-so-build", False, r_dl_so.stdout + r_dl_so.stderr)
        else:
            ok_elf, msg_elf = check_elf_dyn_no_textrel(dl_so)
            record("dlopen-so-build", ok_elf, msg_elf)

            sys_runner_c = td_path / "sys_dl_runner.c"
            sys_runner_c.write_text(SYS_DLOPEN_RUNNER)
            sys_runner = td_path / "sys_dl_runner"
            r_sc = run(["gcc", "-O2", str(sys_runner_c), "-ldl", "-o", str(sys_runner)])
            r_sr = run([str(sys_runner), str(dl_so)]) if r_sc.returncode == 0 else None
            record("dlopen-system-glibc",
                   bool(r_sr and r_sr.returncode == 0 and "sys-dlopen PASS" in r_sr.stdout),
                   f"cc={r_sc.stderr!r} run={(r_sr.returncode, r_sr.stdout, r_sr.stderr) if r_sr else None}")

            zc_runner_c = td_path / "zc_dl_runner.c"
            zc_runner_c.write_text(ZC_DLOPEN_RUNNER)
            zc_runner = td_path / "zc_dl_runner"
            r_zc = run(["gcc", "-O2", "-U_FORTIFY_SOURCE", f"-I{REPO}",
                        str(zc_runner_c), str(DYNLINK_C), "-o", str(zc_runner)])
            r_zr = run([str(zc_runner), str(dl_so)]) if r_zc.returncode == 0 else None
            record("dlopen-zero_rt-dynlink",
                   bool(r_zr and r_zr.returncode == 0 and "zc-dlopen PASS" in r_zr.stdout),
                   f"cc={r_zc.stderr!r} run={(r_zr.returncode, r_zr.stdout, r_zr.stderr) if r_zr else None}")

        # ---- 4. -fPIE -pie executable & driver flag contract ----
        pie_c = td_path / "pie_app.c"
        pie_c.write_text(PIE_SRC)
        pie_exe = td_path / "pie_app"
        r_pie = run([zerocc, "-fPIE", "-pie", "-O2", str(pie_c), "-o", str(pie_exe)])
        if r_pie.returncode != 0:
            record("pie-executable", False, r_pie.stdout + r_pie.stderr)
        else:
            ok_elf, msg_elf = check_elf_dyn_no_textrel(pie_exe)
            r_pr = run([str(pie_exe)])
            record("pie-executable",
                   ok_elf and r_pr.returncode == 0 and r_pr.stdout.strip() == "pie=42",
                   f"elf={msg_elf} rc={r_pr.returncode} out={r_pr.stdout!r}")

        # x86-64 ELF -fPIC/-fPIE/-fno-semantic-interposition: zero warnings
        r_w = run([zerocc, "-fPIC", "-fno-semantic-interposition", "-c", str(pie_c),
                   "-o", str(td_path / "pie_w.o")])
        record("x86_64-fpic-no-warning",
               r_w.returncode == 0 and "warning:" not in r_w.stderr,
               f"rc={r_w.returncode} err={r_w.stderr!r}")

        # Non-x86-64 ELF still warns on -fPIC and refuses -shared
        r_a64_w = run([zerocc, "--target", "aarch64", "-fPIC", "-c", str(probe_c),
                       "-o", str(td_path / "a64_w.o")])
        record("aarch64-fpic-still-warns",
               r_a64_w.returncode == 0 and "has no effect: ELF output is not position-independent yet" in r_a64_w.stderr,
               f"rc={r_a64_w.returncode} err={r_a64_w.stderr!r}")

        r_a64_s = run([zerocc, "--target", "aarch64", "-shared", str(probe_c),
                       "-o", str(td_path / "a64.so")])
        record("aarch64-shared-still-refused",
               r_a64_s.returncode != 0 and "-shared is not supported" in r_a64_s.stderr,
               f"rc={r_a64_s.returncode} err={r_a64_s.stderr!r}")

        r_ss = run([zerocc, "-shared", "-static", str(probe_c), "-o", str(td_path / "bad1.so")])
        record("shared-static-refused",
               r_ss.returncode != 0 and "-shared and -static cannot be used together" in r_ss.stderr,
               f"rc={r_ss.returncode} err={r_ss.stderr!r}")

        r_zl = run([zerocc, "-shared", "--zerocc-link", str(probe_c), "-o", str(td_path / "bad2.so")])
        record("shared-zerocc-link-refused",
               r_zl.returncode != 0 and "--zerocc-link" in r_zl.stderr,
               f"rc={r_zl.returncode} err={r_zl.stderr!r}")

    total = passed + failed
    print(f"\npic_stage1_diff: {passed}/{total} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
