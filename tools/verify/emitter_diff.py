#!/usr/bin/env python3
"""Machine-code emitter vs text emitter behavior gate (x86-64).

zerocc has two code emitters that must agree: the machine-code emitter
(JIT `--run`, `-c`) and the text emitter (`-S`). They are twins that drift:
a bug in only one (for example using an allocatable register as hidden
scratch in the machine-code path) leaves the other correct, so a diff in
behavior pins the bug to one emitter.

For each test the program runs twice per -O level: JIT (machine-code
emitter) and `-S` assembled and linked by the host gcc (text emitter).
Exit code and stdout must match; a test that is nondeterministic
(two JIT runs differ), fails to build on either side, or times out is
skipped and counted. Known differences live in emitter_diff_baseline.json
(key "test@-On"); only new differences fail the gate.

Usage: emitter_diff.py [-O 0 1 2 3] [--only SUBSTR] [--update-baseline] [files...]
Exit code 1 if a difference is not in the baseline."""
import argparse, glob, json, os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ZC = os.path.join(ROOT, "build", "bin", "zerocc")
BASELINE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "emitter_diff_baseline.json")
INC = ["-Iinclude", "-Isrc"]

def run(cmd, timeout):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, cwd=ROOT)
        return p.returncode, p.stdout
    except subprocess.TimeoutExpired:
        return None, "timeout"
    except Exception as e:  # noqa: BLE001
        return None, str(e)

def one(src, lvl, tmp, timeout):
    """Returns (status, detail). status: same, diff, skip."""
    jit = run([ZC, "--run", "-O%d" % lvl] + INC + [src], timeout)
    if jit[0] is None:
        return "skip", "jit " + jit[1][:60]
    jit2 = run([ZC, "--run", "-O%d" % lvl] + INC + [src], timeout)
    if jit2 != jit:
        return "skip", "nondeterministic"
    base = os.path.join(tmp, os.path.basename(src)[:-2] + ".O%d" % lvl)
    if run([ZC, "-O%d" % lvl, "-S"] + INC + ["-o", base + ".s", src], timeout)[0] != 0:
        return "skip", "-S failed"
    # Static link: the CI-pinned Bootlin glibc tags some libm symbols
    # (e.g. sqrtf) at the toolchain's own glibc version, which the runner's
    # older system glibc cannot provide - the text binary then dies at
    # startup (rc=1, no output) even though the code is identical.

    if run(["gcc", "-no-pie", "-static", "-w", "-o", base + ".exe", base + ".s", "-lm", "-lpthread", "-ldl"], timeout)[0] != 0:
        return "skip", "link failed"
    txt = run([base + ".exe"], timeout)
    if txt[0] is None:
        return "skip", "text " + txt[1][:60]
    if txt != jit:
        return "diff", "rc %s/%s; jit out %r; text out %r" % (jit[0], txt[0], jit[1][:80], txt[1][:80])
    return "same", ""

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-O", type=int, nargs="*", default=[0, 1, 2, 3])
    ap.add_argument("--only", default="")
    ap.add_argument("--timeout", type=float, default=15.0)
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument("files", nargs="*")
    a = ap.parse_args()
    files = a.files or sorted(glob.glob(os.path.join(ROOT, "test", "jit", "*.c")))
    files = [os.path.relpath(f, ROOT) for f in files if a.only in f]
    base = json.load(open(BASELINE)) if os.path.exists(BASELINE) else {}
    counts = {"same": 0, "diff": 0, "skip": 0}
    found, bad = {}, []
    with tempfile.TemporaryDirectory() as tmp:
        for f in files:
            for lvl in a.O:
                st, detail = one(f, lvl, tmp, a.timeout)
                counts[st] += 1
                if st == "diff":
                    key = "%s@-O%d" % (f, lvl)
                    found[key] = detail
                    if key not in base:
                        bad.append((key, detail))
    for key, detail in bad:
        print("DIFF %s: %s" % (key, detail))
    print("emitter_diff: %d same, %d differ (%d not in baseline), %d skipped"
          % (counts["same"], counts["diff"], len(bad), counts["skip"]))
    if a.update_baseline:
        json.dump(dict(sorted(found.items())), open(BASELINE, "w"), indent=1)
        print("baseline written: %d entries" % len(found))
        return 0
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
