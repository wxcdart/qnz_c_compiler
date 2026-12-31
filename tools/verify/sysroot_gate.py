#!/usr/bin/env python3
"""Bundled-sysroot gate (dev-plan task 7.3).

Proves that `zerocc --bundled-sysroot` compiles and links using only the
sysroot found relative to its own binary:

  1. the install tree (bin/zerocc, lib/, sysroot/) is COPIED to a fresh
     directory, so nothing can resolve through the build tree;
  2. every compile/link/run happens with an empty environment (PATH points
     at nothing: no gcc, ld, as or ar can be found);
  3. musl headers are used, the host /usr/include fallback is off (a
     glibc-only header must fail to compile, `-E` output must mention no
     /usr/include path);
  4. results are real static executables whose output is checked.

Also covers --sysroot=<dir>, $ZC_SYSROOT, the missing-sysroot error, the
unchanged default (no flag => host headers still work) and the riscv32
sysroot layout.  `--repro` rebuilds the x86_64 sysroot twice and compares
the manifests.

Run: make test-sysroot      (or make sysroot-repro)
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

import os
import shutil
import subprocess
import tempfile

ROOT = find_repo_root()
BUILD = os.environ.get("BUILD_DIR", "build")
BUILD = BUILD if os.path.isabs(BUILD) else os.path.join(ROOT, BUILD)
TESTS = os.path.join(ROOT, "test", "sysroot")
RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append((name, ok))
    print(("ok   " if ok else "FAIL ") + name)
    if not ok and detail:
        print("     " + detail.strip().replace("\n", "\n     ")[:600])


def sh(cmd, env=None, cwd=None, timeout=120):
    p = subprocess.run(cmd, capture_output=True, text=True, env=env, cwd=cwd, timeout=timeout)
    return p.returncode, p.stdout, p.stderr


def repro():
    tmp = tempfile.mkdtemp(prefix="zc_sysroot_repro_", dir=os.environ.get("TMPDIR"))
    try:
        sums = []
        for i in (1, 2):
            out = os.path.join(tmp, str(i))
            hostcc = os.environ.get("HOST_GCC", "gcc") + " -static"
            rc, o, e = sh(["sh", os.path.join(ROOT, "tools/toolchain/build_sysroot.sh"),
                           "--arch", "x86_64", "--cc", hostcc, "--out-root", out,
                           "--zero-rt-dir", os.path.join(BUILD, "lib")], timeout=900)
            if rc != 0:
                print(e[-800:])
                return 1
            sums.append(open(os.path.join(out, "x86_64", "MANIFEST.sha256")).read())
        same = sums[0] == sums[1]
        print(("ok   " if same else "FAIL ") + "sysroot-repro: two builds give identical MANIFEST.sha256")
        return 0 if same else 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    if "--repro" in sys.argv:
        return repro()

    zc = os.path.join(BUILD, "bin", "zerocc")
    if not os.path.isfile(zc) or not os.path.isdir(os.path.join(BUILD, "sysroot", "x86_64")):
        print("run `make sysroot` first")
        return 1

    tmp = tempfile.mkdtemp(prefix="zc_sysroot_gate_", dir=os.environ.get("TMPDIR"))
    try:
        # 1. relocated install tree: <prefix>/bin, <prefix>/lib, <prefix>/sysroot
        prefix = os.path.join(tmp, "prefix")
        os.makedirs(os.path.join(prefix, "bin"))
        shutil.copy2(zc, os.path.join(prefix, "bin", "zerocc"))
        shutil.copytree(os.path.join(BUILD, "lib"), os.path.join(prefix, "lib"))
        shutil.copytree(os.path.join(BUILD, "sysroot"), os.path.join(prefix, "sysroot"))
        Z = os.path.join(prefix, "bin", "zerocc")
        work = os.path.join(tmp, "work")
        os.makedirs(work)
        env = {"PATH": os.path.join(tmp, "no-such-dir"), "TMPDIR": os.environ.get("TMPDIR", "/tmp")}

        def src(n):
            return os.path.join(TESTS, n)

        # 2. programs
        progs = [
            ("hello_stdio", ["hello_stdio.c"], "hello 42-musl 141.42 errno=2 argc=1 strlen=7\n"),
            ("multi_tu", ["multi_a.c", "multi_b.c"], "sorted 1 3 5 7 9 helper=42\n"),
            ("complex_i128", ["complex_i128.c"], "5.0 5.0 "),
        ]
        for name, files, want in progs:
            exe = os.path.join(work, name)
            rc, o, e = sh([Z, "--bundled-sysroot", "-O1"] + [src(f) for f in files] + ["-o", exe],
                          env=env, cwd=work)
            if rc != 0:
                check(f"{name}: compile+link via bundled sysroot", False, e)
                continue
            r = subprocess.run([exe], capture_output=True, text=True, env=env, timeout=30)
            check(f"{name}: runs, output matches", r.returncode == 0 and r.stdout.startswith(want),
                  f"rc={r.returncode} out={r.stdout!r}")
            if name == "hello_stdio":
                kind = subprocess.run(["file", exe], capture_output=True, text=True).stdout
                check("hello_stdio: static executable, no interpreter",
                      "statically linked" in kind or "static-pie" in kind, kind)

        # Pair each hosted header's declarations with the installed runtime.
        for name, flags in (("pthread_attr", ["-pthread"]), ("posix_headers", []),
                            ("posix_host_headers", []), ("posix_time", []),
                            ("posix_limits", [])):
            for level in ("-O0", "-O2"):
                exe = os.path.join(work, name + level)
                rc, o, e = sh([Z, "--bundled-sysroot", level] + flags +
                              [src(name + ".c"), "-o", exe], env=env, cwd=work)
                if rc == 0:
                    rc, o, e = sh([exe], env=env, cwd=work, timeout=30)
                check(f"{name} {level}: bundled musl compile/link/run", rc == 0, o + e)

        # 3. header isolation
        rc, o, e = sh([Z, "--bundled-sysroot", src("glibc_only.c"), "-o", os.path.join(work, "g")],
                      env=env, cwd=work)
        check("glibc-only header rejected (no host /usr/include fallback)",
              rc != 0 and "gnu/libc-version.h" in e, e)
        rc, o, e = sh([Z, "--bundled-sysroot", "-E", src("hello_stdio.c")], env=env, cwd=work)
        check("-E: no host include path used", rc == 0 and "/usr/include" not in o + e, e)
        rc, o, e = sh([Z, "--bundled-sysroot", "-c", "-MMD", "-MF", os.path.join(work, "d.d"),
                       src("hello_stdio.c"), "-o", os.path.join(work, "d.o")], env=env, cwd=work)
        dep = open(os.path.join(work, "d.d")).read() if os.path.exists(os.path.join(work, "d.d")) else ""
        check("dep file lists no /usr/include", "/usr/include" not in dep, dep[:300])

        # 4. explicit forms
        exe = os.path.join(work, "explicit")
        rc, o, e = sh([Z, "--sysroot=" + os.path.join(prefix, "sysroot"), src("hello_stdio.c"), "-o", exe],
                      env=env, cwd=work)
        check("--sysroot=<root> (arch subdir picked)", rc == 0 and os.path.isfile(exe), e)
        exe = os.path.join(work, "viaenv")
        env2 = dict(env, ZC_SYSROOT=os.path.join(prefix, "sysroot"))
        rc, o, e = sh([Z, "--bundled-sysroot", src("hello_stdio.c"), "-o", exe], env=env2, cwd=work)
        check("$ZC_SYSROOT accepted", rc == 0 and os.path.isfile(exe), e)
        rc, o, e = sh([Z, "--sysroot=" + os.path.join(tmp, "empty"), src("hello_stdio.c"), "-o",
                       os.path.join(work, "x")], env=env, cwd=work)
        check("missing sysroot: clear error, non-zero exit", rc != 0 and "no usable sysroot" in e, e)
        # moved binary without a sysroot next to it must not silently fall back to the host
        lone = os.path.join(tmp, "lone", "bin")
        os.makedirs(lone)
        shutil.copy2(zc, os.path.join(lone, "zerocc"))
        rc, o, e = sh([os.path.join(lone, "zerocc"), "--bundled-sysroot", src("hello_stdio.c"), "-o",
                       os.path.join(work, "y")], env=env, cwd=work)
        check("binary without ../sysroot: error, no host fallback", rc != 0 and "no usable sysroot" in e, e)

        # 5. default behaviour unchanged (host headers + zero_rt)
        rc, o, e = sh([Z, "-c", src("glibc_only.c"), "-o", os.path.join(work, "d.o")],
                      env=os.environ.copy(), cwd=work)
        check("default (no flag) still finds host headers", rc == 0, e)

        # 5b. Task 7.4: automatic PATH probing & --static selection
        auto_exe = os.path.join(work, "auto_hello")
        rc, o, e = sh([Z, "-v", src("hello_stdio.c"), "-o", auto_exe], env=env, cwd=work)
        r = subprocess.run([auto_exe], capture_output=True, text=True, env=env, timeout=30) if rc == 0 else None
        check("auto-probe (empty PATH, no flags): uses bundled sysroot and runs",
              rc == 0 and "not found on PATH; using built-in linker + bundled sysroot" in e
              and r is not None and r.returncode == 0
              and r.stdout.startswith("hello 42-musl 141.42 errno=2 argc=1 strlen=7\n"),
              e + (r.stdout if r else ""))

        static_exe = os.path.join(work, "static_hello")
        rc, o, e = sh([Z, "--static", "-v", src("hello_stdio.c"), "-o", static_exe],
                      env=os.environ.copy(), cwd=work)
        r = subprocess.run([static_exe], capture_output=True, text=True, env=env, timeout=30) if rc == 0 else None
        kind = subprocess.run(["file", static_exe], capture_output=True, text=True).stdout if rc == 0 else ""
        check("--static (with gcc on PATH): forces built-in linker + bundled sysroot",
              rc == 0 and "-static: using built-in linker + bundled sysroot" in e
              and ("statically linked" in kind or "static-pie" in kind)
              and r is not None and r.returncode == 0
              and r.stdout.startswith("hello 42-musl 141.42 errno=2 argc=1 strlen=7\n"),
              e + kind)

        # Joint 10.4c (Sprint 1522): x86-64 -shared with empty PATH uses ZeroCC's
        # own linker to emit a hermetic ET_DYN .so (zero host gcc/ld required).
        libm_so = os.path.join(work, "libm.so")
        rc, o, e = sh([Z, "-shared", src("multi_b.c"), "-o", libm_so],
                      env=env, cwd=work)
        rd_h = subprocess.run(["readelf", "-h", libm_so], capture_output=True, text=True).stdout if rc == 0 else ""
        rd_d = subprocess.run(["readelf", "-d", libm_so], capture_output=True, text=True).stdout if rc == 0 else ""
        check("x86-64 -shared without system linker: hermetic own-linker ET_DYN .so",
              rc == 0 and "DYN (Shared object file)" in rd_h and "TEXTREL" not in rd_d and "GNU_HASH" in rd_d,
              e + rd_h + rd_d)

        rc, o, e = sh([Z, "--target", "aarch64", "-shared", src("multi_b.c"), "-o", os.path.join(work, "libm_a64.so")],
                      env=env, cwd=work)
        check("non-x86-64 -shared without system linker: clear error, non-zero exit",
              rc != 0 and "-shared requires a system linker" in e, e)

        # 6. riscv32: headers always come from the sysroot; the link needs the
        # cross-built crt objects (not buildable without a riscv cross gcc).
        rv = os.path.join(prefix, "sysroot", "riscv32")
        if os.path.isdir(rv):
            rc, o, e = sh([Z, "--target", "riscv32", "--bundled-sysroot", "-c", src("multi_a.c"),
                           "-o", os.path.join(work, "rv.o")], env=env, cwd=work)
            check("riscv32: compile against the bundled musl headers", rc == 0, e)
            exe = os.path.join(work, "rv32_exe")
            rc, o, e = sh([Z, "--target", "riscv32", "--bundled-sysroot", src("multi_a.c"),
                           src("multi_b.c"), "-o", exe], env=env, cwd=work)
            if os.path.isfile(os.path.join(rv, "lib", "crt1.o")):
                kind = subprocess.run(["file", exe], capture_output=True, text=True).stdout if rc == 0 else ""
                check("riscv32: link via bundled sysroot (ELF32 RISC-V)",
                      rc == 0 and "ELF 32-bit" in kind and "RISC-V" in kind, e + kind)
                qemu = shutil.which("qemu-riscv32")
                if qemu and rc == 0:
                    r = subprocess.run([qemu, exe], capture_output=True, text=True, timeout=60)
                    check("riscv32: runs under qemu", r.stdout.startswith("sorted 1 3 5 7 9"), r.stdout + r.stderr)
            else:
                check("riscv32: missing crt1.o is a clear error, not a host fallback",
                      rc != 0 and "no lib/crt1.o" in e, e)
                print("note  riscv32 link/run not exercised: sysroot has no crt objects")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    bad = [n for n, ok in RESULTS if not ok]
    print(f"\nsysroot gate: {len(RESULTS) - len(bad)}/{len(RESULTS)} passed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
