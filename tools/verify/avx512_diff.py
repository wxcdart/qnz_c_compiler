#!/usr/bin/env python3
"""AVX-512 Encoding & Execution Differential Gate (Sprint 277).

QEMU user-mode (TCG) cannot execute AVX-512, and many dev hosts lack it, so
this gate does NOT depend on running EVEX code.  It proves the two emitters
agree and that the bytes are valid x86, with independent tools as oracles:

  1. raw  : `zerocc -c` (in-process EVEX byte emitter)  -> `objdump -d`
  2. text : `zerocc -S` (AT&T text) -> `gcc-15 -c` (GNU as) -> `objdump -d`
  3. Every EVEX-bearing line (zmm / ymm16-31 / xmm16-31 / %k0-7 / {%kN} /
     {1toN} / {sae}) disassembled from the raw object must match the
     disassembly of the GNU-as object, in order, at -O0..-O3.
  4. The raw disassembly must contain no `(bad)` decode.
  5. Coverage: the union of mnemonics must include every mnemonic listed in
     REQUIRED_MNEMONICS (guards against silently lowering to the fallback).
  6. If the host really has AVX-512 (/proc/cpuinfo avx512f) the executable
     is also run and diffed (stdout + rc) against a gcc-15 -O2 reference;
     otherwise execution is reported as skipped. Tests whose source needs
     AVX512-FP16 (pragma target lists avx512fp16) also skip execution on
     hosts without that flag: the zerocc build has __ZEROCC__ defined, so
     the tests' runtime cpu-supports guard is compiled out and the binary
     would SIGILL, while the gcc reference skips and exits 0.

Usage:
    python3 tools/verify/avx512_diff.py
    python3 tools/verify/avx512_diff.py --levels 0 2 --only mask
    python3 tools/verify/avx512_diff.py --list
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
import argparse
import re
import shutil
import subprocess
import tempfile

REPO = find_repo_root()
ZEROC = REPO / "build" / "bin" / "zerocc"
TEST_DIR = REPO / "test" / "jit"
TEST_GLOB = "avx512_*.c"
FLAGS = ["-mavx512f", "-mavx512bw", "-mavx512dq", "-mavx512vl", "-mavx512cd", "-mavx512vnni", "-mavx512vpopcntdq", "-mavx512vbmi", "-mavx512vbmi2", "-mavx512bf16", "-mavx512fp16"]
GCC_FLAGS = ["-mavx512f", "-mavx512bw", "-mavx512dq", "-mavx512vl", "-mavx512cd", "-mavx512vnni", "-mavx512vpopcntdq", "-mavx512vbmi", "-mavx512vbmi2", "-mavx512bf16", "-mavx512fp16"]
LEVELS = [0, 1, 2, 3]

EVEX_RE = re.compile(
    r"zmm|[xy]mm(1[6-9]|2[0-9]|3[01])|%k[0-7]|\{1to\d+\}|\{r[nduz]-sae\}|\{sae\}")

# Mnemonics that MUST appear (across the whole corpus) in the raw disassembly.
REQUIRED_MNEMONICS = {
    "vaddps", "vsubps", "vmulps", "vdivps", "vaddpd", "vmovups",
    "vpaddd", "kmovw", "kandw", "korw",
    "vpminsd", "vpmaxsd", "vpminud", "vpmaxud", "vpermd", "vpermps",
    "vminps", "vmaxps", "vminpd", "vmaxpd",
    "vpminsq", "vpmaxsq", "vpminuq", "vpmaxuq",
    "vpconflictd", "vpconflictq",
    "vpexpandd", "vpexpandq",
    "vpcompressd", "vpcompressq",
    "vgatherdps", "vscatterdps",
    "vpgatherdd", "vpscatterdd",
    "vgatherqpd", "vscatterqpd",
    "vpgatherqq", "vpscatterqq",
    "vbroadcastss", "vbroadcastsd",
    "vpsllvd", "vpsrlvd", "vpsravd", "vpsllvq", "vpsrlvq", "vpsravq",
    "vpdpbusd", "vpdpbusds", "vpdpwssd", "vpdpwssds", "vpopcntd", "vpopcntq",
    "vpermb", "vpmultishiftqb", "vpexpandb", "vpexpandw", "vpcompressb", "vpcompressw", "vpermi2b", "vpermt2b", "vdpbf16ps", "vcvtne2ps2bf16", "vcvtneps2bf16", "vaddph", "vsubph", "vmulph", "vdivph", "vminph", "vmaxph", "vsqrtph", "vfmadd231ph",
    "vcvtdq2ps", "vcvtps2dq", "vcvttps2dq", "vsqrtps", "vsqrtpd", "vpabsd", "vpabsq",
    "vpaddb", "vpsubb", "vpaddw", "vpsubw", "vpmullw",
    "vpminsb", "vpmaxsb", "vpminub", "vpmaxub",
    "vpminsw", "vpmaxsw", "vpminuw", "vpmaxuw", "vpabsb", "vpabsw",
}


def have_avx512_hw():
    try:
        return " avx512f" in Path("/proc/cpuinfo").read_text()
    except OSError:
        return False


def have_avx512_fp16():
    try:
        flags = Path("/proc/cpuinfo").read_text()
    except OSError:
        return False
    # Kernel spells the flag avx512_fp16; accept the pragma spelling too.
    return " avx512_fp16" in flags or " avx512fp16" in flags


def have_avx512_bf16():
    try:
        flags = Path("/proc/cpuinfo").read_text()
    except OSError:
        return False
    return " avx512_bf16" in flags or " avx512bf16" in flags


def have_avx512_ifma():
    try:
        return "avx512ifma" in Path("/proc/cpuinfo").read_text().split()
    except OSError:
        return False


def host_cpu_summary():
    """One line naming the host CPU model and its avx512 flags, so a hardware-exec failure on CI says which runner CPU it hit."""
    try:
        text = Path("/proc/cpuinfo").read_text()
    except OSError:
        return "host CPU: /proc/cpuinfo unreadable"
    model, flags = "unknown", []
    for line in text.splitlines():
        key, _, val = line.partition(":")
        key, val = key.strip(), val.strip()
        if key == "model name" and model == "unknown":
            model = val
        elif key == "flags" and not flags:
            flags = sorted(f for f in val.split() if f.startswith("avx512"))
    return f"host CPU: {model} | avx512 flags: {' '.join(flags) if flags else 'none'}"


def run(cmd, timeout=120):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return subprocess.CompletedProcess(cmd, 124, "", "timeout")


def disasm_evex(obj):
    """Return (evex_lines, bad_count, mnemonics) from objdump -d."""
    r = run(["objdump", "-d", "--no-show-raw-insn", str(obj)])
    lines, bad, mn = [], 0, set()
    for ln in r.stdout.splitlines():
        if "(bad)" in ln:
            bad += 1
        m = re.match(r"^\s*[0-9a-f]+:\s*(.*)$", ln)
        if not m:
            continue
        ins = re.sub(r"\s+", " ", m.group(1).split("#")[0]).strip()
        if EVEX_RE.search(ins) or ins.startswith("k"):
            lines.append(ins)
            mn.add(ins.split(" ")[0])
    return lines, bad, mn


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--levels", type=int, nargs="*", default=LEVELS)
    ap.add_argument("--only", default="")
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()

    tests = sorted(p for p in TEST_DIR.glob(TEST_GLOB) if a.only in p.name)
    if a.list:
        for t in tests:
            print(t.name)
        return 0
    miss = [x for x in (str(ZEROC), shutil.which("gcc-15"), shutil.which("objdump")) if not x or not Path(x).exists()]
    if miss:
        print("avx512_diff: missing tools:", miss, file=sys.stderr)
        return 2

    print(host_cpu_summary())
    hw = have_avx512_hw()
    fp16 = have_avx512_fp16()
    bf16 = have_avx512_bf16()
    ifma = have_avx512_ifma()
    fp16_tests = {t.name for t in tests
                  if "avx512fp16" in t.read_text(encoding="utf-8", errors="ignore")}
    bf16_tests = {t.name for t in tests
                  if "avx512bf16" in t.read_text(encoding="utf-8", errors="ignore")}
    ifma_tests = {t.name for t in tests if t.name == "avx512_ifma52_test.c"}
    fails, total, all_mn = 0, 0, set()
    print(f"AVX-512 gate: {len(tests)} tests x {len(a.levels)} levels | "
          f"hardware exec: {'yes' if hw else 'skipped (no AVX-512 host; TCG lacks it)'}")
    if hw and not fp16 and fp16_tests:
        print(f"  note: host lacks AVX512-FP16; hardware exec skipped for "
              f"{sorted(fp16_tests)} (encoding checks still run)")
    if hw and not bf16 and bf16_tests:
        print(f"  note: host lacks AVX512-BF16; hardware exec skipped for "
              f"{sorted(bf16_tests)} (encoding checks still run)")
    if hw and not ifma and ifma_tests:
        print("  note: host lacks AVX512-IFMA; IFMA execution skipped (encoding checks still run)")
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        for t in tests:
            fixture_flags = ["-mavx512ifma"] if t.name in ifma_tests else []
            for lv in a.levels:
                total += 1
                tag = f"{t.name} -O{lv}"
                raw, s, txt = td / "raw.o", td / "t.s", td / "txt.o"
                r1 = run([str(ZEROC), f"-O{lv}", *FLAGS, *fixture_flags, "-c", str(t), "-o", str(raw)])
                r2 = run([str(ZEROC), f"-O{lv}", *FLAGS, *fixture_flags, "-S", str(t), "-o", str(s)])
                if r1.returncode or r2.returncode:
                    print(f"  FAIL {tag}: zerocc rc raw={r1.returncode} text={r2.returncode} "
                          f"{(r1.stderr or r2.stderr)[:160]}")
                    fails += 1
                    continue
                r3 = run(["gcc-15", "-c", str(s), "-o", str(txt)])
                if r3.returncode:
                    print(f"  FAIL {tag}: GNU as rejected -S output: {r3.stderr[:200]}")
                    fails += 1
                    continue
                la, bad, mn = disasm_evex(raw)
                lb, _, _ = disasm_evex(txt)
                all_mn |= mn
                if bad:
                    print(f"  FAIL {tag}: {bad} (bad) decode(s) in raw object")
                    fails += 1
                    continue
                if la != lb:
                    d = next((i for i, (x, y) in enumerate(zip(la, lb)) if x != y), min(len(la), len(lb)))
                    print(f"  FAIL {tag}: raw/text EVEX mismatch at #{d} "
                          f"(raw={la[d] if d < len(la) else '<end>'!r} "
                          f"text={lb[d] if d < len(lb) else '<end>'!r}; {len(la)} vs {len(lb)} lines)")
                    fails += 1
                    continue
                if t.name in ifma_tests and "vpmadd52luq" not in mn:
                    print(f"  FAIL {tag}: vpmadd52luq did not reach the emitted object")
                    fails += 1
                    continue
                if (hw and (fp16 or t.name not in fp16_tests) and (bf16 or t.name not in bf16_tests)
                        and (ifma or t.name not in ifma_tests)):
                    exe, ref = td / "z.exe", td / "g.exe"
                    # zerocc's own link step emits a PE32+ image on Linux, which
                    # cannot run natively: link the ELF object with the host gcc.
                    lk = run(["gcc-15", "-static", str(raw), "-o", str(exe), "-lm"])
                    if lk.returncode:
                        print(f"  FAIL {tag}: host link failed: {lk.stderr[:200]}")
                        fails += 1
                        continue
                    # The reference is built only with the ISA extensions the host
                    # has. With -mavx512fp16 on a host without it (AMD Zen 4 has
                    # AVX512-BF16 but no FP16), GCC may use FP16 instructions even
                    # in a BF16-only test, and the reference dies with SIGILL
                    # (rc -4) while the zerocc binary runs fine.
                    ref_flags = [f for f in GCC_FLAGS
                                 if (fp16 or f != "-mavx512fp16") and (bf16 or f != "-mavx512bf16")]
                    rc_ref = run(["gcc-15", "-O2", *ref_flags, *fixture_flags, "-static", str(t), "-o", str(ref)])
                    if rc_ref.returncode:
                        print(f"  FAIL {tag}: gcc reference build failed: {rc_ref.stderr[:200]}")
                        fails += 1
                        continue
                    ra, rb = run([str(exe)]), run([str(ref)])
                    if t.name in ifma_tests and (rb.returncode, rb.stdout.strip()) != (0, "ifma52lo: 8 lanes ok"):
                        print(f"  FAIL {tag}: IFMA scalar oracle failed under GCC")
                        fails += 1
                        continue
                    if (ra.returncode, ra.stdout) != (rb.returncode, rb.stdout):
                        print(f"  FAIL {tag}: exec diff rc {ra.returncode} vs {rb.returncode}")
                        fails += 1
                        continue
                print(f"  ok   {tag} ({len(la)} EVEX insns)")
    required = {"vpmadd52luq"} if len(tests) == 1 and ifma_tests else REQUIRED_MNEMONICS
    missing = sorted(required - all_mn)
    if missing:
        print(f"  FAIL coverage: required mnemonics never emitted: {missing}")
        fails += 1
    print(f"AVX-512 gate: {total - fails if not missing else total - fails}/{total} runs ok, "
          f"{len(all_mn)} distinct EVEX/mask mnemonics, {fails} FAIL")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
