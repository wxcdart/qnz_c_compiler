#!/usr/bin/env python3
"""AVX-512 execution under Intel SDE (Sprint 344).

Runs every test/jit/avx512_*.c, built by zerocc with real -mavx512* flags
(so the EVEX emitters are used, not the C fallback), inside Intel SDE with a
chosen CPU model. SDE enforces the model's feature set, so an instruction the
model does not have faults instead of passing on a bigger host. The result is
diffed (stdout + rc) against the same source built by gcc and run under the
same SDE model.

Profiles (SDE has no AMD model; Zen 4 = Ice Lake features + AVX512-BF16, no FP16):
  icl   -icl   F BW DQ CD VL VNNI VPOPCNTDQ VBMI VBMI2 BITALG
  zen4  -icl   same as icl plus BF16 (SDE cannot add it, so BF16 tests are skipped)
  spr   -spr   icl plus BF16 and FP16
Tests whose source mentions avx512bf16 or avx512fp16 are skipped on profiles
that lack the feature.

SDE: --sde PATH, else $SDE, else tools/ cache dir $SDE_HOME or ~/.cache/sde,
else build/sde. Missing SDE exits 0 (skipped) unless --require.
Download (38 MB, free): https://downloadmirror.intel.com/924984/sde-external-10.13.1-2026-07-28-lin.tar.xz
SDE needs ptrace: on Yama hosts run `sudo sysctl kernel.yama.ptrace_scope=0`.

Usage: python3 tools/verify/avx512_sde.py [--profile icl|zen4|spr|all] [--level N] [--only SUBSTR] [--require]
"""
import argparse, glob, os, subprocess, sys, tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
ZEROC = Path(os.environ.get("ZC_BIN", REPO / "build" / "bin" / "zerocc"))
BASE = ["-mavx512f", "-mavx512bw", "-mavx512dq", "-mavx512cd", "-mavx512vl",
        "-mavx512vnni", "-mavx512vpopcntdq", "-mavx512vbmi", "-mavx512vbmi2", "-mavx512bitalg"]
PROFILES = {
    "icl":  dict(chip="-icl", flags=BASE, has=set()),
    "zen4": dict(chip="-icl", flags=BASE, has=set()),
    "spr":  dict(chip="-spr", flags=BASE + ["-mavx512bf16", "-mavx512fp16"], has={"avx512bf16", "avx512fp16"}),
}

def find_sde(arg):
    cands = [arg, os.environ.get("SDE")]
    for d in (os.environ.get("SDE_HOME"), str(Path.home() / ".cache" / "sde"), str(REPO / "build" / "sde")):
        if d:
            cands += sorted(glob.glob(os.path.join(d, "*", "sde64")) + glob.glob(os.path.join(d, "sde64")))
    for c in cands:
        if c and os.access(c, os.X_OK):
            return c
    return None

def run(cmd, timeout=180):
    try:
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
        return r.returncode, r.stdout
    except subprocess.TimeoutExpired:
        return 124, "timeout"

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sde")
    ap.add_argument("--profile", default="all", choices=["icl", "zen4", "spr", "all"])
    ap.add_argument("--level", type=int, default=2, choices=[0, 1, 2, 3])
    ap.add_argument("--only", default="")
    ap.add_argument("--require", action="store_true")
    ap.add_argument("--gcc", default=os.environ.get("FUZZ_GCC", "gcc"))
    a = ap.parse_args()
    sde = find_sde(a.sde)
    if not sde:
        print("avx512_sde: SDE not found, skipped" + (" (required)" if a.require else ""))
        return 1 if a.require else 0
    tests = sorted(p for p in (REPO / "test" / "jit").glob("avx512_*.c") if a.only in p.name)
    names = ["icl", "zen4", "spr"] if a.profile == "all" else [a.profile]
    tmp = tempfile.mkdtemp(prefix="avx512sde")
    bad = ran = skipped = 0
    for pn in names:
        P = PROFILES[pn]
        for t in tests:
            # IFMA is exercised by the dedicated hardware/encoding gate;
            # the pinned SDE profiles here do not opt into this fixture.
            if t.name == "avx512_ifma52_test.c":
                skipped += 1; continue
            src = t.read_text(errors="ignore")
            need = {f for f in ("avx512bf16", "avx512fp16") if f in src}
            if need - P["has"]:
                skipped += 1; continue
            z, g = tmp + "/z", tmp + "/g"
            rc, out = run([str(ZEROC), "-O%d" % a.level, *P["flags"], "-o", z, str(t)])
            if rc:
                print("ZCFAIL %s %s: %s" % (pn, t.name, out[:150].replace("\n", " "))); bad += 1; continue
            rc, out = run([a.gcc, "-O2", *P["flags"], "-w", "-o", g, str(t), "-lm"])
            if rc:
                skipped += 1; continue
            r1 = run([sde, P["chip"], "--", z]); r2 = run([sde, P["chip"], "--", g])
            ran += 1
            if r1 != r2:
                print("DIFF %s %s -O%d zerocc rc=%d gcc rc=%d" % (pn, t.name, a.level, r1[0], r2[0])); bad += 1
    print("avx512_sde: ran=%d skipped=%d bad=%d level=-O%d profiles=%s" % (ran, skipped, bad, a.level, ",".join(names)))
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
