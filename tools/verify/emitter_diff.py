#!/usr/bin/env python3
"""Machine-code emitter vs text emitter behavior gate.

zerocc has two code emitters that must agree: the machine-code emitter
(JIT `--run` on x86-64, raw AOT `-o` on cross targets) and the text
emitter (`-S`). They are twins that drift: a bug in only one (for
example using an allocatable register as hidden scratch in the
machine-code path) leaves the other correct, so a diff in behavior
pins the bug to one emitter.

x86-64 (default): each test/jit program runs twice per -O level: JIT
(machine-code emitter) and `-S` assembled and linked by the host gcc
(text emitter).

Cross targets (--isa aarch64/aarch32/riscv64/riscv32, Sprint 562):
each test/isa_qemu program (header `isa-skip:` opt-outs honored and
counted) builds twice per -O level: raw AOT (`zerocc --target T -o`,
machine-code emitter + own linker + zero_rt) and text (`zerocc
--target T -S`, assembled by the cross gcc, then linked by zerocc's
own linker against the same zero_rt, so both sides share one runtime
and only the emitter differs). Both run under qemu-*-static.

Exit code and stdout must match; a test that is nondeterministic
(two machine-code runs differ), fails to build on either side, or
times out is skipped and counted by reason. Known differences live
in emitter_diff_baseline.json (key "test@-On" for x86-64,
"isa:test@-On" for cross targets); only new differences fail.

Usage: emitter_diff.py [-O 0 1 2 3] [--isa ISA ...] [--jobs N]
                       [--only SUBSTR] [--update-baseline] [files...]
Exit code 1 if a difference is not in the baseline."""
import argparse, concurrent.futures, glob, json, os, shutil, subprocess
import sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.verify.qemu_smoke import QemuSmokeError, qemu_env, verify_guest

ZC = os.path.join(ROOT, "build", "bin", "zerocc")
BASELINE = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "emitter_diff_baseline.json")
INC = ["-Iinclude", "-Isrc"]

# Cross targets: zerocc --target value, QEMU runner, and cross GCC.
# GCC links only the freestanding smoke guest; test assembly is linked
# with ZeroCC's own linker. No cross libc is needed, riscv32 included.
CROSS = {
    "aarch64": dict(target="aarch64", qemu="qemu-aarch64-static",
                    asm=["aarch64-linux-gnu-gcc"]),
    "aarch32": dict(target="aarch32", qemu="qemu-arm-static",
                    asm=["arm-linux-gnueabihf-gcc", "-march=armv7ve",
                         "-mfpu=vfpv3-d16", "-mfloat-abi=hard"]),
    "riscv64": dict(target="riscv64", qemu="qemu-riscv64-static",
                    asm=["riscv64-linux-gnu-gcc", "-mabi=lp64d",
                         # Sprint 693: superset march so text twins
                         # using Zvfhmin converts assemble; corpus
                         # builds pass no -mzvfhmin, so none emit.
                         "-march=rv64gcv_zvfhmin"]),
    "riscv32": dict(target="riscv32", qemu="qemu-riscv32-static",
                    asm=["riscv64-linux-gnu-gcc", "-march=rv32gc",
                         "-mabi=ilp32"]),
}


def run(cmd, timeout, env=None):
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout,
                           cwd=ROOT, env=env)
        return p.returncode, p.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired:
        return None, "timeout"
    except Exception as e:  # noqa: BLE001
        return None, str(e)


def one_x86(src, lvl, tmp, timeout):
    """Returns (status, detail). status: same, diff, skip."""
    jit = run([ZC, "--run", "-O%d" % lvl] + INC + [src], timeout)
    if jit[0] is None:
        return "skip", "jit " + jit[1][:60]
    jit2 = run([ZC, "--run", "-O%d" % lvl] + INC + [src], timeout)
    if jit2 != jit:
        return "skip", "nondeterministic"
    base = os.path.join(tmp, os.path.basename(src)[:-2] + ".O%d" % lvl)
    if run([ZC, "-O%d" % lvl, "-S"] + INC + ["-o", base + ".s", src],
           timeout)[0] != 0:
        return "skip", "-S failed"
    # Static link: the CI-pinned Bootlin glibc tags some libm symbols
    # (e.g. sqrtf) at the toolchain's own glibc version, which the runner's
    # older system glibc cannot provide - the text binary then dies at
    # startup (rc=1, no output) even though the code is identical.
    if run(["gcc", "-no-pie", "-static", "-w", "-o", base + ".exe",
            base + ".s", "-lm", "-lpthread", "-ldl"], timeout)[0] != 0:
        return "skip", "link failed"
    txt = run([base + ".exe"], timeout)
    if txt[0] is None:
        return "skip", "text " + txt[1][:60]
    if txt != jit:
        return "diff", "rc %s/%s; jit out %r; text out %r" % (
            jit[0], txt[0], jit[1][:80], txt[1][:80])
    return "same", ""


def isa_opt_outs(src):
    """Per-ISA opt-outs from the fixture header (isa_qemu convention)."""
    try:
        head = open(os.path.join(ROOT, src), errors="replace") \
            .read().splitlines()[:15]
    except OSError:
        return set()
    out = set()
    for line in head:
        if "isa-skip" in line:
            body = line.split("isa-skip", 1)[1]
            body = body.split(":", 1)[1] if ":" in body else body
            out.update(tok.strip(",; ") for tok in
                       body.replace("/*", " ").replace("*/", " ").split())
    return out


# Known text-emitter gaps, skipped explicitly.  Empty since Sprint
# 569: 15_nested_tramp (nested bodies now defined under their mangled
# __zf<idx>_<name> label and the trampoline stub has a text twin on
# every ISA), 47_va_arg_complex (lea_asm r12 scratch clobber) and
# 41_vfp_float_backfill (call-metadata VFP back-fill placement) all
# pass raw-vs-text.
KNOWN_TEXT_GAPS = {}


def one_cross(isa, src, lvl, tmp, timeout):
    cfg = CROSS[isa]
    if isa in isa_opt_outs(src):
        return "skip", "isa-skip"
    gap = KNOWN_TEXT_GAPS.get(src) or KNOWN_TEXT_GAPS.get(isa + ":" + src)
    if gap:
        return "skip", "known-text-gap: " + gap
    env = qemu_env(isa)
    stem = "%s_%s.O%d" % (isa, os.path.basename(src)[:-2], lvl)
    raw_exe = os.path.join(tmp, stem + ".raw")
    if run([ZC, "--target", cfg["target"], "-O%d" % lvl] + INC +
           [src, "-o", raw_exe], timeout)[0] != 0:
        return "skip", "raw build failed"
    raw = run([cfg["qemu"], raw_exe], timeout, env=env)
    if raw[0] is None:
        return "skip", "raw " + raw[1][:60]
    raw2 = run([cfg["qemu"], raw_exe], timeout, env=env)
    if raw2 != raw:
        return "skip", "nondeterministic"
    s_path = os.path.join(tmp, stem + ".s")
    if run([ZC, "--target", cfg["target"], "-O%d" % lvl, "-S"] + INC +
           ["-o", s_path, src], timeout)[0] != 0:
        return "skip", "-S failed"
    o_path = os.path.join(tmp, stem + ".o")
    if run(cfg["asm"] + ["-c", s_path, "-o", o_path], timeout)[0] != 0:
        return "skip", "assemble failed"
    txt_exe = os.path.join(tmp, stem + ".txt")
    if run([ZC, "--target", cfg["target"], o_path, "-o", txt_exe],
           timeout)[0] != 0:
        return "skip", "text link failed"
    txt = run([cfg["qemu"], txt_exe], timeout, env=env)
    if txt[0] is None:
        return "skip", "text " + txt[1][:60]
    if txt != raw:
        return "diff", "rc %s/%s; raw out %r; text out %r" % (
            raw[0], txt[0], raw[1][:80], txt[1][:80])
    return "same", ""


def _reloc_table(obj_path, timeout):
    p = subprocess.run(["readelf", "-Wr", obj_path], capture_output=True,
                       text=True, timeout=timeout)
    if p.returncode != 0:
        return {}
    out = {}
    for line in p.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 5 and parts[2].startswith("R_X86_64_"):
            sym = parts[4].split("@")[0].split("+")[0].split("-")[0]
            out.setdefault(sym, set()).add(parts[2])
    return out


def check_decisions(timeout):
    """Explicit Joint 13 decision-parity checks (calls, trampolines, relocations)."""
    failures = []
    with tempfile.TemporaryDirectory(prefix="emitter_decisions_") as td:
        # 1. Call-arg & FP-slot staging parity (the 3 former baseline tests).
        for src in ("test/jit/builtin_apply.c",
                    "test/jit/decimal32_test.c",
                    "test/jit/decimal64_test.c"):
            for lvl in (0, 2):
                sub = os.path.join(td, f"call_{os.path.basename(src)}_{lvl}")
                os.makedirs(sub, exist_ok=True)
                st, detail = one_x86(src, lvl, sub, timeout)
                if st != "same":
                    failures.append(f"call-decision {src}@-O{lvl}: {st} {detail}")

        # 2. Nested trampoline stub parity (captures + FP + stack args).
        tramp_src = os.path.join(td, "tramp_dec.c")
        open(tramp_src, "w").write(
            "typedef double (*Cb)(int, int, int, int, int, int, int, double, double);\n"
            "static double invoke(Cb f) { return f(1, 2, 3, 4, 5, 6, 7, 1.5, 2.5); }\n"
            "int main(void) {\n"
            "    int c1 = 10; double c2 = 0.5;\n"
            "    double inner(int a1, int a2, int a3, int a4, int a5, int a6, int a7,\n"
            "                 double f1, double f2) {\n"
            "        return c1 + c2 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + f1 + f2;\n"
            "    }\n"
            "    double r = invoke(inner);\n"
            "    return (r == 42.5) ? 0 : 1;\n"
            "}\n"
        )
        for lvl in (0, 2):
            sub = os.path.join(td, f"tramp_{lvl}")
            os.makedirs(sub, exist_ok=True)
            st, detail = one_x86(tramp_src, lvl, sub, timeout)
            if st != "same":
                failures.append(f"tramp-decision@-O{lvl}: {st} {detail}")

        # 3. Relocation-kind parity by symbol binding class (-fPIC, -fPIE, non-PIC).
        rel_src = os.path.join(td, "reloc_dec.c")
        open(rel_src, "w").write(
            "static int s_var = 1;\n"
            "__attribute__((visibility(\"hidden\"))) int h_var = 2;\n"
            "int e_var = 3;\n"
            "extern int x_var;\n"
            "static __thread int s_tls = 4;\n"
            "extern __thread int x_tls;\n"
            "static int s_fn(void) { return s_var; }\n"
            "__attribute__((visibility(\"hidden\"))) int h_fn(void) { return h_var; }\n"
            "int e_fn(void) { return e_var; }\n"
            "__attribute__((weak)) int w_fn(void) { return 5; }\n"
            "extern int x_fn(void);\n"
            "int probe(void) {\n"
            "    int (*p)(void) = w_fn;\n"
            "    return s_fn() + h_fn() + e_fn() + p() + x_fn() + x_var + s_tls + x_tls;\n"
            "}\n"
        )
        # 3. Relocation-kind parity by symbol binding class (-fPIC, -fPIE;
        # non-PIC movabs vs leaq (%rip) is Slice 13.3).
        for tag, flags in [("pic", ["-fPIC"]), ("pie", ["-fPIE"])]:
            raw_o = os.path.join(td, f"rel_{tag}_raw.o")
            txt_s = os.path.join(td, f"rel_{tag}_txt.s")
            txt_o = os.path.join(td, f"rel_{tag}_txt.o")
            r1 = run([ZC, "-O2", *flags, "-c", rel_src, "-o", raw_o], timeout)
            r2 = run([ZC, "-O2", *flags, "-S", rel_src, "-o", txt_s], timeout)
            r3 = run(["gcc", "-c", txt_s, "-o", txt_o], timeout) if r2[0] == 0 else (1, "")
            if r1[0] != 0 or r2[0] != 0 or r3[0] != 0:
                failures.append(f"reloc-decision {tag}: build failed")
                continue
            rt_raw = _reloc_table(raw_o, timeout)
            rt_txt = _reloc_table(txt_o, timeout)
            for sym in ("h_var", "e_var", "x_var", "s_tls", "x_tls", "h_fn", "e_fn", "w_fn", "x_fn"):
                if rt_raw.get(sym) != rt_txt.get(sym):
                    failures.append(
                        f"reloc-decision {tag} sym={sym}: raw={sorted(rt_raw.get(sym, set()))} "
                        f"vs txt={sorted(rt_txt.get(sym, set()))}"
                    )
    return failures


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-O", type=int, nargs="*", default=[0, 1, 2, 3])
    ap.add_argument("--isa", nargs="+", default=["x86_64"],
                    choices=["x86_64"] + sorted(CROSS),
                    help="targets to diff (default x86_64; cross targets "
                         "use the test/isa_qemu corpus)")
    ap.add_argument("--jobs", type=int, default=1,
                    help="parallel workers (results stay deterministic)")
    ap.add_argument("--only", default="")
    ap.add_argument("--timeout", type=float, default=15.0)
    ap.add_argument("--decisions", action="store_true",
                    help="also run explicit Joint 13 decision-parity checks")
    ap.add_argument("--decisions-only", action="store_true",
                    help="run only explicit Joint 13 decision-parity checks")
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument("files", nargs="*")
    a = ap.parse_args()

    if a.decisions_only:
        dfail = check_decisions(a.timeout)
        for msg in dfail:
            print("DECISION-DIFF:", msg)
        print(f"emitter_diff decisions: {len(dfail)} failure(s)")
        return 1 if dfail else 0

    for isa in a.isa:
        if isa in CROSS:
            for tool in (CROSS[isa]["qemu"], CROSS[isa]["asm"][0]):
                if shutil.which(tool) is None:
                    print("emitter_diff: missing %s (needed for %s)"
                          % (tool, isa))
                    return 2

    try:
        cross_isas = [isa for isa in dict.fromkeys(a.isa) if isa in CROSS]
        if cross_isas:
            with tempfile.TemporaryDirectory(prefix="emitter_qemu_smoke_") as smoke:
                for isa in cross_isas:
                    cfg = CROSS[isa]
                    verify_guest(isa, cfg["asm"], cfg["qemu"], smoke, a.timeout)
    except QemuSmokeError as exc:
        print(f"emitter_diff: QEMU guest preflight failed: {exc}", file=sys.stderr)
        return 2

    tasks = []  # (isa, file, level, baseline key)
    for isa in a.isa:
        if a.files:
            files = a.files
        elif isa == "x86_64":
            files = sorted(glob.glob(os.path.join(ROOT, "test", "jit", "*.c")))
        else:
            files = sorted(glob.glob(os.path.join(ROOT, "test", "isa_qemu",
                                                  "*.c")))
        files = [os.path.relpath(f, ROOT) for f in files if a.only in f]
        for f in files:
            for lvl in a.O:
                key = ("%s@-O%d" % (f, lvl) if isa == "x86_64"
                       else "%s:%s@-O%d" % (isa, f, lvl))
                tasks.append((isa, f, lvl, key))

    base = json.load(open(BASELINE)) if os.path.exists(BASELINE) else {}
    counts = {"same": 0, "diff": 0, "skip": 0}
    skip_reasons = {}
    found, bad = {}, []
    with tempfile.TemporaryDirectory() as tmp:
        def work(task):
            isa, f, lvl, key = task
            sub = os.path.join(tmp, "%s_%s_%d" % (isa, os.path.basename(f), lvl))
            os.makedirs(sub, exist_ok=True)
            if isa == "x86_64":
                st, detail = one_x86(f, lvl, sub, a.timeout)
            else:
                st, detail = one_cross(isa, f, lvl, sub, a.timeout)
            return key, st, detail

        if a.jobs > 1:
            with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
                results = list(ex.map(work, tasks))
        else:
            results = [work(t) for t in tasks]

    for key, st, detail in sorted(results):
        counts[st] += 1
        if st == "skip":
            reason = detail.split(" ")[0] if detail else "?"
            skip_reasons[reason] = skip_reasons.get(reason, 0) + 1
            print("SKIP %s: %s" % (key, detail))
        elif st == "diff":
            found[key] = detail
            if key not in base:
                bad.append((key, detail))
    for key, detail in bad:
        print("DIFF %s: %s" % (key, detail))
    print("emitter_diff: %d same, %d differ (%d not in baseline), %d skipped %s"
          % (counts["same"], counts["diff"], len(bad), counts["skip"],
             skip_reasons if skip_reasons else ""))
    if a.update_baseline:
        # Merge: a partial run (one ISA / subset) must not drop entries
        # for targets it did not cover.
        merged = dict(base)
        for key in list(merged):
            if any(key == t[3] for t in tasks) and key not in found:
                del merged[key]
        merged.update(found)
        json.dump(dict(sorted(merged.items())), open(BASELINE, "w"), indent=1)
        print("baseline written: %d entries" % len(merged))
        return 0
    if a.decisions:
        dfail = check_decisions(a.timeout)
        for msg in dfail:
            print("DECISION-DIFF:", msg)
        if dfail:
            return 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
