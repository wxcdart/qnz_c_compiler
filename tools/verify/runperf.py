#!/usr/bin/env python3
"""Run-time and code-size benchmark: zerocc vs gcc on test/runperf/*.c.

x86-64 (host): builds each kernel with zerocc and gcc at the same -O level,
checks that both print the same checksum, times the run (best of --runs), and
counts the instructions and text bytes of the compiled object.
Other ISAs (--isa aarch64 riscv64 aarch32 riscv32): text bytes of the object
against the cross gcc. No timing there: qemu time is not real speed.

  python3 tools/verify/runperf.py                      # table
  python3 tools/verify/runperf.py --update-baseline    # write test/runperf/baseline.json
  python3 tools/verify/runperf.py --check              # compare with the historical baseline
  python3 tools/verify/runperf.py --check --size-only  # CI: size ceiling and checksums, no timing gate
"""
import argparse, glob, json, os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ZC = os.path.join(ROOT, "build/bin/zerocc")
KDIR = os.path.join(ROOT, "test/runperf")
BASE = os.path.join(KDIR, "baseline.json")
CI_CEILING = os.path.join(KDIR, "ci_ceiling.json")
WORK = "/tmp/runperf"
CROSS = {
    "aarch64": "aarch64-linux-musl-cross/bin/aarch64-linux-musl-",
    "riscv64": "riscv64-linux-musl-cross/bin/riscv64-linux-musl-",
    "aarch32": "armv7l-linux-musleabihf-cross/bin/armv7l-linux-musleabihf-",
    "riscv32": "riscv32-linux-musl-cross/bin/riscv32-linux-musl-",
}


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def text_size(size_tool, obj):
    out = run([size_tool, obj]).stdout.strip().splitlines()
    if len(out) < 2:
        raise RuntimeError("size did not report an object: %s" % obj)
    return int(out[-1].split()[0])


def insn_count(objdump, obj):
    out = run([objdump, "-d", "--no-show-raw-insn", obj]).stdout
    return len([l for l in out.splitlines() if re.match(r"^\s+[0-9a-f]+:\s", l)])


def best_time(exe, runs):
    best, out = None, None
    for _ in range(runs):
        t0 = time.perf_counter()
        r = run([exe])
        dt = time.perf_counter() - t0
        if r.returncode != 0:
            return None, "rc=%d" % r.returncode
        out = r.stdout
        best = dt if best is None else min(best, dt)
    return best, out


def host(kernels, level, runs):
    os.makedirs(WORK, exist_ok=True)
    res = {}
    for k in kernels:
        name = os.path.basename(k)[:-2]
        row = {}
        for who, cc in (("gcc", ["gcc", "-O" + level]), ("zc", [ZC, "-O" + level])):
            exe = "%s/%s_%s" % (WORK, name, who)
            obj = exe + ".o"
            b = run(cc + ["-w", k, "-o", exe])
            c = run(cc + ["-w", "-c", k, "-o", obj])
            if b.returncode or c.returncode:
                row[who] = {"error": (b.stderr or c.stderr)[:200]}
                continue
            t, out = best_time(exe, runs)
            row[who] = {"time_s": t, "out": out.strip() if t is not None else out,
                        "insns": insn_count("objdump", obj), "text": text_size("size", obj)}
        res[name] = row
    return res


def cross(kernels, isa, level):
    home = os.path.expanduser("~/musl/")
    pre = home + CROSS[isa]
    os.makedirs(WORK, exist_ok=True)
    zc_isa = isa
    res = {}
    for k in kernels:
        name = os.path.basename(k)[:-2]
        row = {}
        for who, cc in (("gcc", [pre + "gcc", "-O" + level]), ("zc", [ZC, "--target", zc_isa, "-O" + level])):
            obj = "%s/%s_%s_%s.o" % (WORK, name, isa, who)
            c = run(cc + ["-w", "-c", k, "-o", obj])
            if c.returncode:
                row[who] = {"error": c.stderr[:200]}
                continue
            row[who] = {"text": text_size(pre + "size", obj)}
        res[name] = row
    return res


def show(res, isa):
    print("%-14s %9s %9s %6s %8s %8s %6s %s" % (isa, "zc_s", "gcc_s", "x", "zc_text", "gcc_text", "x", "check"))
    for n, r in sorted(res.items()):
        z, g = r.get("zc", {}), r.get("gcc", {})
        if "error" in z or "error" in g or "text" not in z or "text" not in g:
            print("%-14s ERROR %s" % (n, (z.get("error") or g.get("error") or "")[:60]))
            continue
        tz, tg = z.get("time_s"), g.get("time_s")
        ok = "ok" if z.get("out") == g.get("out") else ("-" if tz is None else "MISMATCH")
        print("%-14s %9s %9s %6s %8d %8d %6.2f %s" % (
            n, "%.3f" % tz if tz else "-", "%.3f" % tg if tg else "-",
            "%.2f" % (tz / tg) if tz and tg else "-", z["text"], g["text"], z["text"] / g["text"], ok))



def check_ci_size(res, ceiling, historical):
    """Fail closed on missing measurements; report S-E recovery separately."""
    bad = 0
    expected = set(ceiling)
    if set(res) != expected or set(historical) != expected:
        print("CI size gate: kernel inventory differs across results, ceiling and Sprint 467 target")
        bad += 1
    for name, row in sorted(res.items()):
        zc, gcc = row.get("zc", {}), row.get("gcc", {})
        size = zc.get("text")
        maximum = ceiling.get(name)
        target = historical.get(name, {}).get("zc", {}).get("text")
        if any(type(x) is not int or x <= 0 for x in (size, maximum, target)):
            print("MISSING SIZE", name)
            bad += 1
            continue
        if not zc.get("time_s") or not gcc.get("time_s") or zc.get("out") != gcc.get("out"):
            print("CHECKSUM FAILED", name)
            bad += 1
        if size > maximum:
            print("SIZE GREW", name, maximum, "->", size)
            bad += 1
        if size > target:
            print(f"S-E RECOVERY DEBT {name}: {size} vs {target} bytes "
                  f"(+{size - target} bytes, +{(size / target - 1) * 100:.1f}%)")
    return bad

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--isa", nargs="*", default=["x86-64"])
    ap.add_argument("-O", dest="level", default="2")
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--size-only", action="store_true",
                    help="CI mode: enforce the current-main size ceiling and verify checksums")
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    if a.size_only and (not a.check or a.update_baseline or a.only or
                        a.isa != ["x86-64"] or a.level != "2"):
        ap.error("--size-only requires --check and the full x86-64 -O2 kernel set")
    kernels = sorted(glob.glob(KDIR + "/*.c"))
    if a.only:
        kernels = [k for k in kernels if a.only in k]
    allres = {}
    for isa in a.isa:
        res = host(kernels, a.level, a.runs) if isa == "x86-64" else cross(kernels, isa, a.level)
        allres[isa] = res
        show(res, isa)
    if a.size_only:
        with open(CI_CEILING) as f:
            ceiling = json.load(f)
        with open(BASE) as f:
            base = json.load(f)
        if ceiling["level"] != "O2" or ceiling["isa"] != "x86-64":
            raise ValueError("CI ceiling metadata does not match the requested gate")
        return 1 if check_ci_size(allres["x86-64"], ceiling["text"], base["O2"]["x86-64"]) else 0
    bad = 0
    for isa, res in allres.items():
        for n, r in res.items():
            if r.get("zc", {}).get("out") != r.get("gcc", {}).get("out"):
                print("CHECKSUM MISMATCH", isa, n)
                bad += 1
    if a.update_baseline:
        slim = {i: {n: {w: {k: v for k, v in d.items() if k in ("time_s", "insns", "text")}
                        for w, d in r.items()} for n, r in res.items()} for i, res in allres.items()}
        old = json.load(open(BASE)) if os.path.exists(BASE) else {}
        old["O" + a.level] = {**old.get("O" + a.level, {}), **slim}
        json.dump(old, open(BASE, "w"), indent=1, sort_keys=True)
        print("wrote", BASE)
    if a.check and os.path.exists(BASE):
        base = json.load(open(BASE)).get("O" + a.level, {})
        for isa, res in allres.items():
            for n, r in res.items():
                b = base.get(isa, {}).get(n, {}).get("zc")
                z = r.get("zc", {})
                if not b or "text" not in z:
                    continue
                if z["text"] > b["text"]:
                    print("SIZE GREW", isa, n, b["text"], "->", z["text"])
                    bad += 1
                if isa == "x86-64" and z.get("time_s") and b.get("time_s") and z["time_s"] > b["time_s"] * 1.15:
                    print("SLOWER", n, "%.3f -> %.3f" % (b["time_s"], z["time_s"]))
                    bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
