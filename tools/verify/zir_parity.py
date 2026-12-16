#!/usr/bin/env python3
"""M1 round-trip + parity acceptance gate (Sprint 639, slice 5).

For every C/ZIR equivalent pair in the corpus this gate checks:

  * producer-op coverage: the corpus names every producer opcode in
    tools/verify/hosted_ir_registry.tsv (LABEL is the ``name:`` form);
  * round-trip identity: ``zerocc --emit-zir`` canonicalizes each
    module, and canonicalizing the canonical form is byte-identical
    (printer -> loader -> printer);
  * backend mutation fuzz (Sprint 641): deterministic mutations of
    the corpus that the loader accepts must also compile (-O2 -c);
    a loader-accepted module the backend rejects or crashes on is a
    hardening failure;
  * execution parity: the C path, the producer ZIR path, and the
    canonical ZIR path produce the same exit code and stdout at
    -O0/-O2/-O3 on x86-64, AArch64, and RISC-V64 (cross targets run
    under qemu-user when the emulator and cross linker are present;
    skipped targets are reported, never silent).

The C programs are the differential oracle: they compute and print
the same checksums the ZIR modules verify internally before printing.
"""
import argparse
import random
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
PAIRS = (
    ("fib", "test/zir_parity/fib.c", "test/driver/fib.zir"),
    ("mixed", "test/zir_parity/mixed.c", "test/driver/mixed.zir"),
    ("int_ops", "test/zir_parity/int_ops.c", "test/zir_parity/int_ops.zir"),
    ("fp_ops", "test/zir_parity/fp_ops.c", "test/zir_parity/fp_ops.zir"),
    ("stack_args", "test/zir_parity/stack_args.c",
     "test/zir_parity/stack_args.zir"),
)
CROSS = {
    "aarch64": ("qemu-aarch64-static", "aarch64-linux-gnu-gcc"),
    "riscv64": ("qemu-riscv64-static", "riscv64-linux-gnu-gcc"),
}


def run(cmd, timeout=30):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)


def producer_ops():
    ops = []
    registry = ROOT / "tools/verify/hosted_ir_registry.tsv"
    for line in registry.read_text().splitlines():
        parts = line.split("\t")
        if len(parts) == 5 and parts[1] == "producer":
            ops.append(parts[0])
    return ops


def corpus_ops():
    used = set()
    for _, _, zir in PAIRS:
        text = (ROOT / zir).read_text()
        for op in producer_ops():
            if op == "LABEL":
                if re.search(r"(?m)^[A-Za-z_][A-Za-z0-9_]*:\s*$", text):
                    used.add(op)
            elif re.search(r"(?m)(?:^|\s|=)" + op + r"(?:\s|$)", text):
                used.add(op)
    return used


def backend_fuzz(zerocc, tmp, failures, iterations=600):
    """Mutated corpus text: loader-accepted => backend must compile."""
    rng = random.Random(641641)
    seeds = [(ROOT / zir).read_bytes() for _, _, zir in PAIRS]
    accepted = rejected = 0
    for it in range(iterations):
        data = bytearray(rng.choice(seeds))
        for _ in range(rng.randint(1, 4)):
            if not data:
                break
            at = rng.randrange(len(data))
            kind = rng.randrange(5)
            if kind == 0:
                data[at] = rng.randint(32, 126)
            elif kind == 1 and len(data) > 1:
                del data[at]
            elif kind == 2:
                data.insert(at, rng.randint(32, 126))
            elif kind == 3:
                # Digit/letter tweak: often stays loadable, exercising
                # the backend on changed constants and temp ids.
                spots = [i for i, b in enumerate(data)
                         if 48 <= b <= 57 or 97 <= b <= 122]
                if spots:
                    at = rng.choice(spots)
                    data[at] = rng.choice(b"0123456789abcdefxyz_")
            else:
                lines = bytes(data).split(b"\n")
                if len(lines) > 2:
                    del lines[rng.randrange(len(lines))]
                    data = bytearray(b"\n".join(lines))
        src = tmp / "fuzz.zir"
        src.write_bytes(bytes(data))
        try:
            r = run([zerocc, "--emit-zir", str(src), "-o",
                     str(tmp / "fuzz.canon.zir")], timeout=10)
        except subprocess.TimeoutExpired:
            failures.append("backend fuzz %d: loader timed out" % it)
            continue
        if r.returncode != 0:
            if r.returncode < 0:
                failures.append("backend fuzz %d: loader crashed rc=%d"
                                % (it, r.returncode))
            rejected += 1
            continue
        accepted += 1
        for label, path in (("mutated", src),
                            ("canonical", tmp / "fuzz.canon.zir")):
            try:
                r = run([zerocc, "-O2", "-c", str(path), "-o",
                         str(tmp / "fuzz.o")], timeout=10)
            except subprocess.TimeoutExpired:
                failures.append("backend fuzz %d: %s compile timed out"
                                % (it, label))
                continue
            if r.returncode != 0:
                failures.append(
                    "backend fuzz %d: loader accepted but %s compile "
                    "failed rc=%d: %s" % (it, label, r.returncode,
                                           r.stderr.strip()[:200]))
    return accepted, rejected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zerocc", default=str(ROOT / "build/bin/zerocc"))
    parser.add_argument("--targets", default="x86-64,aarch64,riscv64")
    parser.add_argument("--levels", default="0,2,3")
    parser.add_argument("--require-cross", action="store_true",
                        help="fail instead of skipping unavailable cross targets")
    args = parser.parse_args()
    targets = [t.strip() for t in args.targets.split(",") if t.strip()]
    levels = [int(x) for x in args.levels.split(",") if x.strip()]
    failures = []

    want = set(producer_ops())
    missing = sorted(want - corpus_ops())
    if missing:
        failures.append("producer ops not covered by parity corpus: "
                        + ", ".join(missing))

    active = []
    skipped = []
    for target in targets:
        if target == "x86-64":
            active.append(target)
            continue
        qemu, gcc = CROSS.get(target, (None, None))
        absent = [name for name in (qemu, gcc) if not name or not shutil.which(name)]
        if absent:
            skipped.append("%s (missing %s)" % (target, ", ".join(absent)))
            if args.require_cross:
                failures.append("cross target %s unavailable: missing %s"
                                % (target, ", ".join(absent)))
        else:
            active.append(target)

    roundtrips = 0
    comparisons = 0
    fuzz_accepted = fuzz_rejected = 0
    with tempfile.TemporaryDirectory(prefix="zir-parity-") as tmp:
        tmp = Path(tmp)
        canonical = {}
        for name, _, zir in PAIRS:
            first = tmp / (name + ".canon.zir")
            second = tmp / (name + ".canon2.zir")
            r = run([args.zerocc, "--emit-zir", str(ROOT / zir), "-o", str(first)])
            if r.returncode != 0:
                failures.append("%s: --emit-zir failed: %s" % (name, r.stderr.strip()))
                continue
            r = run([args.zerocc, "--emit-zir", str(first), "-o", str(second)])
            if r.returncode != 0:
                failures.append("%s: canonical re-emit failed: %s"
                                % (name, r.stderr.strip()))
                continue
            if first.read_bytes() != second.read_bytes():
                failures.append("%s: canonical round-trip is not byte-identical" % name)
                continue
            canonical[name] = first
            roundtrips += 1

        fuzz_accepted, fuzz_rejected = backend_fuzz(args.zerocc, tmp,
                                                    failures)
        for target in active:
            qemu = CROSS[target][0] if target in CROSS else None
            for level in levels:
                for name, c_src, zir_src in PAIRS:
                    if name not in canonical:
                        continue
                    results = {}
                    for kind, src in (("c", ROOT / c_src),
                                      ("zir", ROOT / zir_src),
                                      ("canon", canonical[name])):
                        exe = tmp / ("%s-%s-%s-O%d" % (name, kind, target, level))
                        r = run([args.zerocc, "--target", target,
                                 "-O%d" % level, str(src), "-o", str(exe)])
                        if r.returncode != 0:
                            failures.append(
                                "%s %s -O%d %s compile failed: %s"
                                % (name, target, level, kind, r.stderr.strip()))
                            continue
                        cmd = ([qemu, str(exe)] if qemu else [str(exe)])
                        try:
                            r = run(cmd, timeout=10)
                            results[kind] = (r.returncode, r.stdout)
                        except subprocess.TimeoutExpired:
                            failures.append("%s %s -O%d %s timed out"
                                            % (name, target, level, kind))
                    if len(results) == 3:
                        comparisons += 1
                        if len(set(results.values())) != 1:
                            failures.append(
                                "%s %s -O%d parity mismatch: %r"
                                % (name, target, level, results))

    for failure in failures:
        print("FAIL: " + failure)
    print("zir_parity: %d/%d producer ops covered, %d/%d round-trips, "
          "%d execution comparisons, backend fuzz %d accepted/%d rejected "
          "(%s; levels %s)%s"
          % (len(want) - len(missing), len(want), roundtrips, len(PAIRS),
             comparisons, fuzz_accepted, fuzz_rejected, ",".join(active),
             ",".join("O%d" % level for level in levels),
             "; skipped " + "; ".join(skipped) if skipped else ""))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
