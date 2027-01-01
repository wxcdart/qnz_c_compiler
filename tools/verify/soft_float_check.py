#!/usr/bin/env python3
"""Joint 15 slice 15b: no FP instruction in any output accepted for an
FPU-less request. Compiles the test corpus and scans objects and assembly."""
import glob, os, re, shutil, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ZEROCC = os.path.join(ROOT, "build/bin/zerocc")
ARM_DUMP = [os.environ.get("ARM_OBJDUMP", "arm-linux-gnueabihf-objdump"), "-d"]
RV_DUMP = [os.environ.get("RV_OBJDUMP", "riscv64-linux-gnu-objdump"), "-d"]
CONFIGS = {
    "rv32imac": (["--target", "riscv32", "-march=rv32imac", "-mabi=ilp32"], RV_DUMP),
    "rv64imac": (["--target", "riscv64", "-march=rv64imac", "-mabi=lp64"], RV_DUMP),
    "cortex-m3": (["--target", "aarch32", "-mthumb", "-mcpu=cortex-m3"],
                  ARM_DUMP + ["-M", "force-thumb"]),
    "arm-soft": (["--target", "aarch32", "-mfloat-abi=soft"], ARM_DUMP),
}
MODES = (("-O0", "-c"), ("-O3", "-c"), ("-O2", "-S"))


def fp_lines(text, arm, is_asm):
    bad = []
    for line in text.splitlines():
        if is_asm:
            m = re.match(r"\s+([a-z][\w.]*)", line)
        else:
            m = re.match(r"\s*[0-9a-f]+:\t[0-9a-f ]+\t([a-z][\w.]*)", line)
        if not m:
            continue
        op = m.group(1)
        if (arm and op.startswith(("v", "f"))) or \
           (not arm and op.startswith(("f", "c.f")) and not op.startswith("fence")):
            bad.append(line.strip())
    return bad


def check(job, tmp):
    src, name, mode = job
    flags, dump = CONFIGS[name]
    out = os.path.join(tmp, "%x" % abs(hash(job)))
    try:
        r = subprocess.run([ZEROCC, *flags, *mode, src, "-o", out],
                           capture_output=True, timeout=30, cwd=ROOT)
    except subprocess.TimeoutExpired:
        return job, "timeout", []
    if r.returncode:
        refused = b"rules out an FPU" in r.stderr or b"soft float " in r.stderr
        return job, "fpu" if refused else "error", []
    if mode[1] == "-S":
        text = open(out, errors="replace").read()
    else:
        text = subprocess.run(dump + [out], capture_output=True).stdout.decode("utf-8", "replace")
    os.unlink(out)
    bad = fp_lines(text, not name.startswith("rv"), mode[1] == "-S")
    return job, "bad" if bad else "clean", bad[:4]


def main():
    for tool in (ARM_DUMP[0], RV_DUMP[0]):
        if not shutil.which(tool):
            print("soft_float_check: SKIP (%s not found)" % tool)
            return 0
    os.chdir(ROOT)
    files = sorted(glob.glob("test/**/*.c", recursive=True))
    jobs = [(f, n, m) for f in files for n in CONFIGS for m in MODES]
    counts, failures = {}, []
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(os.cpu_count() or 2) as ex:
        for job, kind, bad in ex.map(lambda j: check(j, tmp), jobs):
            counts[kind] = counts.get(kind, 0) + 1
            if bad:
                failures.append((job, bad))
    for (src, name, mode), bad in failures[:40]:
        print("FP %s %s %s: %s" % (name, " ".join(mode), src, " | ".join(bad)))
    print("soft_float_check: %d outputs clean, %d with FP instructions, %d refused for FP, "
          "%d other compile errors, %d timeouts" % tuple(
              counts.get(k, 0) for k in ("clean", "bad", "fpu", "error", "timeout")))
    return 1 if failures or not counts.get("clean") else 0


if __name__ == "__main__":
    sys.exit(main())
