#!/usr/bin/env python3
"""Sprint 995: Joint 1 ILP32 differential placement matrix gate.

Split-TU GCC differential for AArch32 and RISC-V32 argument/return
placement: main TU + provider TU, each compiled by GCC or ZeroCC
(raw AOT and text AOT), linked static, run under QEMU, stdout diffed
against the ratcheted expect lines in ilp32_matrix.c. Combinations:
gg (control), zg, gz, zz per mode. Rows cover scalar, 64-bit pair
boundary, float/double, HFA, vector, struct/sret, union, _Complex,
variadic tail, indirect call, stack-overflow tail at O0-O3.

__int128 rows are deliberately absent: GCC rejects __int128 on ILP32,
so those use expected-value oracles (test/isa_qemu/167, 168).

Missing cross tools are explicit SKIPs; --strict makes them fail.
Usage: python3 tools/verify/ilp32_matrix.py [--strict] [--levels 0 2]
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
import argparse
import os
import re
import shutil
import subprocess
import tempfile

ROOT = find_repo_root()
BIN = os.path.join(ROOT, "build", "bin", "zerocc")
SRC = os.path.join(ROOT, "test", "abi_interop")

ISAS = {
    "aarch32": dict(
        cc=os.environ.get("A32_CC", "arm-linux-gnueabihf-gcc"),
        ccflags=["-march=armv7ve", "-mfpu=vfpv3-d16", "-mfloat-abi=hard"],
        qemu="qemu-arm-static",
    ),
    "riscv32": dict(
        cc=os.environ.get("RV32_CC", "riscv64-linux-gnu-gcc"),
        # ZeroCC riscv32 is ilp32d; GCC side must match (993). Musl crt
        # is soft-float, hence --no-warn-mismatch at link.
        ccflags=["-march=rv32gc", "-mabi=ilp32d"],
        qemu="qemu-riscv32-static",
    ),
}


# Known placement disagreements exposed by this matrix (Sprint 995),
# ratcheted by field: any OTHER field mismatch fails. These are Joint 2
# classification territory (claims 1012-1016); remove entries as they
# land -- a known field turning correct prints RATCHET-SHRINK.
KNOWN_WRONG = {
    ("aarch32", "zg"): {"vec8", "u8"},
    # a32 gz pair/pairret: callee pair placement wrong at O1+ (996)
    ("aarch32", "gz"): {"mix", "vec8", "u8", "pair", "pairret"},
    ("aarch32", "zz"): {"vec8"},
    ("riscv32", "zg"): {"hfa2", "hfad2", "vec8"},
    ("riscv32", "gz"): {"hfa2", "hfa4", "hfad2", "vec8"},
    ("riscv32", "zz"): {"vec8"},
}


def field_map(text):
    out = {}
    for tok in text.split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            out[k] = v
    return out


def expect_lines():
    text = open(os.path.join(SRC, "ilp32_matrix.c")).read()
    lines = re.findall(r"^\s*\*\s*expect:\s*(.*)$", text, re.M)
    return "\n".join(lines) + "\n"


def run(cmd, env=None, timeout=120):
    e = dict(os.environ)
    if env:
        e.update(env)
    p = subprocess.run(cmd, capture_output=True, text=True, env=e,
                       timeout=timeout)
    return p.returncode, p.stdout, p.stderr


def compile_tu(isa, cfg, src, obj, opt, mode, work):
    """mode: gcc | raw | text. Returns (ok, err)."""
    if mode == "gcc":
        rc, _, err = run([cfg["cc"], *cfg["ccflags"], f"-O{opt}", "-c",
                          src, "-o", obj])
        return rc == 0, err
    if mode == "raw":
        rc, _, err = run([BIN, "--target", isa, f"-O{opt}", "-c", src,
                          "-o", obj], env={"ZC_RAW_AOT": "1"})
        return rc == 0, err
    asm = obj + ".s"
    rc, _, err = run([BIN, "--target", isa, f"-O{opt}", "-S", src,
                      "-o", asm], env={"ZC_RAW_AOT": "0"})
    if rc != 0:
        return False, err
    rc, _, err = run([cfg["cc"], *cfg["ccflags"], "-c", asm, "-o", obj])
    return rc == 0, err


def link(isa, cfg, objs, exe):
    rt = os.path.join(ROOT, "build", "lib", f"zero_rt_{isa}.a")
    extra = [rt] if os.path.isfile(rt) else []
    if isa == "aarch32":
        rc, _, err = run([cfg["cc"], *cfg["ccflags"], "-static",
                          "-Wl,--allow-multiple-definition", *objs,
                          *extra, "-o", exe])
        return rc == 0, err
    musl = os.environ.get("ZC_RV32_MUSL") or os.path.join(
        ROOT, "third_party", "vendor", "musl-cross", "riscv32")
    if not os.path.isdir(musl):
        return False, f"rv32 musl prefix missing: {musl}"
    rc, _, err = run([cfg["cc"], *cfg["ccflags"], "-static", "-no-pie",
                      "-Wl,-m,elf32lriscv", "-Wl,--no-warn-mismatch", "-nostdlib",
                      os.path.join(musl, "lib", "Scrt1.o"),
                      os.path.join(musl, "lib", "crti.o"), *objs,
                      os.path.join(musl, "lib", "libc.a"), *extra,
                      os.path.join(musl, "lib", "libgcc.a"),
                      os.path.join(musl, "lib", "crtn.o"), "-o", exe])
    return rc == 0, err


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--strict", action="store_true")
    parser.add_argument("--levels", nargs="+", type=int,
                        default=[0, 1, 2, 3])
    args = parser.parse_args(argv)
    if not os.access(BIN, os.X_OK):
        print("FAIL required compiler: run `make build/bin/zerocc` first")
        return 2
    want = expect_lines()
    passed = failed = skipped = 0
    main_src = os.path.join(SRC, "ilp32_matrix.c")
    prov_src = os.path.join(SRC, "ilp32_matrix_gc.c")
    prov_zc = os.path.join(SRC, "ilp32_matrix_zc.c")
    for isa, cfg in ISAS.items():
        missing = [t for t in (cfg["cc"], cfg["qemu"])
                   if not shutil.which(t)]
        if missing:
            print(f"SKIP {isa}: not on PATH: {', '.join(missing)}")
            skipped += 1
            continue
        with tempfile.TemporaryDirectory(prefix=f"ilp32mx_{isa}_") as work:
            for opt in args.levels:
                objs = {}
                ok_all = True
                for tu, src in (("main", main_src), ("prov", prov_src),
                                ("provzc", prov_zc)):
                    for mode in ("gcc", "raw", "text"):
                        if tu == "prov" and mode != "gcc":
                            continue
                        if tu == "provzc" and mode == "gcc":
                            continue
                        obj = os.path.join(work, f"{tu}_{mode}_{opt}.o")
                        ok, err = compile_tu(isa, cfg, src, obj, opt,
                                             mode, work)
                        if not ok:
                            print(f"FAIL {isa} -O{opt} compile {tu}/{mode}: "
                                  f"{err.strip()[:300]}")
                            failed += 1
                            ok_all = False
                        objs[(tu, mode)] = obj
                if not ok_all:
                    continue
                combos = [("gg", "gcc", "gcc"), ("zg-raw", "raw", "gcc"),
                          ("gz-raw", "gcc", "raw"), ("zz-raw", "raw", "raw"),
                          ("zg-text", "text", "gcc"),
                          ("gz-text", "gcc", "text"),
                          ("zz-text", "text", "text")]
                for name, mmode, pmode in combos:
                    prov = objs[("prov", "gcc")] if pmode == "gcc" \
                        else objs[("provzc", pmode)]
                    exe = os.path.join(work, f"mx_{name}_{opt}")
                    ok, err = link(isa, cfg, [objs[("main", mmode)], prov],
                                   exe)
                    if not ok:
                        print(f"FAIL {isa} -O{opt} {name} link: "
                              f"{err.strip()[:300]}")
                        failed += 1
                        continue
                    rc, out, err = run([cfg["qemu"], exe], timeout=30)
                    direction = name.split("-")[0]
                    known = KNOWN_WRONG.get((isa, direction), set())
                    wf, gf = field_map(want), field_map(out)
                    wrong = {k for k in wf if gf.get(k) != wf[k]}
                    unexpected = wrong - known
                    if rc == 0 and not unexpected:
                        passed += 1
                        if wrong:
                            print(f"known {isa} -O{opt} {name}: "
                                  f"{sorted(wrong)} (Joint 2 ratchet)")
                        if known - wrong and direction != "gg":
                            print(f"RATCHET-SHRINK {isa} -O{opt} {name}: "
                                  f"{sorted(known - wrong)} now correct, "
                                  f"remove from KNOWN_WRONG")
                    else:
                        print(f"FAIL {isa} -O{opt} {name} rc={rc} "
                              f"unexpected={sorted(unexpected)}\n"
                              f"  want: {want!r}\n  got:  {out!r}")
                        failed += 1
    print(f"ilp32_matrix: {passed} passed, {failed} failed, "
          f"{skipped} skipped")
    if failed or (args.strict and skipped):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
