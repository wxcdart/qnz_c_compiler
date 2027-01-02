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
import shutil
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

TLS_RELOC_SRC = r"""
extern _Thread_local int ext_tls;
static _Thread_local int loc_tls = 7;
_Thread_local int exp_tls = 13;

int *p_loc_tls(void) { return &loc_tls; }
int *p_exp_tls(void) { return &exp_tls; }
int *p_ext_tls(void) { return &ext_tls; }
"""

TLS_SO_SRC = r"""
struct Pair { int a; int b; };
extern _Thread_local int host_tls_seed;
static _Thread_local int t_scalar = 40;
static _Thread_local struct Pair t_pair = {10, 20};
_Thread_local int t_exported = 3;

int tls_step(int tid, int rounds) {
    t_scalar += tid;
    t_pair.a += tid * 2;
    t_pair.b += rounds;
    t_exported += host_tls_seed;
    return t_scalar + t_pair.a + t_pair.b + t_exported;
}
"""

TLS_HARNESS_SRC = r"""
#include <pthread.h>
#include <stdio.h>

_Thread_local int host_tls_seed = 5;
extern _Thread_local int t_exported;
extern int tls_step(int tid, int rounds);

struct Arg { int tid; int out; };

static void *worker(void *p) {
    struct Arg *a = (struct Arg *)p;
    host_tls_seed = 5 + a->tid;
    int acc = 0;
    for (int i = 0; i < 4; i++) {
        acc += tls_step(a->tid, i + 1);
    }
    a->out = acc + t_exported;
    return NULL;
}

int main(void) {
    pthread_t th[4];
    struct Arg args[4];
    for (int i = 0; i < 4; i++) {
        args[i].tid = i + 1;
        args[i].out = 0;
        if (pthread_create(&th[i], NULL, worker, &args[i]) != 0) return 1;
    }
    for (int i = 0; i < 4; i++) {
        pthread_join(th[i], NULL);
    }
    printf("tls=%d,%d,%d,%d\n", args[0].out, args[1].out, args[2].out, args[3].out);
    return 0;
}
"""

VIS_HIDDEN_SO_SRC = r"""
int internal_fn(int x) { return x + 10; }
int internal_var = 99;

__attribute__((visibility("default")))
int proto_exported(int x);

int proto_exported(int x) {
    return internal_fn(x) + internal_var;
}

__attribute__((visibility("default")))
int direct_exported(int x) {
    return proto_exported(x) * 2;
}
"""

HELPER_POLICY_SO_SRC = r"""
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>

int helper_policy_probe(long long a_hi, long long b, int **out_ptr, int *out_errno) {
    volatile __int128 x = ((__int128)a_hi << 64) + 12345;
    volatile __int128 y = (__int128)b;
    __int128 q = x / y;
    __int128 r = x % y;
    __int128 prod = 0;
    int ov = __builtin_mul_overflow((__int128)1 << 70, (__int128)1 << 70, &prod);
    int *buf = (int *)malloc(sizeof(int) * 4);
    if (!buf) return -1;
    buf[0] = (int)(q & 0xffff);
    buf[1] = (int)(r & 0xffff);
    buf[2] = ov;
    buf[3] = 42;
    *out_ptr = buf;
    errno = 0;
    int fd = open("/nonexistent_zerocc_pic_stage2_path", O_RDONLY);
    *out_errno = (fd < 0) ? errno : 0;
    return buf[0] + buf[1] + buf[2] * 1000 + buf[3];
}
"""

HELPER_POLICY_HARNESS_SRC = r"""
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

extern int helper_policy_probe(long long a_hi, long long b, int **out_ptr, int *out_errno);

int main(void) {
    int *p = NULL;
    int err = 0;
    int v = helper_policy_probe(7, 13, &p, &err);
    int ok_p = (p != NULL && p[3] == 42);
    int host_err = errno;
    free(p);
    printf("v=%d ok_p=%d err_enoent=%d host_matches=%d\n",
           v, ok_p, err == ENOENT, host_err == err);
    return 0;
}
"""

INTERPOSE_TARGET_SRC = r"""
int interposable_var = 5;

int interposable_fn(int x) {
    return x + 10;
}

static int local_fn(int x) {
    return x + 1;
}

__attribute__((visibility("hidden")))
int hidden_fn(int x) {
    return x + 2;
}

int call_entry(int x) {
    return interposable_fn(x) + interposable_var + local_fn(x) + hidden_fn(x);
}
"""

INTERPOSE_PRELOAD_SRC = r"""
int interposable_var = 700;

int interposable_fn(int x) {
    return x * 100;
}

int local_fn(int x) {
    return -999 - x;
}

int hidden_fn(int x) {
    return -888 - x;
}
"""

INTERPOSE_HARNESS_SRC = r"""
#include <stdio.h>
extern int call_entry(int x);
int main(void) {
    printf("interpose=%d\n", call_entry(4));
    return 0;
}
"""

PIE_COPY_RELOC_SRC = r"""
extern int ext_var;
int def_var = 7;
int *p_def(void) { return &def_var; }
int *p_ext(void) { return &ext_var; }
"""

TLS_GD_DLOPEN_SO_SRC = r"""
struct Pair { int a; int b; };
static _Thread_local int gd_scalar = 100;
static _Thread_local struct Pair gd_pair = {3, 7};
_Thread_local int gd_exported = 11;

int gd_work(int tid, int a, int b, int c, int d) {
    /* Keep caller-saved args live across GD __tls_get_addr calls */
    int s1 = a * 2 + b;
    gd_scalar += tid;
    int s2 = c * 3 + d;
    gd_pair.a += s1;
    gd_pair.b += s2;
    gd_exported += tid * 5;
    return gd_scalar + gd_pair.a + gd_pair.b + gd_exported + s1 + s2;
}
"""

TLS_GD_DLOPEN_RUNNER = r"""
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>

typedef int (*gd_fn_t)(int, int, int, int, int);
struct Arg { gd_fn_t fn; int tid; int out; };

static void *worker(void *p) {
    struct Arg *a = (struct Arg *)p;
    int acc = 0;
    for (int i = 1; i <= 3; i++) {
        acc += a->fn(a->tid, i, i + 1, i + 2, i + 3);
    }
    a->out = acc;
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    void *h = dlopen(argv[1], RTLD_NOW);
    if (!h) {
        fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 2;
    }
    gd_fn_t fn = (gd_fn_t)dlsym(h, "gd_work");
    if (!fn) {
        fprintf(stderr, "dlsym failed: %s\n", dlerror());
        return 3;
    }
    pthread_t th[4];
    struct Arg args[4];
    for (int i = 0; i < 4; i++) {
        args[i].fn = fn;
        args[i].tid = i + 1;
        args[i].out = 0;
        if (pthread_create(&th[i], NULL, worker, &args[i]) != 0) return 4;
    }
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
    dlclose(h);
    printf("gd=%d,%d,%d,%d\n", args[0].out, args[1].out, args[2].out, args[3].out);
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
        if len(parts) >= 5 and parts[2].startswith("R_"):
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

        # Joint 10.5c: AArch32 -fPIC is live (no warning); -shared links
        # through arm-linux-gnueabihf-gcc when present.
        r_a32_w = run([zerocc, "--target", "aarch32", "-fPIC", "-c", str(probe_c),
                       "-o", str(td_path / "a32_w.o")])
        a32_rel = run(["readelf", "-r", str(td_path / "a32_w.o")]).stdout \
            if r_a32_w.returncode == 0 else ""
        record("aarch32-fpic-live-got-prel",
               r_a32_w.returncode == 0 and "warning:" not in r_a32_w.stderr
               and "R_ARM_GOT_PREL" in a32_rel and "R_ARM_REL32" in a32_rel
               and "R_ARM_MOVW" not in a32_rel and "R_ARM_MOVT" not in a32_rel,
               f"rc={r_a32_w.returncode} err={r_a32_w.stderr!r} rel={a32_rel!r}")

        # Joint 10.5d: switch/label/setjmp/nested PIC parity, raw and text.
        parity_c = td_path / "a32_parity.c"
        parity_c.write_text(
            "#include <setjmp.h>\n"
            "extern int ext_var;\n"
            "int sw(int x){switch(x){case 0:return 10;case 1:return 11;"
            "case 2:return 12;case 3:return 13;case 4:return 14;"
            "case 5:return 15;default:return 99;}}\n"
            "int lab(int x){void *p=&&done;if(x)goto *p;return 1;done:return 2;}\n"
            "static jmp_buf jb;\n"
            "int sj(int x){if(setjmp(jb))return 7;if(x)longjmp(jb,1);return 3;}\n"
            "int nest(int b,int x){int add(int v){return b+v;}"
            "int (*volatile fp)(int)=add;return fp(x);}\n"
            "int get(void){return ext_var+sw(3)+lab(1)+sj(1)+nest(40,2);}\n")
        for mode in ([], ["-mthumb"]):
            tag = "thumb" if mode else "arm"
            r_o = run([zerocc, "--target", "aarch32", *mode, "-fPIC", "-c",
                       str(parity_c), "-o", str(td_path / f"par_{tag}.o")])
            rel_o = run(["readelf", "-r", str(td_path / f"par_{tag}.o")]).stdout \
                if r_o.returncode == 0 else ""
            r_s = run([zerocc, "--target", "aarch32", *mode, "-fPIC", "-S",
                       str(parity_c), "-o", str(td_path / f"par_{tag}.s")])
            asm_s = (td_path / f"par_{tag}.s").read_text() if r_s.returncode == 0 else ""
            record(f"aarch32-pic-parity-{tag}",
                   r_o.returncode == 0 and r_s.returncode == 0
                   and "R_ARM_MOVW" not in rel_o and "R_ARM_MOVT" not in rel_o
                   and "R_ARM_ABS32" not in rel_o
                   and "#:lower16:" not in asm_s and "#:upper16:" not in asm_s,
                   f"rc_o={r_o.returncode} rc_s={r_s.returncode} rel={rel_o!r}")

        r_a32_zl = run([zerocc, "--target", "aarch32", "-shared", "--zerocc-link",
                        str(probe_c), "-o", str(td_path / "a32_zl.so")])
        record("aarch32-shared-zerocc-link-refused",
               r_a32_zl.returncode != 0 and "--zerocc-link" in r_a32_zl.stderr,
               f"rc={r_a32_zl.returncode} err={r_a32_zl.stderr!r}")

        # Joint 10.5e: cross-compiler .so matrix (hard-float, qemu-arm).
        # Structural checks always run; execution only when the cross
        # toolchain is present (CI nightly provisioning / dev VM).
        a32_lib = td_path / "a32_lib.c"
        a32_lib.write_text(
            "struct S{int a[5];int field;};\n"
            "struct S g_s={{0,0,0,0,0},42}; int ext_var=7; int def=44;\n"
            "static int loc=11;\n"
            "int ext_fn(int x){return x+11;}\n"
            "int getf(void){return g_s.field+ext_var+def+loc;}\n"
            "int (*getfn(void))(int){return &ext_fn;}\n"
            "const char *banner(void){return \"hi\";}\n"
            "double pi(void){return 3.25;}\n"
            "static int local_fn(void){return 5;}\n"
            "static int (*const tbl[])(void)={ext_fn,local_fn};\n"
            "int tbl0(int x){return tbl[0](x)+tbl[1]();}\n")
        a32_main = td_path / "a32_main.c"
        a32_main.write_text(
            "#include <stdio.h>\n#include <string.h>\n"
            "int getf(void);int ext_fn(int);int (*getfn(void))(int);\n"
            "const char *banner(void);double pi(void);int tbl0(int);\n"
            "int main(void){int ok=getf()==104&&getfn()==&ext_fn&&ext_fn(1)==12"
            "&&strcmp(banner(),\"hi\")==0&&pi()>3.2&&tbl0(1)==17;"
            "printf(\"%s %d\\n\",ok?\"PASS\":\"FAIL\",getf());return !ok;}\n")
        a32_dl = td_path / "a32_dl.c"
        a32_dl.write_text(
            "#include <dlfcn.h>\n#include <stdio.h>\n"
            "int main(int argc,char**argv){void*h=dlopen(argv[1],RTLD_NOW);"
            "if(!h){printf(\"FAIL %s\\n\",dlerror());return 1;}"
            "int(*g)(void)=(int(*)(void))dlsym(h,\"getf\");"
            "int ok=g&&g()==104;printf(\"%s\\n\",ok?\"PASS\":\"FAIL\");"
            "return !ok;}\n")
        a32_gcc = shutil.which("arm-linux-gnueabihf-gcc")
        a32_qemu = shutil.which("qemu-arm-static") or shutil.which("qemu-arm")
        for mode in ([], ["-mthumb"]):
            tag = "thumb" if mode else "arm"
            r_o = run([zerocc, "--target", "aarch32", *mode, "-fPIC", "-c",
                       str(a32_lib), "-o", str(td_path / f"lib_{tag}.o")])
            rel_o = run(["readelf", "-r", str(td_path / f"lib_{tag}.o")]).stdout \
                if r_o.returncode == 0 else ""
            sec_o = run(["readelf", "-W", "-S", str(td_path / f"lib_{tag}.o")]).stdout \
                if r_o.returncode == 0 else ""
            record(f"aarch32-pic-matrix-struct-{tag}",
                   r_o.returncode == 0 and "R_ARM_GOT_PREL" in rel_o
                   and "R_ARM_REL32" in rel_o and "R_ARM_MOVW" not in rel_o
                   and ".data.rel.ro" in sec_o,
                   f"rc={r_o.returncode} rel={rel_o!r}")
            if not (a32_gcc and a32_qemu):
                continue
            so = td_path / f"libzc_{tag}.so"
            r_so = run([zerocc, "--target", "aarch32", *mode, "-shared",
                        "-fPIC", str(a32_lib), "-o", str(so)])
            dyn = run(["readelf", "-d", str(so)]).stdout if r_so.returncode == 0 else ""
            exe = td_path / f"main_{tag}"
            r_exe = run([a32_gcc, *mode, str(a32_main), f"-L{td_path}",
                         f"-lzc_{tag}", f"-Wl,-rpath,{td_path}",
                         "-o", str(exe)]) if r_so.returncode == 0 else None
            r_run = run([a32_qemu, "-L", "/usr/arm-linux-gnueabihf",
                         str(exe)]) if r_exe and r_exe.returncode == 0 else None
            record(f"aarch32-pic-shared-exec-{tag}",
                   bool(r_run) and r_run.returncode == 0
                   and "PASS" in r_run.stdout and "TEXTREL" not in dyn,
                   f"so={r_so.returncode} dyn={dyn!r} run={r_run}")
            dl_exe = td_path / f"dl_{tag}"
            r_dl = run([a32_gcc, *mode, str(a32_dl), "-ldl", "-o", str(dl_exe)])
            r_dlr = run([a32_qemu, "-L", "/usr/arm-linux-gnueabihf",
                         str(dl_exe), str(so)]) if r_dl.returncode == 0 else None
            record(f"aarch32-pic-dlopen-exec-{tag}",
                   bool(r_dlr) and r_dlr.returncode == 0 and "PASS" in r_dlr.stdout,
                   f"dl={r_dl.returncode} run={r_dlr}")
            # GCC .so + zerocc -fPIE exe
            gcc_so = td_path / f"libgcc_{tag}.so"
            r_g = run([a32_gcc, *mode, "-shared", "-fPIC", str(a32_lib),
                       "-o", str(gcc_so)])
            pie = td_path / f"pie_{tag}"
            r_pie = run([zerocc, "--target", "aarch32", *mode, "-fPIE",
                         str(a32_main), f"-L{td_path}", f"-lgcc_{tag}",
                         f"-Wl,-rpath,{td_path}", "-o", str(pie)]) \
                if r_g.returncode == 0 else None
            r_pr = run([a32_qemu, "-L", "/usr/arm-linux-gnueabihf",
                        str(pie)]) if r_pie and r_pie.returncode == 0 else None
            record(f"aarch32-pic-pie-exec-{tag}",
                   bool(r_pr) and r_pr.returncode == 0 and "PASS" in r_pr.stdout,
                   f"gcc={r_g.returncode} pie={r_pie} run={r_pr}")
        # Soft-float PIC smoke: freestanding <stdint.h> only (1601/1602).
        soft_c = td_path / "a32_soft.c"
        soft_c.write_text(
            "#include <stdint.h>\n"
            "extern int32_t ext_v; static int32_t loc=3;\n"
            "int32_t get(void){return ext_v+loc;}\n")
        for mode in ([], ["-mthumb"]):
            tag = "thumb" if mode else "arm"
            r_o = run([zerocc, "--target", "aarch32", *mode,
                       "-mfloat-abi=softfp", "-fPIC", "-c", str(soft_c),
                       "-o", str(td_path / f"soft_{tag}.o")])
            rel_o = run(["readelf", "-r", str(td_path / f"soft_{tag}.o")]).stdout \
                if r_o.returncode == 0 else ""
            record(f"aarch32-pic-softfp-{tag}",
                   r_o.returncode == 0 and "R_ARM_GOT_PREL" in rel_o
                   and "R_ARM_REL32" in rel_o and "R_ARM_MOVW" not in rel_o,
                   f"rc={r_o.returncode} err={r_o.stderr!r} rel={rel_o!r}")

        # Joint 10.5a: __pic__/__PIC__/__pie__/__PIE__ levels (gcc parity)
        for flag, want in (("-fpic", {"__pic__": "1", "__PIC__": "1"}),
                           ("-fPIC", {"__pic__": "2", "__PIC__": "2"}),
                           ("-fpie", {"__pic__": "1", "__PIC__": "1",
                                      "__pie__": "1", "__PIE__": "1"}),
                           ("-fPIE", {"__pic__": "2", "__PIC__": "2",
                                      "__pie__": "2", "__PIE__": "2"})):
            r_m = run([zerocc, "--target", "aarch32", flag, "-E", "-dM",
                       str(probe_c)])
            got = dict(re.findall(r"#define (__\w+__) (\d+)", r_m.stdout))
            got = {k: v for k, v in got.items()
                   if k in ("__pic__", "__PIC__", "__pie__", "__PIE__")}
            record(f"aarch32-pic-macros {flag}",
                   r_m.returncode == 0 and got == want,
                   f"rc={r_m.returncode} got={got} want={want}")
        r_m0 = run([zerocc, "--target", "aarch32", "-E", "-dM", str(probe_c)])
        record("aarch32-no-pic-macros-by-default",
               r_m0.returncode == 0 and "__PIC__" not in r_m0.stdout
               and "__PIE__" not in r_m0.stdout,
               f"rc={r_m0.returncode}")

        # Joint 10.5b: AArch32 local/rodata REL32 pool + .data.rel.ro
        a32_loc_c = td_path / "a32_loc.c"
        a32_loc_c.write_text(
            "static int loc = 11;\n"
            "static int one(int x) { return x + 1; }\n"
            "static int (*const tbl[])(int) = {one};\n"
            "const char *const names[] = {\"a\", \"bb\"};\n"
            "const char *banner(void) { return \"hi\"; }\n"
            "int get(void) { return loc + names[1][0] + (tbl[0] != 0); }\n"
            "double pi(void) { return 3.25; }\n")
        for mode in ([], ["-mthumb"]):
            tag = "thumb" if mode else "arm"
            a32_o = td_path / f"a32_loc_{tag}.o"
            r_o = run([zerocc, "--target", "aarch32", *mode, "-fPIC", "-c",
                       str(a32_loc_c), "-o", str(a32_o)])
            rel = run(["readelf", "-r", str(a32_o)]).stdout if r_o.returncode == 0 else ""
            secs = run(["readelf", "-W", "-S", str(a32_o)]).stdout if r_o.returncode == 0 else ""
            record(f"aarch32-pic-local-rel32-{tag}",
                   r_o.returncode == 0 and "R_ARM_REL32" in rel
                   and "loc" in rel and ".rodata" in rel
                   and ".data.rel.ro.local" in secs and ".data.rel.ro" in secs,
                   f"rc={r_o.returncode} rel={rel!r} secs={secs!r}")

        r_ss = run([zerocc, "-shared", "-static", str(probe_c), "-o", str(td_path / "bad1.so")])
        record("shared-static-refused",
               r_ss.returncode != 0 and "-shared and -static cannot be used together" in r_ss.stderr,
               f"rc={r_ss.returncode} err={r_ss.stderr!r}")

        r_zl = run([zerocc, "--target", "riscv32", "-shared", "--zerocc-link", str(probe_c), "-o", str(td_path / "bad2.so")])
        record("riscv32-shared-zerocc-link-refused",
               r_zl.returncode != 0 and "--zerocc-link" in r_zl.stderr,
               f"rc={r_zl.returncode} err={r_zl.stderr!r}")

        # ---- 5. Stage 2a: Initial-Exec TLS (R_X86_64_GOTTPOFF) & pthread .so diff ----
        tls_reloc_c = td_path / "tls_reloc.c"
        tls_reloc_c.write_text(TLS_RELOC_SRC)
        t_raw_pic = td_path / "tls_pic_raw.o"
        t_asm_pic_s = td_path / "tls_pic_asm.s"
        t_asm_pic = td_path / "tls_pic_asm.o"
        t_raw_le = td_path / "tls_le_raw.o"
        t_raw_ie = td_path / "tls_ie_raw.o"

        r_tp1 = run([zerocc, "-fPIC", "-O2", "-c", str(tls_reloc_c), "-o", str(t_raw_pic)])
        r_tp2 = run([zerocc, "-fPIC", "-O2", "-S", str(tls_reloc_c), "-o", str(t_asm_pic_s)])
        r_tp3 = run(["gcc", "-c", str(t_asm_pic_s), "-o", str(t_asm_pic)]) if r_tp2.returncode == 0 else None
        r_tle = run([zerocc, "-O2", "-c", str(tls_reloc_c), "-o", str(t_raw_le)])
        r_tie = run([zerocc, "-ftls-model=initial-exec", "-O2", "-c", str(tls_reloc_c), "-o", str(t_raw_ie)])

        if all(r and r.returncode == 0 for r in (r_tp1, r_tp2, r_tp3, r_tle, r_tie)):
            pic_raw_r = {rt for rt, _ in parse_text_relocs(t_raw_pic)}
            pic_asm_r = {rt for rt, _ in parse_text_relocs(t_asm_pic)}
            le_raw_r = {rt for rt, _ in parse_text_relocs(t_raw_le)}
            ie_raw_r = {rt for rt, _ in parse_text_relocs(t_raw_ie)}
            ok_tls_r = (pic_raw_r == {"R_X86_64_GOTTPOFF"} and
                        pic_asm_r == {"R_X86_64_GOTTPOFF"} and
                        le_raw_r == {"R_X86_64_TPOFF32"} and
                        ie_raw_r == {"R_X86_64_GOTTPOFF"})
            record("tls-ie-gottpoff-reloc-contract", ok_tls_r,
                   f"pic_raw={pic_raw_r} pic_asm={pic_asm_r} le={le_raw_r} ie={ie_raw_r}")
        else:
            record("tls-ie-gottpoff-reloc-contract", False,
                   f"compile failed: {[r.stderr if r else None for r in (r_tp1, r_tp2, r_tp3, r_tle, r_tie)]}")

        r_ld = run([zerocc, "-ftls-model=local-dynamic", "-c", str(tls_reloc_c), "-o", str(td_path / "ld.o")])
        record("tls-model-ld-refused", r_ld.returncode != 0 and "not supported" in r_ld.stderr,
               f"rc={r_ld.returncode} err={r_ld.stderr!r}")

        # Stage 3b: General-Dynamic TLS (R_X86_64_TLSGD + R_X86_64_PLT32 __tls_get_addr)
        t_gd_raw = td_path / "tls_gd_raw.o"
        t_gd_s = td_path / "tls_gd_asm.s"
        t_gd_asm = td_path / "tls_gd_asm.o"
        r_g1 = run([zerocc, "-fPIC", "-ftls-model=global-dynamic", "-O2", "-c", str(tls_reloc_c), "-o", str(t_gd_raw)])
        r_g2 = run([zerocc, "-fPIC", "-ftls-model=global-dynamic", "-O2", "-S", str(tls_reloc_c), "-o", str(t_gd_s)])
        r_g3 = run(["gcc", "-c", str(t_gd_s), "-o", str(t_gd_asm)]) if r_g2.returncode == 0 else None
        if r_g1.returncode == 0 and r_g2.returncode == 0 and r_g3 and r_g3.returncode == 0:
            raw_gd = parse_text_relocs(t_gd_raw)
            asm_gd = parse_text_relocs(t_gd_asm)
            ok_gd_r = (raw_gd == asm_gd and len(raw_gd) == 6 and
                       all(raw_gd[k][0] == "R_X86_64_TLSGD" and
                           raw_gd[k + 1] == ("R_X86_64_PLT32", "__tls_get_addr")
                           for k in (0, 2, 4)))
            record("tls-gd-reloc-contract", ok_gd_r, f"raw={raw_gd} asm={asm_gd}")
        else:
            record("tls-gd-reloc-contract", False,
                   f"raw={r_g1.stderr!r} asm={r_g2.stderr!r} as={r_g3.stderr if r_g3 else None!r}")

        gd_so_c = td_path / "gd_dl_lib.c"
        gd_so_c.write_text(TLS_GD_DLOPEN_SO_SRC)
        gd_run_c = td_path / "gd_dl_runner.c"
        gd_run_c.write_text(TLS_GD_DLOPEN_RUNNER)
        gd_runner = td_path / "gd_dl_runner"
        gd_ref_so = td_path / "libgdref.so"
        r_grc = run(["gcc", "-O2", "-pthread", str(gd_run_c), "-ldl", "-o", str(gd_runner)])
        r_grs = run(["gcc", "-shared", "-fPIC", "-ftls-model=global-dynamic", "-O2",
                     str(gd_so_c), "-o", str(gd_ref_so)])
        r_grr = run([str(gd_runner), str(gd_ref_so)]) if r_grc.returncode == 0 and r_grs.returncode == 0 else None
        if r_grr and r_grr.returncode == 0:
            for opt in (0, 2, 3):
                oflag = f"-O{opt}"
                zc_gd_so = td_path / f"libgdzc_O{opt}.so"
                r_zs = run([zerocc, "-shared", "-fPIC", "-ftls-model=global-dynamic",
                            oflag, str(gd_so_c), "-o", str(zc_gd_so)])
                if r_zs.returncode != 0:
                    record(f"tls-gd-dlopen-pthread {oflag}", False, r_zs.stdout + r_zs.stderr)
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(zc_gd_so)
                r_zr = run([str(gd_runner), str(zc_gd_so)]) if ok_elf else None
                ok_gd = bool(ok_elf and r_zr and r_zr.returncode == 0 and r_zr.stdout == r_grr.stdout)
                record(f"tls-gd-dlopen-pthread {oflag}", ok_gd,
                       f"elf={msg_elf} got={(r_zr.returncode, r_zr.stdout, r_zr.stderr) if r_zr else None} want={r_grr.stdout!r}")
        else:
            record("tls-gd-dlopen-pthread-ref", False, f"rc={r_grc.stderr!r} so={r_grs.stderr!r}")

        tls_so_c = td_path / "tls_lib.c"
        tls_so_c.write_text(TLS_SO_SRC)
        tls_h_c = td_path / "tls_harness.c"
        tls_h_c.write_text(TLS_HARNESS_SRC)
        tls_ref_so = td_path / "libtlsref.so"
        tls_ref_exe = td_path / "tls_ref_exe"
        r_tr1 = run(["gcc", "-shared", "-fPIC", "-ftls-model=initial-exec", "-O2",
                     str(tls_so_c), "-o", str(tls_ref_so)])
        r_tr2 = run(["gcc", "-pthread", str(tls_h_c), "-L" + str(td_path), "-ltlsref",
                     "-Wl,-rpath," + str(td_path), "-o", str(tls_ref_exe)])
        r_tr3 = run([str(tls_ref_exe)]) if r_tr1.returncode == 0 and r_tr2.returncode == 0 else None
        if not r_tr3 or r_tr3.returncode != 0:
            record("tls-pthread-shared-ref", False, f"so={r_tr1.stderr!r} exe={r_tr2.stderr!r}")
        else:
            tls_ref_out = r_tr3.stdout
            for opt in args.opt_levels:
                oflag = f"-O{opt}"
                zc_tso = td_path / f"libtlszc_O{opt}.so"
                zc_texe = td_path / f"tls_zc_O{opt}"
                r_ts = run([zerocc, "-shared", "-fPIC", oflag, str(tls_so_c), "-o", str(zc_tso)])
                if r_ts.returncode != 0:
                    record(f"tls-pthread-shared {oflag}", False, r_ts.stdout + r_ts.stderr)
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(zc_tso)
                if not ok_elf:
                    record(f"tls-pthread-shared {oflag}", False, msg_elf)
                    continue
                r_tl = run(["gcc", "-pthread", str(tls_h_c), "-L" + str(td_path), f"-ltlszc_O{opt}",
                            "-Wl,-rpath," + str(td_path), "-o", str(zc_texe)])
                r_trun = run([str(zc_texe)]) if r_tl.returncode == 0 else None
                ok = bool(r_trun and r_trun.returncode == 0 and r_trun.stdout == tls_ref_out)
                record(f"tls-pthread-shared {oflag}", ok,
                       f"lk={r_tl.stderr!r} run={(r_trun.returncode, r_trun.stdout) if r_trun else None} want={tls_ref_out!r}")

        # ---- 6. Stage 2b: -fvisibility=hidden, zero_rt_pic.a, libzero_rt.so, errno/malloc policy ----
        vis_c = td_path / "vis_hidden.c"
        vis_c.write_text(VIS_HIDDEN_SO_SRC)
        vis_so = td_path / "libvis_hidden.so"
        r_vh = run([zerocc, "-shared", "-fPIC", "-fvisibility=hidden", "-O2", str(vis_c), "-o", str(vis_so)])
        if r_vh.returncode != 0:
            record("fvisibility-hidden-shared", False, r_vh.stdout + r_vh.stderr)
        else:
            ok_elf, msg_elf = check_elf_dyn_no_textrel(vis_so)
            nm_out = run(["nm", "-D", "--defined-only", str(vis_so)]).stdout
            dynsyms = {line.split()[-1] for line in nm_out.splitlines() if line.strip()}
            ok_vis = (ok_elf and
                      "direct_exported" in dynsyms and
                      "proto_exported" in dynsyms and
                      "internal_fn" not in dynsyms and
                      "internal_var" not in dynsyms)
            record("fvisibility-hidden-shared", ok_vis,
                   f"elf={msg_elf} dynsyms={sorted(dynsyms)}")

        r_vb = run([zerocc, "-fvisibility=bogus", "-c", str(vis_c), "-o", str(td_path / "vb.o")])
        record("fvisibility-unknown-refused", r_vb.returncode != 0 and "unknown visibility" in r_vb.stderr,
               f"rc={r_vb.returncode} err={r_vb.stderr!r}")

        # Audit build/lib/zero_rt_pic.a and build/lib/libzero_rt.so
        forbidden_libc = {
            "malloc", "free", "calloc", "realloc", "printf", "fprintf",
            "errno", "zc_errno", "exit", "_exit", "strlen", "memcpy",
        }
        rt_pic_a = REPO / "build" / "lib" / "zero_rt_pic.a"
        rt_so = REPO / "build" / "lib" / "libzero_rt.so"
        if rt_pic_a.is_file():
            sym_r = run(["readelf", "-sW", str(rt_pic_a)])
            non_hidden = []
            found_forb = []
            for line in sym_r.stdout.splitlines():
                parts = line.split()
                if len(parts) >= 8 and parts[4] == "GLOBAL" and parts[6] != "UND":
                    if parts[5] != "HIDDEN":
                        non_hidden.append((parts[7], parts[5]))
                    if parts[7] in forbidden_libc:
                        found_forb.append(parts[7])
            rel_r = run(["readelf", "-rW", str(rt_pic_a)])
            in_text = False
            bad_abs64 = []
            for line in rel_r.stdout.splitlines():
                m = re.match(r"^Relocation section '([^']+)'", line)
                if m:
                    in_text = m.group(1) in (".rela.text", ".rela..text")
                    continue
                if in_text and "R_X86_64_64" in line:
                    bad_abs64.append(line.strip())
            record("zero_rt_pic.a-hidden-pic-policy",
                   not non_hidden and not found_forb and not bad_abs64,
                   f"non_hidden={non_hidden[:5]} forbidden={found_forb} abs64={bad_abs64[:5]}")
        else:
            record("zero_rt_pic.a-hidden-pic-policy", False, f"missing {rt_pic_a}")

        if rt_so.is_file():
            ok_elf, msg_elf = check_elf_dyn_no_textrel(rt_so)
            nm_so = run(["nm", "-D", "--defined-only", str(rt_so)]).stdout
            so_syms = {line.split()[-1] for line in nm_so.splitlines() if line.strip()}
            need_syms = {"zc_sdiv128", "zc_checked_overflow128", "__addtf3",
                         "zc_ext80_complex_product", "__zc_atomic_lock_acquire"}
            missing = sorted(need_syms - so_syms)
            forb_hit = sorted(forbidden_libc & so_syms)
            record("libzero_rt.so-exports-and-policy",
                   ok_elf and not missing and not forb_hit,
                   f"elf={msg_elf} missing={missing} forbidden={forb_hit}")
        else:
            record("libzero_rt.so-exports-and-policy", False, f"missing {rt_so}")

        # User .so with __int128 helpers + overflow128 + host malloc/errno policy
        pol_so_c = td_path / "policy_lib.c"
        pol_so_c.write_text(HELPER_POLICY_SO_SRC)
        pol_h_c = td_path / "policy_harness.c"
        pol_h_c.write_text(HELPER_POLICY_HARNESS_SRC)
        pol_ref_so = td_path / "libpolref.so"
        pol_ref_exe = td_path / "pol_ref_exe"
        r_pr1 = run(["gcc", "-shared", "-fPIC", "-fno-semantic-interposition", "-O2",
                     str(pol_so_c), "-o", str(pol_ref_so)])
        r_pr2 = run(["gcc", str(pol_h_c), "-L" + str(td_path), "-lpolref",
                     "-Wl,-rpath," + str(td_path), "-o", str(pol_ref_exe)])
        r_pr3 = run([str(pol_ref_exe)]) if r_pr1.returncode == 0 and r_pr2.returncode == 0 else None

        pol_zc_so = td_path / "libpolzc.so"
        pol_zc_exe = td_path / "pol_zc_exe"
        r_pz1 = run([zerocc, "-shared", "-fPIC", "-O2", str(pol_so_c), "-o", str(pol_zc_so)])
        if r_pz1.returncode != 0 or not r_pr3 or r_pr3.returncode != 0:
            record("shared-int128-malloc-errno-policy", False,
                   f"zc_so={r_pz1.stdout}{r_pz1.stderr} ref={r_pr1.stderr}{r_pr2.stderr}")
        else:
            ok_elf, msg_elf = check_elf_dyn_no_textrel(pol_zc_so)
            nm_p = run(["nm", "-D", "--defined-only", str(pol_zc_so)]).stdout
            p_syms = {line.split()[-1] for line in nm_p.splitlines() if line.strip()}
            leaked = sorted({"zc_sdiv128", "zc_smod128", "zc_checked_overflow128"} & p_syms)
            r_pz2 = run(["gcc", str(pol_h_c), "-L" + str(td_path), "-lpolzc",
                         "-Wl,-rpath," + str(td_path), "-o", str(pol_zc_exe)])
            r_pz3 = run([str(pol_zc_exe)]) if r_pz2.returncode == 0 else None
            ok_pol = (ok_elf and not leaked and r_pz3 and r_pz3.returncode == 0 and
                      r_pz3.stdout == r_pr3.stdout and "ok_p=1 err_enoent=1 host_matches=1" in r_pz3.stdout)
            record("shared-int128-malloc-errno-policy", ok_pol,
                   f"elf={msg_elf} leaked={leaked} lk={r_pz2.stderr!r} "
                   f"got={r_pz3.stdout if r_pz3 else None!r} want={r_pr3.stdout!r}")

        # ---- 7. Stage 3a: -fsemantic-interposition (LD_PRELOAD) & -fPIE copy-reloc avoidance ----
        pie_cr_c = td_path / "pie_cr.c"
        pie_cr_c.write_text(PIE_COPY_RELOC_SRC)
        pie_cr_o = td_path / "pie_cr.o"
        r_pcr = run([zerocc, "-fPIE", "-O2", "-c", str(pie_cr_c), "-o", str(pie_cr_o)])
        if r_pcr.returncode == 0:
            pcr_map = {}
            for rt, sym in parse_text_relocs(pie_cr_o):
                pcr_map.setdefault(sym, set()).add(rt)
            ok_pcr = (pcr_map.get("def_var") == {"R_X86_64_PC32"} and
                      pcr_map.get("ext_var") == {"R_X86_64_REX_GOTPCRELX"})
            record("fpie-own-pc32-ext-got-no-copyreloc", ok_pcr, f"relocs={pcr_map}")
        else:
            record("fpie-own-pc32-ext-got-no-copyreloc", False, r_pcr.stderr)

        ip_tgt_c = td_path / "ip_target.c"
        ip_tgt_c.write_text(INTERPOSE_TARGET_SRC)
        ip_pre_c = td_path / "ip_preload.c"
        ip_pre_c.write_text(INTERPOSE_PRELOAD_SRC)
        ip_har_c = td_path / "ip_harness.c"
        ip_har_c.write_text(INTERPOSE_HARNESS_SRC)

        pre_so = td_path / "libpreload.so"
        r_pre = run(["gcc", "-shared", "-fPIC", "-O2", str(ip_pre_c), "-o", str(pre_so)])
        ref_ip_so = td_path / "libipref.so"
        ref_ip_exe = td_path / "ip_ref_exe"
        r_ir1 = run(["gcc", "-shared", "-fPIC", "-fsemantic-interposition", "-O2",
                     str(ip_tgt_c), "-o", str(ref_ip_so)])
        r_ir2 = run(["gcc", str(ip_har_c), "-L" + str(td_path), "-lipref",
                     "-Wl,-rpath," + str(td_path), "-o", str(ref_ip_exe)])
        if r_pre.returncode == 0 and r_ir1.returncode == 0 and r_ir2.returncode == 0:
            env_pre = dict(os.environ)
            env_pre["LD_PRELOAD"] = str(pre_so)
            r_ir_base = run([str(ref_ip_exe)])
            r_ir_pre = subprocess.run([str(ref_ip_exe)], env=env_pre, capture_output=True, text=True, timeout=30)
            for opt in (0, 2, 3):
                oflag = f"-O{opt}"
                zc_ip_so = td_path / f"libipzc_O{opt}.so"
                zc_ip_exe = td_path / f"ip_zc_O{opt}"
                r_iz1 = run([zerocc, "-shared", "-fPIC", "-fsemantic-interposition",
                             oflag, str(ip_tgt_c), "-o", str(zc_ip_so)])
                if r_iz1.returncode != 0:
                    record(f"ld-preload-interposition {oflag}", False, r_iz1.stdout + r_iz1.stderr)
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(zc_ip_so)
                r_iz2 = run(["gcc", str(ip_har_c), "-L" + str(td_path), f"-lipzc_O{opt}",
                             "-Wl,-rpath," + str(td_path), "-o", str(zc_ip_exe)])
                if not ok_elf or r_iz2.returncode != 0:
                    record(f"ld-preload-interposition {oflag}", False, f"elf={msg_elf} lk={r_iz2.stderr!r}")
                    continue
                r_zb = run([str(zc_ip_exe)])
                r_zp = subprocess.run([str(zc_ip_exe)], env=env_pre, capture_output=True, text=True, timeout=30)
                ok_ip = (r_zb.returncode == 0 and r_zb.stdout == r_ir_base.stdout and
                         r_zp.returncode == 0 and r_zp.stdout == r_ir_pre.stdout and
                         r_zp.stdout != r_zb.stdout)
                record(f"ld-preload-interposition {oflag}", ok_ip,
                       f"base={r_zb.stdout!r} want_base={r_ir_base.stdout!r} "
                       f"pre={r_zp.stdout!r} want_pre={r_ir_pre.stdout!r}")
        else:
            record("ld-preload-interposition-setup", False,
                   f"pre={r_pre.stderr!r} ref={r_ir1.stderr!r} lk={r_ir2.stderr!r}")

        # ---- 8. Stage 3c: AArch64 PIC-lite (ADRP+:got:) & QEMU dynlink.c .so gate ----
        a64_cc = shutil.which("aarch64-linux-gnu-gcc")
        a64_musl = shutil.which("musl-gcc-aarch64")
        a64_qemu = shutil.which("qemu-aarch64-static")
        if a64_cc:
            for opt in (0, 2):
                oflag = f"-O{opt}"
                a64_raw_o = td_path / f"a64_raw_O{opt}.o"
                a64_asm_s = td_path / f"a64_asm_O{opt}.s"
                a64_asm_o = td_path / f"a64_asm_O{opt}.o"
                r1 = run([zerocc, "--target", "aarch64", "-fPIC", oflag, "-c", str(probe_c), "-o", str(a64_raw_o)])
                r2 = run([zerocc, "--target", "aarch64", "-fPIC", oflag, "-S", str(probe_c), "-o", str(a64_asm_s)])
                r3 = run([a64_cc, "-c", str(a64_asm_s), "-o", str(a64_asm_o)]) if r2.returncode == 0 else None
                if r1.returncode != 0 or r2.returncode != 0 or not r3 or r3.returncode != 0:
                    record(f"aarch64-pic-reloc-contract {oflag}", False,
                           f"raw={r1.stderr!r} asm={r2.stderr!r} as={r3.stderr if r3 else None!r}")
                    continue
                rr = parse_text_relocs(a64_raw_o)
                ar = parse_text_relocs(a64_asm_o)
                rr_m = {}
                for rt, sym in rr:
                    rr_m.setdefault(sym, set()).add(rt)
                ar_m = {}
                for rt, sym in ar:
                    ar_m.setdefault(sym, set()).add(rt)
                got_set = {"R_AARCH64_ADR_GOT_PAGE", "R_AARCH64_LD64_GOT_LO12_NC"}
                pc_set = {"R_AARCH64_ADR_PREL_PG_HI21", "R_AARCH64_ADD_ABS_LO12_NC"}
                errs = []
                if any(rt == "R_AARCH64_ABS64" for rt, _ in rr + ar):
                    errs.append("forbidden R_AARCH64_ABS64 in .text")
                if not pc_set.issubset(rr_m.get("loc_var", set())):
                    errs.append(f"raw loc_var={rr_m.get('loc_var')}")
                if not pc_set.issubset(rr_m.get("hid_var", set())) or not pc_set.issubset(ar_m.get("hid_var", set())):
                    errs.append(f"hid_var raw={rr_m.get('hid_var')} asm={ar_m.get('hid_var')}")
                for sym in ("def_var", "prot_var", "weak_var", "ext_var", "def_fn", "ext_fn"):
                    if not got_set.issubset(rr_m.get(sym, set())):
                        errs.append(f"raw {sym}={rr_m.get(sym)}")
                    if not got_set.issubset(ar_m.get(sym, set())):
                        errs.append(f"asm {sym}={ar_m.get(sym)}")
                record(f"aarch64-pic-reloc-contract {oflag}", not errs, "; ".join(errs))

            if a64_musl and a64_qemu:
                a64_runner = td_path / "a64_zc_dl_runner"
                r_ar = run([a64_musl, "-static", "-O2", f"-I{REPO}",
                            str(td_path / "zc_dl_runner.c"), str(DYNLINK_C), "-o", str(a64_runner)])
                for opt in (0, 2):
                    oflag = f"-O{opt}"
                    a64_so = td_path / f"libdl_a64_O{opt}.so"
                    r_so = run([zerocc, "--target", "aarch64", "-shared", "-fPIC", oflag,
                                str(dl_so_c), "-o", str(a64_so)])
                    if r_so.returncode != 0 or r_ar.returncode != 0:
                        record(f"aarch64-shared-qemu-dynlink {oflag}", False,
                               f"so={r_so.stdout}{r_so.stderr} runner={r_ar.stderr}")
                        continue
                    ok_elf, msg_elf = check_elf_dyn_no_textrel(a64_so)
                    r_q = run([a64_qemu, str(a64_runner), str(a64_so)]) if ok_elf else None
                    ok_q = bool(ok_elf and r_q and r_q.returncode == 0 and "zc-dlopen PASS 150 dlopen-ok" in r_q.stdout)
                    record(f"aarch64-shared-qemu-dynlink {oflag}", ok_q,
                           f"elf={msg_elf} qemu={(r_q.returncode, r_q.stdout, r_q.stderr) if r_q else None}")

        # ---- 9. Stage 3d: RISC-V 64/32 PIC-lite (GOT_HI20 + CALL_PLT) & QEMU dynlink.c .so gate ----
        rv_cc = shutil.which("riscv64-linux-gnu-gcc")
        rv_musl = shutil.which("musl-gcc-riscv64")
        rv_qemu = shutil.which("qemu-riscv64-static")
        if rv_cc:
            for rv_tgt, as_flags, opts_list in (
                ("riscv64", ["-march=rv64gc", "-mabi=lp64d"], (0, 2)),
                ("riscv32", ["-march=rv32gc", "-mabi=ilp32"], (2,)),
            ):
                for opt in opts_list:
                    oflag = f"-O{opt}"
                    rv_raw_o = td_path / f"{rv_tgt}_raw_O{opt}.o"
                    rv_asm_s = td_path / f"{rv_tgt}_asm_O{opt}.s"
                    rv_asm_o = td_path / f"{rv_tgt}_asm_O{opt}.o"
                    r1 = run([zerocc, "--target", rv_tgt, "-fPIC", oflag, "-c", str(probe_c), "-o", str(rv_raw_o)])
                    r2 = run([zerocc, "--target", rv_tgt, "-fPIC", oflag, "-S", str(probe_c), "-o", str(rv_asm_s)])
                    r3 = run([rv_cc, *as_flags, "-c", str(rv_asm_s), "-o", str(rv_asm_o)]) if r2.returncode == 0 else None
                    if r1.returncode != 0 or r2.returncode != 0 or not r3 or r3.returncode != 0:
                        record(f"{rv_tgt}-pic-reloc-contract {oflag}", False,
                               f"raw={r1.stderr!r} asm={r2.stderr!r} as={r3.stderr if r3 else None!r}")
                        continue
                    rr = parse_text_relocs(rv_raw_o)
                    ar = parse_text_relocs(rv_asm_o)
                    rr_m = {}
                    for rt, sym in rr:
                        rr_m.setdefault(sym, set()).add(rt)
                    ar_m = {}
                    for rt, sym in ar:
                        ar_m.setdefault(sym, set()).add(rt)
                    errs = []
                    if "R_RISCV_PCREL_HI20" not in rr_m.get("loc_var", set()):
                        errs.append(f"raw loc_var={rr_m.get('loc_var')}")
                    if "R_RISCV_PCREL_HI20" not in rr_m.get("hid_var", set()) or \
                       "R_RISCV_PCREL_HI20" not in ar_m.get("hid_var", set()):
                        errs.append(f"hid_var raw={rr_m.get('hid_var')} asm={ar_m.get('hid_var')}")
                    for sym in ("def_var", "prot_var", "weak_var", "ext_var", "def_fn", "ext_fn"):
                        if "R_RISCV_GOT_HI20" not in rr_m.get(sym, set()):
                            errs.append(f"raw {sym}={rr_m.get(sym)}")
                        if "R_RISCV_GOT_HI20" not in ar_m.get(sym, set()):
                            errs.append(f"asm {sym}={ar_m.get(sym)}")
                    if "R_RISCV_CALL_PLT" not in rr_m.get("ext_fn", set()) or \
                       "R_RISCV_CALL_PLT" not in ar_m.get("ext_fn", set()):
                        errs.append(f"ext_fn call raw={rr_m.get('ext_fn')} asm={ar_m.get('ext_fn')}")
                    record(f"{rv_tgt}-pic-reloc-contract {oflag}", not errs, "; ".join(errs))

            # RV32 -shared builds clean ET_DYN with zero DT_TEXTREL
            rv32_so = td_path / "libdl_rv32.so"
            r_rv32 = run([zerocc, "--target", "riscv32", "-shared", "-fPIC", "-O2",
                          str(dl_so_c), "-o", str(rv32_so)])
            if r_rv32.returncode == 0:
                ok_elf, msg_elf = check_elf_dyn_no_textrel(rv32_so)
                record("riscv32-shared-build-no-textrel", ok_elf, msg_elf)
            else:
                record("riscv32-shared-build-no-textrel", False, r_rv32.stdout + r_rv32.stderr)

            if rv_musl and rv_qemu:
                rv_runner = td_path / "rv64_zc_dl_runner"
                r_rr = run([rv_musl, "-static", "-O2", f"-I{REPO}",
                            str(td_path / "zc_dl_runner.c"), str(DYNLINK_C), "-o", str(rv_runner)])
                for opt in (0, 2):
                    oflag = f"-O{opt}"
                    rv_so = td_path / f"libdl_rv64_O{opt}.so"
                    r_so = run([zerocc, "--target", "riscv64", "-shared", "-fPIC", oflag,
                                str(dl_so_c), "-o", str(rv_so)])
                    if r_so.returncode != 0 or r_rr.returncode != 0:
                        record(f"riscv64-shared-qemu-dynlink {oflag}", False,
                               f"so={r_so.stdout}{r_so.stderr} runner={r_rr.stderr}")
                        continue
                    ok_elf, msg_elf = check_elf_dyn_no_textrel(rv_so)
                    r_q = run([rv_qemu, str(rv_runner), str(rv_so)]) if ok_elf else None
                    ok_q = bool(ok_elf and r_q and r_q.returncode == 0 and "zc-dlopen PASS 150 dlopen-ok" in r_q.stdout)
                    record(f"riscv64-shared-qemu-dynlink {oflag}", ok_q,
                           f"elf={msg_elf} qemu={(r_q.returncode, r_q.stdout, r_q.stderr) if r_q else None}")

        # ---- 10. Stage 4a: Own-linker x86-64 ET_DYN shared library core ----
        own_cli_c = td_path / "own_link_shared_cli.c"
        own_cli_c.write_text(
            '#include <stdio.h>\n'
            '#include <string.h>\n'
            '#include "zero_cc/linker/linker_shared.h"\n'
            'int main(int argc, char **argv) {\n'
            '    const char *out = NULL, *soname = NULL;\n'
            '    const char *objs[64]; int nobj = 0;\n'
            '    const char *ars[16];  int nar = 0;\n'
            '    int allow_undef = 0;\n'
            '    for (int i = 1; i < argc; i++) {\n'
            '        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out = argv[++i];\n'
            '        else if (strcmp(argv[i], "--soname") == 0 && i + 1 < argc) soname = argv[++i];\n'
            '        else if (strcmp(argv[i], "--allow-undef") == 0) allow_undef = 1;\n'
            '        else if (strlen(argv[i]) > 2 && strcmp(argv[i] + strlen(argv[i]) - 2, ".a") == 0) ars[nar++] = argv[i];\n'
            '        else objs[nobj++] = argv[i];\n'
            '    }\n'
            '    ZcSharedLinkOpts opts = { .soname = soname, .allow_undefined = (allow_undef != 0) };\n'
            '    char err[512] = {0};\n'
            '    if (zero_cc_link_shared(out, objs, nobj, ars, nar, &opts, err, sizeof(err)) != 0) {\n'
            '        fprintf(stderr, "link_shared error: %s\\n", err);\n'
            '        return 1;\n'
            '    }\n'
            '    return 0;\n'
            '}\n'
        )
        own_cli = td_path / "own_link_shared_cli"
        r_cli = run([
            "gcc", "-O2", f"-I{REPO}/src", f"-I{REPO}/include",
            str(own_cli_c),
            str(REPO / "src/zero_cc/linker/linker_shared.c"),
            str(REPO / "src/zero_cc/linker/elf_reader.c"),
            str(REPO / "src/zero_cc/linker/ar_reader.c"),
            "-o", str(own_cli),
        ])
        if r_cli.returncode != 0:
            record("own-linker-et-dyn-harness-build", False, r_cli.stderr)
        else:
            own_lib_c = td_path / "own_et_dyn_lib.c"
            own_lib_c.write_text(
                'int exported_val = 40;\n'
                'static int static_secret = 7;\n'
                '__attribute__((visibility("hidden"))) int hidden_val = 5;\n'
                'int bss_arr[8];\n'
                'int ctor_ran = 0;\n'
                'int *dtor_slot = 0;\n'
                'static const char *tag_str = "own-et-dyn-ok";\n'
                'static int add_local(int x) { return x + static_secret + hidden_val; }\n'
                'int (*fn_table[2])(int) = { add_local, 0 };\n'
                '__attribute__((constructor)) static void on_load(void) { ctor_ran = 123; bss_arr[3] = 9; }\n'
                '__attribute__((destructor)) static void on_unload(void) { if (dtor_slot) *dtor_slot = 777; }\n'
                'int compute(int x) {\n'
                '    unsigned __int128 a = ((unsigned __int128)1 << 70) + (unsigned)x;\n'
                '    unsigned __int128 q = a / 1000000007ULL;\n'
                '    int rem = (int)(a - q * 1000000007ULL);\n'
                '    return exported_val + fn_table[0](x) + bss_arr[3] + (rem >= 0 ? 1 : 0);\n'
                '}\n'
                'const char *get_tag(void) { return tag_str; }\n'
            )
            own_dl_c = td_path / "own_et_dyn_host.c"
            own_dl_c.write_text(
                '#include <dlfcn.h>\n'
                '#include <stdio.h>\n'
                '#include <string.h>\n'
                'int main(int argc, char **argv) {\n'
                '    void *h = dlopen(argv[1], RTLD_NOW);\n'
                '    if (!h) { fprintf(stderr, "dlopen: %s\\n", dlerror()); return 1; }\n'
                '    int *ctor = (int *)dlsym(h, "ctor_ran");\n'
                '    int **dslot = (int **)dlsym(h, "dtor_slot");\n'
                '    int (*comp)(int) = (int (*)(int))dlsym(h, "compute");\n'
                '    const char *(*gtag)(void) = (const char *(*)(void))dlsym(h, "get_tag");\n'
                '    void *hid = dlsym(h, "hidden_val");\n'
                '    if (!ctor || !dslot || !comp || !gtag) { fprintf(stderr, "dlsym fail\\n"); return 2; }\n'
                '    if (hid != NULL) { fprintf(stderr, "hidden leaked!\\n"); return 3; }\n'
                '    int dtor_flag = 0;\n'
                '    *dslot = &dtor_flag;\n'
                '    int r = comp(10);\n'
                '    const char *t = gtag();\n'
                '    int tag_ok = (t && strcmp(t, "own-et-dyn-ok") == 0);\n'
                '    int cv = *ctor;\n'
                '    dlclose(h);\n'
                '    if (cv != 123 || r != 72 || !tag_ok || dtor_flag != 777) {\n'
                '        fprintf(stderr, "mismatch cv=%d r=%d tag_ok=%d dtor=%d\\n", cv, r, tag_ok, dtor_flag);\n'
                '        return 4;\n'
                '    }\n'
                '    printf("OWN-GLIBC-PASS %d %d own-et-dyn-ok %d\\n", cv, r, dtor_flag);\n'
                '    return 0;\n'
                '}\n'
            )
            own_dl_bin = td_path / "own_et_dyn_host"
            r_oh = run(["gcc", "-O2", str(own_dl_c), "-ldl", "-o", str(own_dl_bin)])
            for opt in (0, 2):
                oflag = f"-O{opt}"
                lib_o = td_path / f"own_et_dyn_O{opt}.o"
                lib_so = td_path / f"libown_et_dyn_O{opt}.so"
                r_c = run([zerocc, "-c", "-fPIC", oflag, str(own_lib_c), "-o", str(lib_o)])
                r_l = run([str(own_cli), "--soname", "libown_et_dyn.so.1",
                           str(lib_o), str(REPO / "build/lib/zero_rt_pic.a"),
                           "-o", str(lib_so)]) if r_c.returncode == 0 else None
                if r_c.returncode != 0 or not r_l or r_l.returncode != 0:
                    record(f"own-linker-et-dyn-core {oflag}", False,
                           f"cc={r_c.stderr!r} lk={r_l.stderr if r_l else None!r}")
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(lib_so)
                rd_l = run(["readelf", "-W", "-l", str(lib_so)]).stdout
                rd_d = run(["readelf", "-W", "-d", str(lib_so)]).stdout
                rd_r = run(["readelf", "-W", "-r", str(lib_so)]).stdout
                errs = []
                if not ok_elf:
                    errs.append(msg_elf)
                if "RWE" in rd_l:
                    errs.append("PT_LOAD must be W^X (found RWE)")
                for tok in ("GNU_HASH", "STRTAB", "SYMTAB", "RELA", "INIT_ARRAY", "FINI_ARRAY", "BIND_NOW", "libown_et_dyn.so.1"):
                    if tok not in rd_d:
                        errs.append(f"missing {tok} in .dynamic")
                if "R_X86_64_GLOB_DAT" not in rd_r or "R_X86_64_RELATIVE" not in rd_r:
                    errs.append("expected GLOB_DAT and RELATIVE in .rela.dyn")
                r_g = run([str(own_dl_bin), str(lib_so)]) if r_oh.returncode == 0 and not errs else None
                if not r_g or r_g.returncode != 0 or "OWN-GLIBC-PASS 123 72 own-et-dyn-ok 777" not in r_g.stdout:
                    errs.append(f"glibc dlopen={None if not r_g else (r_g.returncode, r_g.stdout, r_g.stderr)}")
                # Also load the same own-linked .so via zero_rt/dlfcn/dynlink.c!
                own_z_c = td_path / "own_zc_dl_runner.c"
                if not own_z_c.exists():
                    own_z_c.write_text(
                        '#include <stdio.h>\n#include <string.h>\n#include "zero_rt/dlfcn/dynlink.h"\n'
                        'int main(int argc, char **argv) {\n'
                        '    void *h = zc_dlopen(argv[1], 2);\n'
                        '    if (!h) { fprintf(stderr, "zc_dlopen: %s\\n", zc_dlerror_msg()); return 1; }\n'
                        '    int *ctor = (int *)zc_dlsym(h, "ctor_ran");\n'
                        '    int (*comp)(int) = (int (*)(int))zc_dlsym(h, "compute");\n'
                        '    const char *(*gtag)(void) = (const char *(*)(void))zc_dlsym(h, "get_tag");\n'
                        '    if (!ctor || !comp || !gtag) return 2;\n'
                        '    int r = comp(10);\n'
                        '    const char *t = gtag();\n'
                        '    int tag_ok = (t && strcmp(t, "own-et-dyn-ok") == 0);\n'
                        '    int cv = *ctor;\n'
                        '    zc_dlclose(h);\n'
                        '    printf("OWN-ZCDL-PASS %d %d %s\\n", cv, r, tag_ok ? "own-et-dyn-ok" : "bad");\n'
                        '    return (cv == 123 && r == 72 && tag_ok) ? 0 : 3;\n'
                        '}\n'
                    )
                own_z_bin = td_path / "own_zc_dl_runner"
                if not own_z_bin.exists():
                    run(["gcc", "-O2", "-U_FORTIFY_SOURCE", f"-I{REPO}",
                         str(own_z_c), str(DYNLINK_C), "-o", str(own_z_bin)])
                r_z = run([str(own_z_bin), str(lib_so)]) if own_z_bin.exists() and not errs else None
                if not r_z or r_z.returncode != 0 or "OWN-ZCDL-PASS 123 72 own-et-dyn-ok" not in r_z.stdout:
                    errs.append(f"dynlink={None if not r_z else (r_z.returncode, r_z.stdout, r_z.stderr)}")
                record(f"own-linker-et-dyn-core {oflag}", not errs, "; ".join(errs))

            # Negative check: non-PIC object (R_X86_64_64 in .text) must be rejected (zero DT_TEXTREL)
            nonpic_o = td_path / "own_nonpic.o"
            r_np = run([zerocc, "-c", "-O0", str(own_lib_c), "-o", str(nonpic_o)])
            r_npl = run([str(own_cli), str(nonpic_o), str(REPO / "build/lib/zero_rt_pic.a"),
                         "-o", str(td_path / "should_fail.so")]) if r_np.returncode == 0 else None
            record("own-linker-et-dyn-rejects-nonpic",
                   bool(r_npl and r_npl.returncode != 0 and "-fPIC" in r_npl.stderr),
                   f"rc={r_npl.returncode if r_npl else None} err={r_npl.stderr if r_npl else None!r}")

            # ---- 11. Stage 4b: Own-linker .plt/.rela.plt (JUMP_SLOT) & external imports ----
            imp_lib_c = td_path / "own_imp_lib.c"
            imp_lib_c.write_text(
                '#include <stddef.h>\n'
                'extern int host_global;\n'
                'extern int host_callback(int x);\n'
                'extern size_t strlen(const char *s);\n'
                'extern void *malloc(size_t n);\n'
                'extern void free(void *p);\n'
                'extern int snprintf(char *buf, size_t n, const char *fmt, ...);\n'
                'int *host_ptr = &host_global;\n'
                'int own_imp_run(const char *s, int x, char *out, size_t outsz) {\n'
                '    int (*fp)(int) = host_callback;\n'
                '    int a = host_callback(x);\n'
                '    int b = fp(x + 1);\n'
                '    int len = (int)strlen(s);\n'
                '    char *tmp = (char *)malloc(64);\n'
                '    if (!tmp) return -1;\n'
                '    snprintf(tmp, 64, "%s:%d:%d", s, a, b);\n'
                '    int tlen = (int)strlen(tmp);\n'
                '    snprintf(out, outsz, "%s", tmp);\n'
                '    free(tmp);\n'
                '    *host_ptr += 5;\n'
                '    return a + b + len + tlen + host_global;\n'
                '}\n'
            )
            imp_host_c = td_path / "own_imp_host.c"
            imp_host_c.write_text(
                '#include <stdio.h>\n'
                '#include <string.h>\n'
                'int host_global = 100;\n'
                'int host_callback(int x) { return x * 3 + 1; }\n'
                'extern int own_imp_run(const char *s, int x, char *out, size_t outsz);\n'
                'int main(void) {\n'
                '    char buf[64] = {0};\n'
                '    int r = own_imp_run("hello", 7, buf, sizeof(buf));\n'
                '    printf("OWN-PLT-PASS r=%d g=%d buf=%s\\n", r, host_global, buf);\n'
                '    return (r == 168 && host_global == 105 && strcmp(buf, "hello:22:25") == 0) ? 0 : 1;\n'
                '}\n'
            )
            for opt in (0, 2):
                oflag = f"-O{opt}"
                imp_o = td_path / f"own_imp_O{opt}.o"
                imp_so = td_path / f"libown_imp_O{opt}.so"
                imp_exe = td_path / f"own_imp_host_O{opt}"
                r_c = run([zerocc, "-c", "-fPIC", oflag, str(imp_lib_c), "-o", str(imp_o)])
                r_l = run([str(own_cli), "--allow-undef", "--soname", f"libown_imp_O{opt}.so",
                           str(imp_o), "-o", str(imp_so)]) if r_c.returncode == 0 else None
                if r_c.returncode != 0 or not r_l or r_l.returncode != 0:
                    record(f"own-linker-plt-imports {oflag}", False,
                           f"cc={r_c.stderr!r} lk={r_l.stderr if r_l else None!r}")
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(imp_so)
                rd_d = run(["readelf", "-W", "-d", str(imp_so)]).stdout
                rd_r = run(["readelf", "-W", "-r", str(imp_so)]).stdout
                errs = []
                if not ok_elf:
                    errs.append(msg_elf)
                for tok in ("PLTGOT", "JMPREL", "PLTRELSZ", "PLTREL", "BIND_NOW"):
                    if tok not in rd_d:
                        errs.append(f"missing {tok} in .dynamic")
                for tok in ("R_X86_64_JUMP_SLOT", "R_X86_64_GLOB_DAT", "R_X86_64_64"):
                    if tok not in rd_r:
                        errs.append(f"missing {tok} in relocs")
                # Host gcc links directly against our own-linked .so and executes callbacks + libc!
                r_h = run(["gcc", "-O2", "-Wl,--export-dynamic", str(imp_host_c),
                           f"-L{td_path}", f"-lown_imp_O{opt}",
                           f"-Wl,-rpath,{td_path}", "-o", str(imp_exe)]) if not errs else None
                r_run = run([str(imp_exe)]) if r_h and r_h.returncode == 0 else None
                if not r_h or r_h.returncode != 0 or not r_run or r_run.returncode != 0:
                    errs.append(f"host_link={r_h.stderr if r_h else None!r} run={(r_run.returncode, r_run.stdout, r_run.stderr) if r_run else None}")
                record(f"own-linker-plt-imports {oflag}", not errs, "; ".join(errs))

        # ---- 12. Stage 4c: zerocc -shared --zerocc-link driver, ET_DYN DT_NEEDED & empty-PATH ----
        dep_c = td_path / "s4c_dep.c"
        dep_c.write_text(
            'int dep_bias = 30;\n'
            'int dep_mul(int x) { return x * 4 + dep_bias; }\n'
        )
        top_c = td_path / "s4c_top.c"
        top_c.write_text(
            'extern int dep_bias;\n'
            'extern int dep_mul(int x);\n'
            'int top_compute(int x) {\n'
            '    unsigned __int128 a = ((unsigned __int128)1 << 70) + (unsigned)x;\n'
            '    unsigned __int128 q = a / 1000000007ULL;\n'
            '    int ok = (a - q * 1000000007ULL) < 1000000007ULL ? 1 : 0;\n'
            '    return dep_mul(x) + dep_bias + ok;\n'
            '}\n'
        )
        libdep_so = td_path / "libdep.so"
        libdep_so1 = td_path / "libdep.so.1"
        libtop_so = td_path / "libtop.so"
        r_d1 = run([zerocc, "-shared", "--zerocc-link", "-Wl,-soname,libdep.so.1", "-O2",
                    str(dep_c), "-o", str(libdep_so)])
        if r_d1.returncode == 0:
            libdep_so1.symlink_to(libdep_so.name)
        r_d2 = run([zerocc, "-shared", "--zerocc-link", "-Wl,-soname,libtop.so.1", "-O2",
                    str(top_c), f"-L{td_path}", "-ldep", "-o", str(libtop_so)]) if r_d1.returncode == 0 else None
        if r_d1.returncode != 0 or not r_d2 or r_d2.returncode != 0:
            record("own-linker-driver-shared-dt-needed", False,
                   f"dep={r_d1.stdout}{r_d1.stderr} top={(r_d2.stdout + r_d2.stderr) if r_d2 else None}")
        else:
            ok_elf, msg_elf = check_elf_dyn_no_textrel(libtop_so)
            rd_d = run(["readelf", "-W", "-d", str(libtop_so)]).stdout
            errs = []
            if not ok_elf:
                errs.append(msg_elf)
            if "libtop.so.1" not in rd_d or "libdep.so.1" not in rd_d or "NEEDED" not in rd_d:
                errs.append(f"missing SONAME/NEEDED in .dynamic: {rd_d}")
            # Run under glibc dlopen and zero_rt/dlfcn/dynlink.c with LD_LIBRARY_PATH
            s4c_dl_c = td_path / "s4c_dl_host.c"
            s4c_dl_c.write_text(
                '#include <dlfcn.h>\n#include <stdio.h>\n'
                'int main(int argc, char **argv) {\n'
                '    void *h = dlopen(argv[1], RTLD_NOW);\n'
                '    if (!h) { fprintf(stderr, "dlopen: %s\\n", dlerror()); return 1; }\n'
                '    int (*fn)(int) = (int(*)(int))dlsym(h, "top_compute");\n'
                '    if (!fn) return 2;\n'
                '    int r = fn(5);\n'
                '    dlclose(h);\n'
                '    printf("S4C-PASS %d\\n", r);\n'
                '    return (r == 81) ? 0 : 3;\n'
                '}\n'
            )
            s4c_dl = td_path / "s4c_dl_host"
            r_hc = run(["gcc", "-O2", str(s4c_dl_c), "-ldl", "-o", str(s4c_dl)])
            env_ld = dict(os.environ)
            env_ld["LD_LIBRARY_PATH"] = str(td_path)
            r_hr = subprocess.run([str(s4c_dl), str(libtop_so)], env=env_ld, capture_output=True, text=True, timeout=30) if r_hc.returncode == 0 else None
            if not r_hr or r_hr.returncode != 0 or "S4C-PASS 81" not in r_hr.stdout:
                errs.append(f"glibc dt_needed={None if not r_hr else (r_hr.returncode, r_hr.stdout, r_hr.stderr)}")
            # Also test zero_rt/dlfcn/dynlink.c recursive DT_NEEDED loading!
            s4c_zc_c = td_path / "s4c_zc_host.c"
            s4c_zc_c.write_text(
                '#include <stdio.h>\n#include "zero_rt/dlfcn/dynlink.h"\n'
                'int main(int argc, char **argv) {\n'
                '    void *h = zc_dlopen(argv[1], 2);\n'
                '    if (!h) { fprintf(stderr, "zc_dlopen: %s\\n", zc_dlerror_msg()); return 1; }\n'
                '    int (*fn)(int) = (int(*)(int))zc_dlsym(h, "top_compute");\n'
                '    if (!fn) return 2;\n'
                '    int r = fn(5);\n'
                '    zc_dlclose(h);\n'
                '    printf("S4C-ZC-PASS %d\\n", r);\n'
                '    return (r == 81) ? 0 : 3;\n'
                '}\n'
            )
            s4c_zc = td_path / "s4c_zc_host"
            r_zc = run(["gcc", "-O2", "-U_FORTIFY_SOURCE", f"-I{REPO}",
                        str(s4c_zc_c), str(DYNLINK_C), "-o", str(s4c_zc)])
            r_zr = subprocess.run([str(s4c_zc), str(libtop_so)], env=env_ld, capture_output=True, text=True, timeout=30) if r_zc.returncode == 0 else None
            if not r_zr or r_zr.returncode != 0 or "S4C-ZC-PASS 81" not in r_zr.stdout:
                errs.append(f"dynlink dt_needed={None if not r_zr else (r_zr.returncode, r_zr.stdout, r_zr.stderr)}")
            record("own-linker-driver-shared-dt-needed", not errs, "; ".join(errs))

        # Empty-PATH hermetic x86-64 -shared build (zero host gcc/ld on PATH)
        herm_so = td_path / "libhermetic.so"
        env_empty = {"PATH": "", "HOME": os.environ.get("HOME", "/tmp")}
        r_hm = subprocess.run([zerocc, "-shared", "-O2", str(dep_c), "-o", str(herm_so)],
                              env=env_empty, capture_output=True, text=True, timeout=30)
        if r_hm.returncode != 0:
            record("hermetic-empty-path-shared", False, r_hm.stdout + r_hm.stderr)
        else:
            ok_elf, msg_elf = check_elf_dyn_no_textrel(herm_so)
            hm_dl_c = td_path / "hm_dl.c"
            hm_dl_c.write_text(
                '#include <dlfcn.h>\n#include <stdio.h>\n'
                'int main(int argc, char **argv) {\n'
                '    void *h = dlopen(argv[1], RTLD_NOW);\n'
                '    if (!h) { fprintf(stderr, "%s\\n", dlerror()); return 1; }\n'
                '    int (*fn)(int) = (int(*)(int))dlsym(h, "dep_mul");\n'
                '    int r = fn ? fn(7) : -1; dlclose(h);\n'
                '    return (r == 58) ? 0 : 2;\n'
                '}\n'
            )
            hm_dl = td_path / "hm_dl"
            r_h1 = run(["gcc", "-O2", str(hm_dl_c), "-ldl", "-o", str(hm_dl)])
            r_h2 = run([str(hm_dl), str(herm_so)]) if r_h1.returncode == 0 else None
            record("hermetic-empty-path-shared",
                   bool(ok_elf and r_h2 and r_h2.returncode == 0),
                   f"elf={msg_elf} run={(r_h2.returncode, r_h2.stderr) if r_h2 else None}")

        # ---- 13. Stage 4d: Cross-ISA own-linker ET_DYN (AArch64 & RISC-V 64) ----
        s4d_dep_c = td_path / "s4d_dep.c"
        s4d_dep_c.write_text(
            'int dep_bias = 30;\n'
            '__attribute__((visibility("hidden"))) int dep_hid = 7;\n'
            'int dep_ctor_ok = 0;\n'
            '__attribute__((constructor)) static void dep_init(void) { dep_ctor_ok = 1; }\n'
            'int dep_mul(int x) { return x * 4 + dep_bias + dep_hid; }\n'
        )
        s4d_top_c = td_path / "s4d_top.c"
        s4d_top_c.write_text(
            'extern int dep_bias;\n'
            'extern int dep_mul(int x);\n'
            'int *dep_bias_ptr = &dep_bias;\n'
            'static int local_add(int x) { return x + 3; }\n'
            'int (*local_fn_tab[2])(int) = { local_add, 0 };\n'
            'int top_ctor_val = 0;\n'
            '__attribute__((constructor)) static void top_init(void) { top_ctor_val = 11; }\n'
            'int top_run(int x) {\n'
            '    return dep_mul(x) + *dep_bias_ptr + local_fn_tab[0](x) + top_ctor_val;\n'
            '}\n'
        )
        s4d_dl_c = td_path / "s4d_zc_dl_runner.c"
        s4d_dl_c.write_text(
            '#include <stdio.h>\n#include "zero_rt/dlfcn/dynlink.h"\n'
            'int main(int argc, char **argv) {\n'
            '    void *h = zc_dlopen(argv[1], 2);\n'
            '    if (!h) { fprintf(stderr, "zc_dlopen: %s\\n", zc_dlerror_msg()); return 1; }\n'
            '    int (*fn)(int) = (int(*)(int))zc_dlsym(h, "top_run");\n'
            '    if (!fn) { fprintf(stderr, "dlsym top_run fail\\n"); return 2; }\n'
            '    int r = fn(5);\n'
            '    zc_dlclose(h);\n'
            '    printf("S4D-PASS %d\\n", r);\n'
            '    return (r == 106) ? 0 : 3;\n'
            '}\n'
        )
        s4d_herm_dl_c = td_path / "s4d_herm_dl.c"
        s4d_herm_dl_c.write_text(
            '#include <stdio.h>\n#include "zero_rt/dlfcn/dynlink.h"\n'
            'int main(int argc, char **argv) {\n'
            '    void *h = zc_dlopen(argv[1], 2);\n'
            '    if (!h) { fprintf(stderr, "zc_dlopen: %s\\n", zc_dlerror_msg()); return 1; }\n'
            '    int (*fn)(int) = (int(*)(int))zc_dlsym(h, "dep_mul");\n'
            '    void *hid = zc_dlsym(h, "dep_hid");\n'
            '    int *ctor = (int *)zc_dlsym(h, "dep_ctor_ok");\n'
            '    if (!fn || hid != NULL || !ctor || *ctor != 1) return 2;\n'
            '    int r = fn(5);\n'
            '    zc_dlclose(h);\n'
            '    printf("S4D-HERM-PASS %d\\n", r);\n'
            '    return (r == 57) ? 0 : 3;\n'
            '}\n'
        )
        s4d_targets = [
            ("aarch64", a64_musl, a64_qemu, "AArch64",
             "R_AARCH64_GLOB_DAT", "R_AARCH64_RELATIVE", "R_AARCH64_JUMP_SLOT", "R_AARCH64_ABS64"),
            ("riscv64", rv_musl, rv_qemu, "RISC-V",
             "R_RISCV_64", "R_RISCV_RELATIVE", "R_RISCV_JUMP_SLOT", "R_RISCV_64"),
        ]
        for tgt, musl_cc, qemu_bin, mach_tok, r_glob, r_rel, r_jmp, r_abs in s4d_targets:
            tgt_dir = td_path / f"s4d_{tgt}"
            tgt_dir.mkdir(exist_ok=True)
            dl_runner = tgt_dir / "s4d_runner"
            herm_runner = tgt_dir / "s4d_herm_runner"
            have_qemu = bool(musl_cc and qemu_bin)
            if have_qemu:
                r_r1 = run([musl_cc, "-static", "-O2", f"-I{REPO}",
                            str(s4d_dl_c), str(DYNLINK_C), "-o", str(dl_runner)])
                r_r2 = run([musl_cc, "-static", "-O2", f"-I{REPO}",
                            str(s4d_herm_dl_c), str(DYNLINK_C), "-o", str(herm_runner)])
                have_qemu = (r_r1.returncode == 0 and r_r2.returncode == 0)

            for opt in (0, 2):
                oflag = f"-O{opt}"
                dep_so = tgt_dir / f"libdep_{tgt}_O{opt}.so"
                dep_so1 = tgt_dir / f"libdep_{tgt}_O{opt}.so.1"
                top_so = tgt_dir / f"libtop_{tgt}_O{opt}.so"
                r_d1 = run([zerocc, "--target", tgt, "-shared", "--zerocc-link",
                            f"-Wl,-soname,libdep_{tgt}_O{opt}.so.1", oflag,
                            str(s4d_dep_c), "-o", str(dep_so)])
                if r_d1.returncode == 0 and not dep_so1.exists():
                    dep_so1.symlink_to(dep_so.name)
                r_d2 = run([zerocc, "--target", tgt, "-shared", "--zerocc-link",
                            f"-Wl,-soname,libtop_{tgt}_O{opt}.so.1", oflag,
                            str(s4d_top_c), f"-L{tgt_dir}", f"-ldep_{tgt}_O{opt}",
                            "-o", str(top_so)]) if r_d1.returncode == 0 else None
                if r_d1.returncode != 0 or not r_d2 or r_d2.returncode != 0:
                    record(f"own-linker-{tgt}-et-dyn {oflag}", False,
                           f"dep={r_d1.stderr!r} top={r_d2.stderr if r_d2 else None!r}")
                    continue
                ok_elf, msg_elf = check_elf_dyn_no_textrel(top_so)
                rd_h = run(["readelf", "-W", "-h", str(top_so)]).stdout
                rd_l = run(["readelf", "-W", "-l", str(top_so)]).stdout
                rd_d = run(["readelf", "-W", "-d", str(top_so)]).stdout
                rd_r = run(["readelf", "-W", "-r", str(top_so)]).stdout
                errs = []
                if not ok_elf:
                    errs.append(msg_elf)
                if mach_tok not in rd_h:
                    errs.append(f"missing {mach_tok} in e_machine")
                if tgt == "riscv64" and "double-float ABI" not in rd_h:
                    errs.append("missing EF_RISCV_FLOAT_ABI_DOUBLE in e_flags")
                if "RWE" in rd_l:
                    errs.append("PT_LOAD must be W^X (found RWE)")
                for tok in ("GNU_HASH", "BIND_NOW", "PLTGOT", "JMPREL", "INIT_ARRAY",
                            f"libtop_{tgt}_O{opt}.so.1", f"libdep_{tgt}_O{opt}.so.1", "NEEDED"):
                    if tok not in rd_d:
                        errs.append(f"missing {tok} in .dynamic")
                for tok in (r_glob, r_rel, r_jmp, r_abs):
                    if tok not in rd_r:
                        errs.append(f"missing {tok} in relocs")
                if have_qemu and not errs:
                    env_q = dict(os.environ)
                    env_q["LD_LIBRARY_PATH"] = str(tgt_dir)
                    r_q = subprocess.run([qemu_bin, str(dl_runner), str(top_so)],
                                         env=env_q, capture_output=True, text=True, timeout=30)
                    if r_q.returncode != 0 or "S4D-PASS 106" not in r_q.stdout:
                        errs.append(f"qemu={(r_q.returncode, r_q.stdout, r_q.stderr)}")
                record(f"own-linker-{tgt}-et-dyn {oflag}", not errs, "; ".join(errs))

            # Hermetic empty-PATH -shared build for cross-ISA target
            herm_so = tgt_dir / f"libherm_{tgt}.so"
            env_empty = {"PATH": "", "HOME": os.environ.get("HOME", "/tmp")}
            r_hm = subprocess.run([zerocc, "--target", tgt, "-shared", "-O2",
                                   str(s4d_dep_c), "-o", str(herm_so)],
                                  env=env_empty, capture_output=True, text=True, timeout=30)
            if r_hm.returncode != 0:
                record(f"hermetic-empty-path-{tgt}-shared", False, r_hm.stdout + r_hm.stderr)
            else:
                ok_elf, msg_elf = check_elf_dyn_no_textrel(herm_so)
                errs = [] if ok_elf else [msg_elf]
                if have_qemu and not errs:
                    r_q = run([qemu_bin, str(herm_runner), str(herm_so)])
                    if r_q.returncode != 0 or "S4D-HERM-PASS 57" not in r_q.stdout:
                        errs.append(f"qemu={(r_q.returncode, r_q.stdout, r_q.stderr)}")
                record(f"hermetic-empty-path-{tgt}-shared", not errs, "; ".join(errs))

        # Machine-mismatch rejection in own-linker ET_DYN
        if (td_path / "own_link_shared_cli").exists():
            mm_x86 = td_path / "mm_x86.o"
            mm_a64 = td_path / "mm_a64.o"
            r_m1 = run([zerocc, "-c", "-fPIC", "-O2", str(s4d_dep_c), "-o", str(mm_x86)])
            r_m2 = run([zerocc, "--target", "aarch64", "-c", "-fPIC", "-O2", str(s4d_dep_c), "-o", str(mm_a64)])
            r_mm = run([str(td_path / "own_link_shared_cli"), str(mm_x86), str(mm_a64),
                        "-o", str(td_path / "mm_bad.so")]) if (r_m1.returncode == 0 and r_m2.returncode == 0) else None
            record("own-linker-et-dyn-rejects-machine-mismatch",
                   bool(r_mm and r_mm.returncode != 0 and "does not match" in r_mm.stderr),
                   f"rc={r_mm.returncode if r_mm else None} err={r_mm.stderr if r_mm else None!r}")

    total = passed + failed
    print(f"\npic_stage1_diff: {passed}/{total} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
