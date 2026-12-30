#!/usr/bin/env python3
"""Own-linker (T2) differential tests for the ZeroCC compiler.

Links zerocc-emitted .o files (and .a archives) with ZeroCC's own linker
(`--zerocc-link`) into a directly-executable static ET_EXEC, then:
  - runs the result and checks exit code
  - differentially compares against the system-linker reference
    (same objects, gcc -no-pie link)
  - for aarch64: links `--target aarch64` objects, runs under
    qemu-aarch64-static, compares against musl-gcc-aarch64 -static
  - exercises the error paths: multiple definition, missing main,
    undefined symbol, unsupported-ISA target

Run: python3 tools/verify/linker_tests.py [--strict] (requires `make build/bin/zerocc`)
Missing optional tools are explicit skips; --strict requires all cases to run.
"""
import sys
from pathlib import Path

# Make the tools package importable so we can use find_repo_root.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
import argparse
import os
import shutil
import struct
import subprocess
import tempfile

ROOT = find_repo_root()
LDIR = os.path.join(ROOT, "test", "linker")
BIN = os.path.join(ROOT, "build", "bin", "zerocc")

RESULTS = []


def result(name, status, detail=""):
    RESULTS.append((name, status))
    tag = {"pass": "ok", "fail": "FAIL", "skip": "SKIP"}[status]
    line = f"{tag:4} {name}"
    if detail and status != "pass":
        line += f"  ({detail})"
    print(line)


def check(name, ok, detail=""):
    result(name, "pass" if ok else "fail", detail)


def skip_missing(name, *tools):
    missing = [tool for tool in tools if not shutil.which(tool)]
    if missing:
        result(name, "skip", "not on PATH: " + ", ".join(missing))
    return bool(missing)


def summarize(strict=False):
    passed = sum(status == "pass" for _, status in RESULTS)
    failed = sum(status == "fail" for _, status in RESULTS)
    skipped = sum(status == "skip" for _, status in RESULTS)
    print(f"\nOwn-linker tests: {passed} passed, {failed} failed, {skipped} skipped ({len(RESULTS)} total)")
    if strict and skipped:
        print("FAIL strict coverage: skipped tests are not allowed")
    return int(failed > 0 or (strict and skipped > 0))


def src(name):
    return os.path.join(LDIR, name)


def run_exe(path, timeout=30):
    p = subprocess.run([path], capture_output=True, text=True, timeout=timeout)
    return p.returncode, p.stdout


def zc(args, timeout=120):
    p = subprocess.run([BIN] + args, capture_output=True, text=True,
                       timeout=timeout)
    return p.returncode, p.stdout, p.stderr


def make_archive(lib_path, members):
    rc, out, err = zc(["--ar", "rcs", lib_path] + list(members))
    return rc == 0, err


def compile_objs(workdir, names):
    """Compile each source to <workdir>/<stem>.o with zerocc. -> [paths]"""
    objs = []
    for n in names:
        o = os.path.join(workdir, n[:-2] + ".o")
        rc, out, err = zc(["-c", src(n), "-o", o])
        if rc != 0:
            raise RuntimeError(f"compile {n} failed: {err}")
        objs.append(o)
    return objs


def link_own(workdir, objs, archives=(), exe="app_own", no_rt=False):
    out = os.path.join(workdir, exe)
    args = list(objs) + list(archives) + ["--zerocc-link", "-o", out]
    if no_rt:
        args.append("--no-zerocc-rt")
    rc, o, e = zc(args)
    if rc != 0:
        return None, e
    return out, ""


def link_system(workdir, objs, exe="app_sys"):
    """Reference: the same objects linked by the system linker (gcc)."""
    out = os.path.join(workdir, exe)
    p = subprocess.run(["gcc", "-no-pie"] + list(objs) + ["-o", out],
                       capture_output=True, text=True)
    if p.returncode != 0:
        return None, p.stderr
    return out, ""


def case_link_run(name, sources, expect_rc=0, diff=True, archives_of=(),
                  gcc_sources=(), gcc_flags=()):
    """Compile -> own-link -> run; optionally compare against gcc link.

    archives_of: indices into `sources` whose objects are packed into a
    .a that the linker must extract members from.
    gcc_sources: indices into `sources` compiled with the system gcc
    instead of zerocc (used to exercise linker paths that zerocc's own
    emitter does not produce, e.g. .data relocations against UND).
    """
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_") as work:
        objs = []
        for i, n in enumerate(sources):
            o = os.path.join(work, n[:-2] + ".o")
            if i in gcc_sources:
                p = subprocess.run(["gcc", "-c"] + list(gcc_flags) +
                                   [src(n), "-o", o],
                                   capture_output=True, text=True)
                if p.returncode != 0:
                    raise RuntimeError(f"gcc {n} failed: {p.stderr}")
            else:
                rc, out, err = zc(["-c", src(n), "-o", o])
                if rc != 0:
                    raise RuntimeError(f"compile {n} failed: {err}")
            objs.append(o)
        direct, ar_members = [], []
        for i, o in enumerate(objs):
            (ar_members if i in archives_of else direct).append(o)
        archives = []
        if ar_members:
            lib = os.path.join(work, "libmembers.a")
            ok, err_ar = make_archive(lib, ar_members)
            if not ok:
                check(name, False, f"ar failed: {err_ar}")
                return
            archives.append(lib)

        exe, err = link_own(work, direct, archives)
        if exe is None:
            check(name, False, f"link failed: {err.strip()}")
            return
        rc, out = run_exe(exe)
        ok = rc == expect_rc
        if not ok:
            check(name, False, f"rc={rc} out={out!r} (want rc={expect_rc})")
            return

        if diff:
            sexe, serr = link_system(work, objs)
            if sexe is None:
                check(name, False, f"system link failed: {serr.strip()}")
                return
            src_rc, sout = run_exe(sexe)
            if (sout, src_rc) != (out, rc):
                check(name, False,
                      f"system rc={src_rc} out={sout!r} vs own "
                      f"rc={rc} out={out!r}")
                return
        check(name, True)


def case_link_error(name, sources, want_substr, no_rt=False):
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_") as work:
        objs = compile_objs(work, sources)
        exe, err = link_own(work, objs, no_rt=no_rt)
        if exe is not None:
            check(name, False, "link unexpectedly succeeded")
            return
        if want_substr not in err:
            check(name, False, f"error {err!r} missing {want_substr!r}")
            return
        check(name, True)


def case_aarch64_run(name, sources, expect_rc=0, archives_of=()):
    """Cross-link AArch64 objects with the own linker, run under
    qemu-aarch64-static, and compare against a musl-gcc-aarch64 -static
    reference (same differential discipline as the isa_qemu battery).
    Records a skip when the QEMU/musl toolchain is unavailable."""
    qemu, refcc = "qemu-aarch64-static", "musl-gcc-aarch64"
    if skip_missing(name, qemu, refcc):
        return
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_a64_") as work:
        objs = []
        for n in sources:
            o = os.path.join(work, n[:-2] + ".o")
            rc, out, err = zc(["--target", "aarch64", "-c", src(n), "-o", o])
            if rc != 0:
                check(name, False, f"compile {n} failed: {err}")
                return
            objs.append(o)
        direct, ar_members = [], []
        for i, o in enumerate(objs):
            (ar_members if i in archives_of else direct).append(o)
        archives = []
        if ar_members:
            lib = os.path.join(work, "libmembers.a")
            ok, err_ar = make_archive(lib, ar_members)
            if not ok:
                check(name, False, f"ar failed: {err_ar}")
                return
            archives.append(lib)
        exe = os.path.join(work, "app_own")
        rc, out, err = zc(direct + archives + ["--target", "aarch64",
                                               "--zerocc-link", "-o", exe])
        if rc != 0:
            check(name, False, f"link failed: {err.strip()}")
            return
        p = subprocess.run([qemu, exe], capture_output=True, text=True,
                           timeout=30)
        if p.returncode != expect_rc:
            check(name, False,
                  f"rc={p.returncode} out={p.stdout!r} (want rc={expect_rc})")
            return
        # Reference: same sources, musl static link.
        rexe = os.path.join(work, "app_ref")
        p = subprocess.run([refcc, "-static"] + [src(n) for n in sources]
                           + ["-o", rexe], capture_output=True, text=True)
        if p.returncode != 0:
            check(name, False, f"reference build failed: {p.stderr.strip()}")
            return
        rp = subprocess.run([qemu, rexe], capture_output=True, text=True,
                            timeout=30)
        if (rp.returncode, rp.stdout) != (p.returncode, p.stdout):
            check(name, False, f"ref rc={rp.returncode} out={rp.stdout!r} "
                               f"vs own rc={p.returncode} out={p.stdout!r}")
            return
        check(name, True)


def case_riscv64_run(name, sources, expect_rc=0, archives_of=()):
    """Cross-link RISC-V64 objects with the own linker, run under
    qemu-riscv64-static, and compare against a musl-gcc-riscv64 -static
    reference (same differential discipline as the isa_qemu battery).
    Records a skip when the QEMU/musl toolchain is unavailable."""
    qemu, refcc = "qemu-riscv64-static", "musl-gcc-riscv64"
    if skip_missing(name, qemu, refcc):
        return
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_rv64_") as work:
        objs = []
        for n in sources:
            o = os.path.join(work, n[:-2] + ".o")
            rc, out, err = zc(["--target", "riscv64", "-c", src(n), "-o", o])
            if rc != 0:
                check(name, False, f"compile {n} failed: {err}")
                return
            objs.append(o)
        direct, ar_members = [], []
        for i, o in enumerate(objs):
            (ar_members if i in archives_of else direct).append(o)
        archives = []
        if ar_members:
            lib = os.path.join(work, "libmembers.a")
            ok, err_ar = make_archive(lib, ar_members)
            if not ok:
                check(name, False, f"ar failed: {err_ar}")
                return
            archives.append(lib)
        exe = os.path.join(work, "app_own")
        rc, out, err = zc(direct + archives + ["--target", "riscv64",
                                               "--zerocc-link", "-o", exe])
        if rc != 0:
            check(name, False, f"link failed: {err.strip()}")
            return
        p = subprocess.run([qemu, exe], capture_output=True, text=True,
                           timeout=30)
        if p.returncode != expect_rc:
            check(name, False,
                  f"rc={p.returncode} out={p.stdout!r} (want rc={expect_rc})")
            return
        # Reference: same sources, musl static link.
        rexe = os.path.join(work, "app_ref")
        p = subprocess.run([refcc, "-static"] + [src(n) for n in sources]
                           + ["-o", rexe], capture_output=True, text=True)
        if p.returncode != 0:
            check(name, False, f"reference build failed: {p.stderr.strip()}")
            return
        rp = subprocess.run([qemu, rexe], capture_output=True, text=True,
                            timeout=30)
        if (rp.returncode, rp.stdout) != (p.returncode, p.stdout):
            check(name, False, f"ref rc={rp.returncode} out={rp.stdout!r} "
                               f"vs own rc={p.returncode} out={p.stdout!r}")
            return
        check(name, True)


def case_riscv32_run(name, sources, expect_rc=0, archives_of=()):
    """Cross-link RISC-V 32 objects with the own linker, run under
    qemu-riscv32-static, and compare against a musl-gcc-riscv32 -static
    reference (same differential discipline as the isa_qemu battery).
    Records a skip when the QEMU/musl toolchain is unavailable."""
    qemu, refcc = "qemu-riscv32-static", "musl-gcc-riscv32"
    if skip_missing(name, qemu, refcc):
        return
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_rv32_") as work:
        objs = []
        for n in sources:
            o = os.path.join(work, n[:-2] + ".o")
            rc, out, err = zc(["--target", "riscv32", "-c", src(n), "-o", o])
            if rc != 0:
                check(name, False, f"compile {n} failed: {err}")
                return
            objs.append(o)
        direct, ar_members = [], []
        for i, o in enumerate(objs):
            (ar_members if i in archives_of else direct).append(o)
        archives = []
        if ar_members:
            lib = os.path.join(work, "libmembers.a")
            ok, err_ar = make_archive(lib, ar_members)
            if not ok:
                check(name, False, f"ar failed: {err_ar}")
                return
            archives.append(lib)
        exe = os.path.join(work, "app_own")
        rc, out, err = zc(direct + archives + ["--target", "riscv32",
                                               "--zerocc-link", "-o", exe])
        if rc != 0:
            check(name, False, f"link failed: {err.strip()}")
            return
        p = subprocess.run([qemu, exe], capture_output=True, text=True,
                           timeout=30)
        if p.returncode != expect_rc:
            check(name, False,
                  f"rc={p.returncode} out={p.stdout!r} (want rc={expect_rc})")
            return
        # Reference: same sources, musl static link.
        rexe = os.path.join(work, "app_ref")
        p = subprocess.run([refcc, "-static"] + [src(n) for n in sources]
                           + ["-o", rexe], capture_output=True, text=True)
        if p.returncode != 0:
            check(name, False, f"reference build failed: {p.stderr.strip()}")
            return
        rp = subprocess.run([qemu, rexe], capture_output=True, text=True,
                            timeout=30)
        if (rp.returncode, rp.stdout) != (p.returncode, p.stdout):
            check(name, False, f"ref rc={rp.returncode} out={rp.stdout!r} "
                               f"vs own rc={p.returncode} out={p.stdout!r}")
            return
        check(name, True)


def case_thread_run(name, src_file):
    """Test threading (C11 threads.h / POSIX pthread) across all ISAs with own-linker."""
    path = os.path.join(ROOT, src_file)
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_thrd_") as work:
        # x86-64 native
        exe_x86 = os.path.join(work, "thrd_x86")
        rc, out, err = zc(["--zerocc-link", path, "-o", exe_x86])
        if rc != 0:
            check(f"{name}_x86_64", False, f"link failed: {err.strip()}")
        else:
            p = subprocess.run([exe_x86], capture_output=True, text=True, timeout=30)
            check(f"{name}_x86_64", p.returncode == 0, f"rc={p.returncode}")

        for arch in ("aarch64", "riscv64", "riscv32"):
            label = f"{name}_{arch}"
            qemu = f"qemu-{arch}-static"
            if skip_missing(label, qemu):
                continue
            exe = os.path.join(work, f"thrd_{arch}")
            rc, _, err = zc(["--target", arch, "--zerocc-link", path, "-o", exe])
            if rc != 0:
                check(label, False, f"link failed: {err.strip()}")
                continue
            p = subprocess.run([qemu, exe], capture_output=True, text=True,
                               errors="replace", timeout=30)
            check(label, p.returncode == 0, f"rc={p.returncode}")


def case_stack_protect_run():
    """Test -fstack-protector across all ISAs with own-linker."""
    path = os.path.join(ROOT, "test", "jit", "stack_protect.c")
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_sp_") as work:
        # 1. Positive test:
        for arch in ("x86_64", "aarch64", "riscv64", "riscv32"):
            qemu = None if arch == "x86_64" else f"qemu-{arch}-static"
            if qemu and skip_missing(f"stack_protect_{arch}", qemu):
                continue
            exe = os.path.join(work, f"sp_{arch}")
            args = ["-fstack-protector-all", "--zerocc-link", path, "-o", exe]
            if arch != "x86_64":
                args = ["--target", arch] + args
            rc, out, err = zc(args)
            if rc != 0:
                check(f"stack_protect_{arch}", False, f"link failed: {err.strip()}")
            else:
                cmd = [qemu, exe] if qemu else [exe]
                p = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
                check(f"stack_protect_{arch}", p.returncode == 0, f"rc={p.returncode}")

        # 2. Negative test (buffer overflow -> stack smashing detected):
        smash_src = os.path.join(work, "smash.c")
        with open(smash_src, "w") as f:
            f.write(
                "void smash(void) {\n"
                "    volatile char buf[8];\n"
                "    for (int i = 0; i < 48; i++) {\n"
                "        buf[i] = 'A';\n"
                "    }\n"
                "}\n"
                "int main(void) {\n"
                "    smash();\n"
                "    return 0;\n"
                "}\n"
            )
        for arch in ("x86_64", "aarch64", "riscv64", "riscv32"):
            qemu = None if arch == "x86_64" else f"qemu-{arch}-static"
            if qemu and skip_missing(f"stack_smash_{arch}", qemu):
                continue
            exe = os.path.join(work, f"smash_{arch}")
            args = ["-fstack-protector-all", "--zerocc-link", smash_src, "-o", exe]
            if arch != "x86_64":
                args = ["--target", arch] + args
            rc, out, err = zc(args)
            if rc != 0:
                check(f"stack_smash_{arch}", False, f"link failed: {err.strip()}")
            else:
                cmd = [qemu, exe] if qemu else [exe]
                p = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
                ok = (p.returncode == 127 and "stack smashing detected" in p.stderr)
                check(f"stack_smash_{arch}", ok, f"rc={p.returncode} err={p.stderr!r}")


def case_archive_member_satisfaction():
    """Once an extracted member supplies a symbol, skip another provider."""
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_ar_need_") as work:
        root = Path(work)
        files = {
            "main": "int first(void), second(void); int main(void) { return first() + second() != 42; }\n",
            "first": "int shared(void); int first(void) { return shared(); }\n",
            "second": "int shared(void); int second(void) { return shared(); }\n",
            "shared": "int shared(void) { return 21; }\n",
            "required": "int shared(void) { return 22; } int second(void) { return 22; }\n",
        }
        objs = {}
        for name, body in files.items():
            cf, of = root / f"{name}.c", root / f"{name}.o"
            cf.write_text(body)
            p = subprocess.run(["gcc", "-c", str(cf), "-o", str(of)], capture_output=True, text=True)
            if p.returncode:
                check("archive_member_satisfaction_setup", False, p.stderr)
                return
            objs[name] = str(of)
        for name, members in (("first", ("first", "shared")), ("second", ("second", "shared")),
                              ("required", ("required",))):
            ok, err = make_archive(str(root / f"{name}.a"), [objs[m] for m in members])
            if not ok:
                check("archive_member_satisfaction_setup", False, err)
                return
        first, second, required = (str(root / f"{n}.a") for n in ("first", "second", "required"))
        inputs = (objs["main"], first, second)
        own, own_err = link_own(work, inputs)
        system, sys_err = link_system(work, inputs)
        check("archive_member_satisfaction", bool(own and system and run_exe(own) == run_exe(system) == (0, "")),
              own_err or sys_err)
        inputs = (objs["main"], first, required)
        own, own_err = link_own(work, inputs)
        system, sys_err = link_system(work, inputs)
        check("archive_member_required_duplicate",
              not own and not system and all("multiple definition" in e and "shared" in e
                                             for e in (own_err, sys_err)), own_err or sys_err)


def case_archive_identity():
    """Logical repeats, aliases, and real link conflicts stay distinct."""
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_ar_id_") as work:
        root = Path(work)
        files = {
            "only": "int answer(void); int main(void) { return answer() != 42; }\n",
            "both": "int answer(void); int other(void); int main(void) { return answer() != other(); }\n",
            "one": "int clash(void) { return 1; } int answer(void) { return 42; }\n",
            "two": "int clash(void) { return 2; } int other(void) { return 42; }\n",
        }
        for name, body in files.items():
            cf, of = root / f"{name}.c", root / f"{name}.o"
            cf.write_text(body)
            rc, _, err = zc(["-c", str(cf), "-o", str(of)])
            if rc:
                check("archive_identity_setup", False, err)
                return
        lib, distinct, symlink = root / "first.a", root / "distinct.a", root / "alias.a"
        for archive, member in ((lib, "one"), (distinct, "two")):
            ok, err = make_archive(str(archive), [str(root / f"{member}.o")])
            if not ok:
                check("archive_identity_setup", False, err)
                return
        symlink.symlink_to(lib.name)
        relative_spelling = work + "/./" + lib.name
        for case, repeated in (("exact", str(lib)), ("path_spelling", relative_spelling),
                               ("symlink", str(symlink))):
            inputs = [str(root / "only.o"), str(lib), repeated]
            own, own_err = link_own(work, inputs)
            system, sys_err = link_system(work, inputs)
            passed = own and system and run_exe(own) == run_exe(system) == (0, "")
            check(f"archive_identity_{case}", bool(passed), own_err or sys_err)
        inputs = [str(root / "both.o"), str(lib), str(distinct)]
        own, own_err = link_own(work, inputs)
        system, sys_err = link_system(work, inputs)
        check("archive_identity_distinct_conflict",
              not own and not system and "multiple definition" in own_err and "multiple definition" in sys_err,
              own_err or sys_err)


def case_ar_tests():
    """Test native ar writer and reader functionality."""
    with tempfile.TemporaryDirectory(prefix="zerocc_t2_ar_") as work:
        src1 = os.path.join(work, "short.c")
        src2 = os.path.join(work, "a_member_with_a_very_long_name.c")
        with open(src1, "w") as f:
            f.write("int short_fn(void) { return 10; }\n")
        with open(src2, "w") as f:
            f.write("int long_named_fn(void) { return 20; }\n")
        o1 = os.path.join(work, "short.o")
        o2 = os.path.join(work, "a_member_with_a_very_long_name.o")
        rc1, _, _ = zc(["-c", src1, "-o", o1])
        rc2, _, _ = zc(["-c", src2, "-o", o2])
        if rc1 != 0 or rc2 != 0:
            check("ar_writer_compile", False, "failed to compile test objects")
            return
        lib = os.path.join(work, "testlib.a")
        # 1. Create archive with rcs
        ok, err = make_archive(lib, [o1, o2])
        check("ar_writer_create", ok, err)

        # 2. Table of contents with `zerocc --ar t`
        rc, out, err = zc(["--ar", "t", lib])
        lines = [line.strip() for line in out.strip().splitlines() if line.strip()]
        ok_toc = (rc == 0 and "short.o" in lines and "a_member_with_a_very_long_name.o" in lines)
        check("ar_writer_toc", ok_toc, f"toc={lines!r}")

        # 3. Differential with system ar (if present)
        if not skip_missing("ar_writer_sys_ar_diff", "ar"):
            p = subprocess.run(["ar", "t", lib], capture_output=True, text=True)
            sys_lines = [line.strip() for line in p.stdout.strip().splitlines() if line.strip()]
            check("ar_writer_sys_ar_diff", p.returncode == 0 and sys_lines == lines,
                  f"sys={sys_lines!r} vs zc={lines!r}")

        # 4. Extract with `zerocc --ar x`
        extdir = os.path.join(work, "ext")
        os.makedirs(extdir, exist_ok=True)
        ext_lib = os.path.join(extdir, "testlib.a")
        shutil.copyfile(lib, ext_lib)
        cwd = os.getcwd()
        try:
            os.chdir(extdir)
            rc, out, err = zc(["--ar", "x", "testlib.a"])
            ext_ok = (rc == 0 and os.path.exists("short.o") and
                      os.path.exists("a_member_with_a_very_long_name.o"))
            check("ar_writer_extract", ext_ok, f"rc={rc} err={err}")
        finally:
            os.chdir(cwd)

        # 5. Link against the created archive with host gcc
        main_c = os.path.join(work, "main.c")
        with open(main_c, "w") as f:
            f.write("extern int short_fn(void); extern int long_named_fn(void);\n"
                    "int main(void) { return short_fn() + long_named_fn() - 30; }\n")
        exe_gcc = os.path.join(work, "app_gcc")
        p = subprocess.run(["gcc", main_c, lib, "-o", exe_gcc], capture_output=True, text=True)
        if p.returncode == 0:
            prun = subprocess.run([exe_gcc], capture_output=True, text=True)
            check("ar_writer_gcc_link", prun.returncode == 0, f"rc={prun.returncode}")
        else:
            check("ar_writer_gcc_link", False, p.stderr.strip())

        # 6. Link against the created archive with zerocc --zerocc-link
        exe_own = os.path.join(work, "app_own")
        rc, out, err = zc([main_c, lib, "--zerocc-link", "-o", exe_own])
        if rc == 0:
            prun = subprocess.run([exe_own], capture_output=True, text=True)
            check("ar_writer_own_link", prun.returncode == 0, f"rc={prun.returncode}")
        else:
            check("ar_writer_own_link", False, err.strip())


def leak_link_run(work, source, isa, flag=True):
    """Compile `source` for `isa` (None = x86-64 native), own-link it with
    -fsanitize=leak when flag=True, and run it (qemu when cross).
    Returns (rc, stdout, stderr)."""
    target = ["--target", isa] if isa else []
    stem = source[:-2]
    o = os.path.join(work, stem + ".o")
    rc, out, err = zc(target + ["-c", src(source), "-o", o])
    if rc != 0:
        raise RuntimeError(f"compile {source} failed: {err}")
    exe = os.path.join(work, stem + ("_leak" if flag else "_plain"))
    args = target + [o]
    if flag:
        args.append("-fsanitize=leak")
    rc, out, err = zc(args + ["--zerocc-link", "-o", exe])
    if rc != 0:
        raise RuntimeError(f"link {source} failed: {err}")
    qemu = {"aarch64": "qemu-aarch64-static",
            "riscv64": "qemu-riscv64-static",
            "riscv32": "qemu-riscv32-static"}.get(isa)
    p = subprocess.run([qemu, exe] if qemu else [exe],
                       capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout, p.stderr


def case_leak_report():
    """-fsanitize=leak (Sprint 169): freestanding atexit leak report on the
    zero_rt heap, all 4 ISAs. Run-only (no musl differential - a
    system-linked program's allocator cannot be inspected): the report
    fires with exit 23 on a leak, stays silent on clean programs, respects
    zeroc_rt_leak_ignore, and never masks a non-zero program exit status.
    The no-flag control proves the report is gated, not unconditional."""
    for label, isa in (("x64", None), ("a64", "aarch64"),
                       ("rv64", "riscv64"), ("rv32", "riscv32")):
        qemu = {"aarch64": "qemu-aarch64-static",
                "riscv64": "qemu-riscv64-static",
                "riscv32": "qemu-riscv32-static"}.get(isa)
        if qemu and skip_missing(f"leak_{label}", qemu):
            continue
        ok, detail = True, ""
        with tempfile.TemporaryDirectory(prefix="zerocc_t2_leak_") as work:
            try:
                # 1. leak -> exit 23 + report naming the block
                rc, out, err = leak_link_run(work, "leak_leaks.c", isa, True)
                if rc != 23 or "zerocc: leak:" not in err \
                        or "1 block(s), 64 byte(s)" not in err:
                    ok, detail = False, f"leaks: rc={rc} err={err!r}"
                # 2. all freed -> exit 0, silent
                rc, out, err = leak_link_run(work, "leak_clean.c", isa, True)
                if rc != 0 or "zerocc: leak:" in err:
                    ok, detail = False, f"clean: rc={rc} err={err!r}"
                # 3. intentionally-resident block ignored -> exit 0, silent
                rc, out, err = leak_link_run(work, "leak_ignore.c", isa, True)
                if rc != 0 or "zerocc: leak:" in err:
                    ok, detail = False, f"ignore: rc={rc} err={err!r}"
                # 4. leak + return 7 -> exit 7 kept, report still fires
                rc, out, err = leak_link_run(work, "leak_status.c", isa, True)
                if rc != 7 or "zerocc: leak:" not in err:
                    ok, detail = False, f"status: rc={rc} err={err!r}"
                # 5. control: same leak without the flag -> exit 0, silent
                rc, out, err = leak_link_run(work, "leak_leaks.c", isa, False)
                if rc != 0 or "zerocc: leak:" in err:
                    ok, detail = False, f"noflag: rc={rc} err={err!r}"
            except RuntimeError as e:
                ok, detail = False, str(e)
        check(f"leak_{label}", ok, detail)


def case_gc_sections_tests():
    # 1. gc_dead_func: unused function in separate section is discarded
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        d = os.path.join(td, "dead.c")
        with open(m, "w") as f:
            f.write("int live_func(void); int main(void) { return live_func() - 42; }\n")
        with open(d, "w") as f:
            f.write("int live_func(void) { return 42; }\nvoid never_called(void) { extern void undefined_symbol(void); undefined_symbol(); }\n")
        mo = os.path.join(td, "main.o")
        do = os.path.join(td, "dead.o")
        exe = os.path.join(td, "app")
        subprocess.run([BIN, "-S", "-ffunction-sections", m, "-o", os.path.join(td, "main.s")], check=True)
        subprocess.run([BIN, "-S", "-ffunction-sections", d, "-o", os.path.join(td, "dead.s")], check=True)
        subprocess.run(["gcc", "-c", os.path.join(td, "main.s"), "-o", mo], check=True)
        subprocess.run(["gcc", "-c", os.path.join(td, "dead.s"), "-o", do], check=True)

        # Linking without GC should fail due to undefined_symbol
        p_no = subprocess.run([BIN, "--zerocc-link", mo, do, "-o", exe], capture_output=True, text=True)
        # Linking with --gc-sections should succeed and strip never_called
        p_gc = subprocess.run([BIN, "--zerocc-link", "--gc-sections", "--print-gc-sections", mo, do, "-o", exe], capture_output=True, text=True)
        pe = subprocess.run([exe], capture_output=True)
        psym = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)

        ok = (p_no.returncode != 0 and p_gc.returncode == 0 and pe.returncode == 0 and
              "never_called" not in psym.stdout and "live_func" in psym.stdout and
              "removing unused section '.text.never_called'" in p_gc.stdout)
        check("gc_dead_func", ok)

    # 2. gc_dead_data: unused data & bss in separate sections are discarded
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        d = os.path.join(td, "data.c")
        with open(m, "w") as f:
            f.write("extern int live_var; int main(void) { return live_var - 123; }\n")
        with open(d, "w") as f:
            f.write("int live_var = 123;\nint dead_var = 456;\nint dead_bss[100];\n")
        mo = os.path.join(td, "main.o")
        do = os.path.join(td, "data.o")
        exe = os.path.join(td, "app")
        subprocess.run([BIN, "-S", "-fdata-sections", m, "-o", os.path.join(td, "main.s")], check=True)
        subprocess.run([BIN, "-S", "-fdata-sections", d, "-o", os.path.join(td, "data.s")], check=True)
        subprocess.run(["gcc", "-c", os.path.join(td, "main.s"), "-o", mo], check=True)
        subprocess.run(["gcc", "-c", os.path.join(td, "data.s"), "-o", do], check=True)

        p = subprocess.run([BIN, "--zerocc-link", "--gc-sections", "--print-gc-sections", mo, do, "-o", exe], capture_output=True, text=True)
        pe = subprocess.run([exe], capture_output=True)
        psym = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)

        ok = (p.returncode == 0 and pe.returncode == 0 and
              "dead_var" not in psym.stdout and "dead_bss" not in psym.stdout and
              "live_var" in psym.stdout and
              "removing unused section '.data.dead_var'" in p.stdout and
              "removing unused section '.bss.dead_bss'" in p.stdout)
        check("gc_dead_data", ok)

    # 3. gc_keep_directive: KEEP(*(pattern)) in linker script preserves unreferenced section
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        ld = os.path.join(td, "script.ld")
        with open(m, "w") as f:
            f.write('__attribute__((section(".keep_table"))) const int my_vector[4] = {1, 2, 3, 4};\n'
                    '__attribute__((section(".drop_table"))) const int unused_vector[4] = {5, 6, 7, 8};\n'
                    'int main(void) { return 0; }\n')
        with open(ld, "w") as f:
            f.write('MEMORY {\n  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 256K\n  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K\n}\n'
                    'ENTRY(main)\nSECTIONS {\n  .text : {\n    KEEP(*(.keep_table))\n    *(.text*)\n  } > FLASH\n}\n')
        mo = os.path.join(td, "main.o")
        exe = os.path.join(td, "app")
        subprocess.run([BIN, "-S", m, "-o", os.path.join(td, "main.s")], check=True)
        subprocess.run(["gcc", "-c", os.path.join(td, "main.s"), "-o", mo], check=True)

        p = subprocess.run([BIN, "--baremetal", "-T", ld, "--zerocc-link", "--gc-sections", "--print-gc-sections", mo, "-o", exe], capture_output=True, text=True)
        psym = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)

        ok = (p.returncode == 0 and
              "my_vector" in psym.stdout and
              "unused_vector" not in psym.stdout and
              "removing unused section '.drop_table'" in p.stdout)
        check("gc_keep_directive", ok)

    # 4. gc_direct_elf_func: direct ELF object emission (-c -ffunction-sections)
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        d = os.path.join(td, "dead.c")
        with open(m, "w") as f:
            f.write("int live_func(void); int main(void) { return live_func() - 42; }\n")
        with open(d, "w") as f:
            f.write("int live_func(void) { return 42; }\nvoid never_called(void) { extern void undefined_symbol(void); undefined_symbol(); }\n")
        mo = os.path.join(td, "main.o")
        do = os.path.join(td, "dead.o")
        exe = os.path.join(td, "app")
        subprocess.run([BIN, "-c", "-ffunction-sections", m, "-o", mo], check=True)
        subprocess.run([BIN, "-c", "-ffunction-sections", d, "-o", do], check=True)

        p_no = subprocess.run([BIN, "--zerocc-link", mo, do, "-o", exe], capture_output=True, text=True)
        p_gc = subprocess.run([BIN, "--zerocc-link", "--gc-sections", "--print-gc-sections", mo, do, "-o", exe], capture_output=True, text=True)
        pe = subprocess.run([exe], capture_output=True)
        psym = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)

        ok = (p_no.returncode != 0 and p_gc.returncode == 0 and pe.returncode == 0 and
              "never_called" not in psym.stdout and "live_func" in psym.stdout and
              "removing unused section '.text.never_called'" in p_gc.stdout)
        check("gc_direct_elf_func", ok)

    # 5. gc_direct_elf_data: direct ELF object emission (-c -fdata-sections)
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        d = os.path.join(td, "data.c")
        with open(m, "w") as f:
            f.write("extern int live_var; int main(void) { return live_var - 123; }\n")
        with open(d, "w") as f:
            f.write("int live_var = 123;\nint dead_var = 456;\nint dead_bss[100];\nconst int dead_ro = 789;\n")
        mo = os.path.join(td, "main.o")
        do = os.path.join(td, "data.o")
        exe = os.path.join(td, "app")
        subprocess.run([BIN, "-c", "-fdata-sections", m, "-o", mo], check=True)
        subprocess.run([BIN, "-c", "-fdata-sections", d, "-o", do], check=True)

        p = subprocess.run([BIN, "--zerocc-link", "--gc-sections", "--print-gc-sections", mo, do, "-o", exe], capture_output=True, text=True)
        pe = subprocess.run([exe], capture_output=True)
        psym = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)

        ok = (p.returncode == 0 and pe.returncode == 0 and
              "dead_var" not in psym.stdout and "dead_bss" not in psym.stdout and
              "dead_ro" not in psym.stdout and "live_var" in psym.stdout and
              "removing unused section '.data.dead_var'" in p.stdout and
              "removing unused section '.bss.dead_bss'" in p.stdout and
              "removing unused section '.rodata.dead_ro'" in p.stdout)
        check("gc_direct_elf_data", ok)

    # 6. gc_entry_and_undefined: -e <entry> and -u <sym> root preservation
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        with open(m, "w") as f:
            f.write("int custom_entry(void) { return 0; }\nint unused1(void) { return 1; }\nint kept_by_u(void) { return 2; }\n")
        mo = os.path.join(td, "main.o")
        exe = os.path.join(td, "app")
        subprocess.run([BIN, "-c", "-ffunction-sections", m, "-o", mo], check=True)

        p_gc = subprocess.run([BIN, "--zerocc-link", "--baremetal", "--no-zerocc-rt",
                               "-e", "custom_entry", "-u", "kept_by_u",
                               "--gc-sections", "--print-gc-sections", mo, "-o", exe],
                              capture_output=True, text=True)
        psym = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)
        phead = subprocess.run(["readelf", "-h", exe], capture_output=True, text=True)

        ok = (p_gc.returncode == 0 and
              "custom_entry" in psym.stdout and
              "kept_by_u" in psym.stdout and
              "unused1" not in psym.stdout and
              "removing unused section '.text.unused1'" in p_gc.stdout and
              "Entry point address:               0x400000" in phead.stdout)
        check("gc_entry_and_undefined", ok)


def case_lto_fat_tests():
    with tempfile.TemporaryDirectory() as td:
        m = os.path.join(td, "main.c")
        l1 = os.path.join(td, "lib1.c")
        l2 = os.path.join(td, "lib2.c")
        ext = os.path.join(td, "ext.c")

        with open(m, "w") as f:
            f.write(
                "int inline_mul(int x, int y);\n"
                "int ar_secret(void);\n"
                "int call_ext(int v);\n"
                "int main(void) {\n"
                "    return (inline_mul(4, 5) + ar_secret() + call_ext(3) == 73) ? 0 : 1;\n"
                "}\n"
            )
        with open(l1, "w") as f:
            f.write(
                "int dead_obj1_global = 55;\n"
                "int dead_obj1_fn(void) { return dead_obj1_global; }\n"
                "int inline_mul(int x, int y) { return x * y; }\n"
                "int callback_in_lto(int x) { return x + 7; }\n"
            )
        with open(l2, "w") as f:
            f.write(
                "static const int AR_CONST = 40;\n"
                "int dead_ar_global = 88;\n"
                "int dead_ar_fn(void) { return dead_ar_global; }\n"
                "int ar_secret(void) { return AR_CONST; }\n"
            )
        with open(ext, "w") as f:
            f.write(
                "int callback_in_lto(int x);\n"
                "int call_ext(int v) { return callback_in_lto(v + 3); }\n"
            )

        mo = os.path.join(td, "main.o")
        l1o = os.path.join(td, "lib1.o")
        l2o = os.path.join(td, "lib2.o")
        exto = os.path.join(td, "ext.o")
        liba = os.path.join(td, "libfat.a")
        exe = os.path.join(td, "lto_app")

        subprocess.run([BIN, "-flto", "-O1", "-c", m, "-o", mo], check=True)
        subprocess.run([BIN, "-flto", "-O1", "-c", l1, "-o", l1o], check=True)
        subprocess.run([BIN, "-flto", "-O1", "-c", l2, "-o", l2o], check=True)
        subprocess.run([BIN, "-O1", "-c", ext, "-o", exto], check=True)

        sec_p = subprocess.run(["readelf", "-S", l1o], capture_output=True, text=True)
        has_fat_sec = ".zc.lto" in sec_p.stdout
        check("lto_fat_section_present", has_fat_sec, sec_p.stdout)

        subprocess.run([BIN, "--ar", "rcs", liba, l2o], check=True)
        lp = subprocess.run([BIN, "-flto", "-O1", "--zerocc-link", mo, l1o, liba, exto, "-o", exe],
                            capture_output=True, text=True)
        run_ok = False
        syms_ok = False
        if lp.returncode == 0:
            rp, _ = run_exe(exe)
            sp = subprocess.run(["readelf", "-s", exe], capture_output=True, text=True)
            syms_ok = ("dead_obj1_fn" not in sp.stdout and
                       "dead_obj1_global" not in sp.stdout and
                       "dead_ar_fn" not in sp.stdout and
                       "dead_ar_global" not in sp.stdout and
                       "inline_mul" not in sp.stdout)
            run_ok = (rp == 0)
        check("lto_fat_archive_own_link", lp.returncode == 0 and run_ok and syms_ok,
              f"rc={lp.returncode} run_ok={run_ok} syms_ok={syms_ok} err={lp.stderr!r}")


def case_static_pie_no_runtime():
    """Both sides of the startup branch, without zero_rt pulling in relocations."""
    for label, have_reloc in (("empty", False), ("nonempty", True)):
        name = f"pie_no_rt_{label}"
        with tempfile.TemporaryDirectory(prefix=f"zerocc_{name}_") as work:
            obj, = compile_objs(work, [f"{name}.c"])
            exe = os.path.join(work, name)
            rc, _, err = zc(["--zerocc-link-pie", "--no-zerocc-rt", obj, "-o", exe])
            if rc != 0:
                check(name, False, f"PIE link failed: {err.strip()}")
                continue
            elf_type = int.from_bytes(Path(exe).read_bytes()[16:18], "little")
            relocs = subprocess.run(["readelf", "-Wr", exe], capture_output=True, text=True)
            has_relative = "R_X86_64_RELATIVE" in relocs.stdout
            status, out = run_exe(exe)
            check(name, elf_type == 3 and relocs.returncode == 0 and
                  has_relative == have_reloc and (status, out) == (37, ""),
                  f"e_type={elf_type}, readelf rc={relocs.returncode}, "
                  f"relative={has_relative}, run rc={status}, out={out!r}")


def case_partial_link():
    """No toolchain at -r time; inspect relocatable metadata and final-link both ways."""
    with tempfile.TemporaryDirectory(prefix="zerocc_partial_") as work:
        folder = Path(work)

        def compile_c(name, source, *opts, own=False):
            c = folder / (name + ".c")
            c.write_text(source + "\n")
            compiler = [BIN] if own else ["gcc", "-fno-pie", "-fcf-protection=none"]
            subprocess.run(compiler + list(opts) + ["-c", c.name, "-o", name + ".o"],
                           cwd=folder, check=True, capture_output=True, text=True)
            return name + ".o"

        def partial(*args):
            return subprocess.run([BIN, *args], cwd=folder, env={"PATH": "/nonexistent"},
                                  capture_output=True, text=True, timeout=30)

        # Two separate GCC objects give us independent .text/.data section
        # symbols and .eh_frame relocations; a third input uses the raw emitter.
        a = compile_c("part_a", """
            static int local = 5;
            extern int b(void);
            extern int later(void) __attribute__((visibility("hidden")));
            extern int missing(void) __attribute__((weak));
            __attribute__((weak)) int choice(void) { return -1; }
            int a(void) { return b() + local + choice() + later() + (missing != 0); }
        """)
        b = compile_c("part_b", """
            static _Alignas(64) int local = 8;
            static _Alignas(128) volatile int scratch[4];
            int b(void) { return local + scratch[0] + (((unsigned long)&local & 63) != 0)
                                 + (((unsigned long)scratch & 127) != 0); }
            int choice(void) { return 13; }
        """)
        c = compile_c("part_c", "extern int a(void); int main(void) { return a() != 47; }", own=True)
        later = compile_c("later", "int later(void) { return 21; }", own=True)
        p = partial(a, "-r", "--zerocc-link", b, c, "-o", "joined.o")
        check("partial-empty-path", p.returncode == 0, p.stderr)
        if p.returncode:
            return
        elf = (folder / "joined.o").read_bytes()
        header = struct.unpack_from("<16sHHIQQQIHHHHHH", elf)
        check("partial-elf-header", header[0][:7] == b"\x7fELF\x02\x01\x01" and
              header[1:6] == (1, 62, 1, 0, 0) and header[10] == 0 and header[6] % 8 == 0)
        sections = [struct.unpack_from("<IIQQQQIIQQ", elf, header[6] + i * header[11])
                    for i in range(header[12])]
        names = sections[header[13]]

        def name(offset, table):
            at = table[4] + offset
            return elf[at:elf.index(b"\0", at)].decode()

        by_name = {name(s[0], names): (i, s) for i, s in enumerate(sections)}
        comment = by_name[".comment"][1]
        check("partial-section-metadata", by_name[".data"][1][8] == 64 and
              by_name[".bss"][1][1] == 8 and by_name[".bss"][1][8] == 128 and
              comment[2] == 0x30 and comment[9] == 1 and by_name[".note.GNU-stack"][1][2] == 0)
        sym_index, sym = by_name[".symtab"]
        symbols = [struct.unpack_from("<IBBHQQ", elf, i)
                   for i in range(sym[4], sym[4] + sym[5], sym[9])]
        syms = [(name(s[0], sections[sym[6]]), s) for s in symbols]
        local_values = sorted(s[4] for n, s in syms if n == "local")
        pending = {n: s for n, s in syms if n in ("later", "missing", "choice")}
        check("partial-symbol-resolution", local_values == [0, 64] and
              (pending["later"][2], pending["later"][3]) == (2, 0) and
              pending["missing"][1] >> 4 == 2 and pending["missing"][3] == 0 and
              pending["choice"][1] >> 4 == 1 and pending["choice"][3] != 0)
        rela = by_name[".rela.eh_frame"][1]
        records = [struct.unpack_from("<QQq", elf, i)
                   for i in range(rela[4], rela[4] + rela[5], rela[9])]
        text_index = by_name[".text"][0]
        text_addends = [add for _, info, add in records
                        if symbols[info >> 32][1] == 3 and symbols[info >> 32][3] == text_index]
        check("partial-section-rela-remap", rela[6] == sym_index and rela[7] == by_name[".eh_frame"][0] and
              len(text_addends) == 4 and text_addends[0] == 0 and min(text_addends[1:]) > 0)
        p = partial("-r", "joined.o", later)
        check("partial-chained-default-output", p.returncode == 0 and (folder / "a.out").exists(), p.stderr)
        if not p.returncode:
            (folder / "a.out").rename(folder / "chained.o")
            own = partial("--zerocc-link", "chained.o", "-o", "own")
            system = subprocess.run(["gcc", "-no-pie", "chained.o", "-o", "system"], cwd=folder,
                                 capture_output=True, text=True)
            check("partial-own-final", own.returncode == 0 and run_exe(str(folder / "own")) == (0, ""), own.stderr)
            check("partial-gnu-final", system.returncode == 0 and run_exe(str(folder / "system")) == (0, ""), system.stderr)

        stack = compile_c("stack", "int stack_test(void) { return 0; }", "-Wa,--execstack")
        p = partial("-r", a, stack, "-o", "stack-marked.o")
        flags = subprocess.run(["readelf", "-SW", "stack-marked.o"], cwd=folder,
                               capture_output=True, text=True)
        check("partial-executable-stack-marker", p.returncode == 0 and flags.returncode == 0 and
              any(".note.GNU-stack" in line and "X" in line.split() for line in flags.stdout.splitlines()),
              p.stderr or flags.stderr)
        group = folder / "group.s"
        group.write_text('.section .text.grouped,"axG",@progbits,grouped,comdat\n'
                         '.global grouped\ngrouped: ret\n')
        subprocess.run(["gcc", "-fcf-protection=none", "-c", group.name, "-o", "group.o"],
                       cwd=folder, check=True, capture_output=True, text=True)
        tls = compile_c("tls", "_Thread_local int tls = 13;")
        common = compile_c("common", "int tentative;", "-fcommon")
        # GNU property notes merge like GNU ld -r (Sprint 1279): ordinary
        # GCC objects carry one by default, so rejecting it broke the
        # nightly partial-empty-path case. Hand-written notes keep the
        # property values exact on any host GCC -- but only if the
        # assembler does not inject its own: the Bootlin gas defaults
        # -mx86-used-note=yes and adds a USED-property note to every
        # object (including the note-less prop_plain), so the merged
        # output correctly kept a note and partial-property-dropped
        # failed in nightly (Sprint 1439; GNU ld -r agreed with the
        # own linker on those inputs). Suppress the injected note.
        def property_obj(name, props):
            desc = b"".join(struct.pack("<III", t, 4, v) + b"\0" * 4 for t, v in props)
            note = struct.pack("<III", 4, len(desc), 5) + b"GNU\0" + desc
            lines = []
            if props:
                lines = ['.section .note.gnu.property,"a",@note', ".align 8"]
                lines += [".long 0x%08x" % struct.unpack("<I", note[i:i + 4])[0]
                          for i in range(0, len(note), 4)]
            lines += [".text", ".globl " + name, name + ": ret",
                      '.section .note.GNU-stack,"",@progbits']
            (folder / (name + ".s")).write_text("\n".join(lines) + "\n")
            subprocess.run(["gcc", "-fcf-protection=none", "-Wa,-mx86-used-note=no",
                            "-c", name + ".s", "-o", name + ".o"],
                           cwd=folder, check=True, capture_output=True, text=True)
            return name + ".o"

        def note_text(obj):
            return subprocess.run(["readelf", "-nW", obj], cwd=folder,
                                  capture_output=True, text=True).stdout

        feature_and = 0xC0000002
        isa_used = 0xC0010002
        isa_needed = 0xC0008002
        full = property_obj("prop_full", [(feature_and, 3)])
        branch = property_obj("prop_branch", [(feature_and, 1)])
        plain = property_obj("prop_plain", [])
        p = partial("-r", full, branch, "-o", "prop-merged.o")
        merged = note_text("prop-merged.o") if p.returncode == 0 else ""
        check("partial-property-merged", p.returncode == 0 and "IBT" in merged
              and "SHSTK" not in merged, p.stderr or merged)
        p = partial("-r", full, plain, "-o", "prop-dropped.o")
        sections = subprocess.run(["readelf", "-SW", "prop-dropped.o"], cwd=folder,
                                  capture_output=True, text=True).stdout \
            if p.returncode == 0 else ""
        check("partial-property-dropped", p.returncode == 0
              and ".note.gnu.property" not in sections, p.stderr or sections)
        used_v3 = property_obj("prop_used_v3", [(isa_used, 4)])
        used_v2 = property_obj("prop_used_v2", [(isa_used, 2)])
        p = partial("-r", used_v3, used_v2, "-o", "prop-used.o")
        merged = note_text("prop-used.o") if p.returncode == 0 else ""
        check("partial-property-isa-used", p.returncode == 0
              and "x86-64-v2" in merged and "x86-64-v3" in merged, p.stderr or merged)
        needed = property_obj("prop_needed", [(isa_needed, 2)])
        p = partial("-r", needed, plain, "-o", "prop-needed.o")
        merged = note_text("prop-needed.o") if p.returncode == 0 else ""
        check("partial-property-isa-needed", p.returncode == 0
              and "x86-64-v2" in merged, p.stderr or merged)
        unknown = property_obj("prop_unknown", [(0xC0000099, 1)])
        cross = folder / "foreign.o"
        rc, _, err = zc(["--target", "aarch64", "-c", str(folder / "later.c"), "-o", str(cross)])
        check("partial-cross-fixture", rc == 0, err)
        ok, err = make_archive(str(folder / "reject.a"), [str(folder / a)])
        check("partial-archive-fixture", ok, err)
        (folder / "broken.o").write_bytes(b"not an ELF object")
        for label, args, diagnostic in (
            ("duplicate", (b, b), "multiple strong definitions"),
            ("archive", ("reject.a",), "direct .o inputs"),
            ("script", (a, "-T", "link.ld"), "direct .o inputs"),
            ("source", (a, "part_a.c"), "direct .o inputs"),
            ("mode", (a, "-c"), "direct .o inputs"),
            ("cross", (cross.name,), "x86-64 ELF64"),
            ("common", (common,), "COMMON symbol"),
            ("tls", (tls,), "unsupported section flags"),
            ("group", ("group.o",), "unsupported section type"),
            ("property", (unknown,), "unsupported GNU property type"),
            ("malformed", ("broken.o",), "cannot load relocatable input"),
        ):
            p = partial("-r", *args, "-o", "failed.o")
            check("partial-reject-" + label, p.returncode == 1 and diagnostic in p.stderr and
                  not (folder / "failed.o").exists(), p.stderr)


def case_hosted_t_script():
    # Sprint 1003: hosted --zerocc-link -T with a canonical SECTIONS
    # script must keep the hosted runtime/stub (was: -T implied
    # baremetal, binary segfaulted at startup).
    with tempfile.TemporaryDirectory(prefix="zerocc_hosted_t_") as work:
        exe = os.path.join(work, "app")
        rc, _, err = zc(["--zerocc-link", "-T", src("hosted_t_script.ld"),
                         src("hosted_t_script.c"), "-o", exe])
        if rc != 0:
            check("hosted_t_script", False, f"link failed: {err.strip()}")
            return
        code, out = run_exe(exe)
        check("hosted_t_script",
              code == 0 and "hello data 5 bss 0 sym 0x1234" in out,
              f"rc={code} out={out.strip()!r}")


def case_align8192():
    # Sprint 1442: alignment above page size.  An 8192-aligned .bss
    # with empty .data was placed at page alignment only (EXEC and
    # PIE), and an _Alignas(8192) SHN_COMMON was capped to alignment
    # 8; both returned rc13 where GCC returns 42.
    with tempfile.TemporaryDirectory(prefix="zerocc_align8192_") as work:
        def gcc_obj(source, obj, flags=()):
            p = subprocess.run(["gcc", "-c", *flags, src(source), "-o", obj],
                               capture_output=True, text=True)
            return p.returncode == 0, p.stderr

        main_o = os.path.join(work, "bss_main.o")
        buf_o = os.path.join(work, "bss_buf.o")
        rc, _, err = zc(["-c", src("bss_align8192_main.c"), "-o", main_o])
        ok, gerr = gcc_obj("bss_align8192_buf.c", buf_o)
        if rc != 0 or not ok:
            check("bss_align8192", False, f"compile failed: {err} {gerr}")
            return
        for label, flag in (("bss_align8192", "--zerocc-link"),
                            ("bss_align8192_pie", "--zerocc-link-pie")):
            exe = os.path.join(work, label)
            rc, _, err = zc([flag, "--no-zerocc-rt", main_o, buf_o,
                             "-o", exe])
            if rc != 0:
                check(label, False, f"link failed: {err.strip()}")
                continue
            code, _ = run_exe(exe)
            check(label, code == 42, f"rc={code} (want 42)")

        main_o = os.path.join(work, "common_main.o")
        buf_o = os.path.join(work, "common_buf.o")
        rc, _, err = zc(["-c", src("common_align8192_main.c"), "-o", main_o])
        ok, gerr = gcc_obj("common_align8192_buf.c", buf_o, ("-fcommon",))
        if rc != 0 or not ok:
            check("common_align8192", False, f"compile failed: {err} {gerr}")
            return
        exe = os.path.join(work, "common_app")
        rc, _, err = zc(["--zerocc-link", "--no-zerocc-rt", main_o, buf_o,
                         "-o", exe])
        if rc != 0:
            check("common_align8192", False, f"link failed: {err.strip()}")
            return
        code, _ = run_exe(exe)
        sexe, serr = link_system(work, [main_o, buf_o], exe="common_sys")
        scode = run_exe(sexe)[0] if sexe else None
        check("common_align8192", code == 42 and scode == 42,
              f"own rc={code} system rc={scode} {serr.strip()} (want 42)")


def case_startup_arrays():
    # Sprint 1443: foreign priority .init_array.NNNNN, .fini_array,
    # and .preinit_array were silently dropped.  GNU order: preinit,
    # init ascending priority, unprioritized, main, atexit, fini
    # reverse.  Differential against a gcc link of the same object.
    expect = ("preinit\ninit50\ninit101\nctor\nmain\n"
              "atexit\nfinidef\nfini101\nfini50\n")
    with tempfile.TemporaryDirectory(prefix="zerocc_startup_") as work:
        obj = os.path.join(work, "startup_arrays.o")
        p = subprocess.run(["gcc", "-c", src("startup_arrays.c"), "-o", obj],
                           capture_output=True, text=True)
        if p.returncode != 0:
            check("startup_arrays", False, f"gcc compile failed: {p.stderr}")
            return
        for label, flags in (("startup_arrays", ()),
                             ("startup_arrays_gc", ("--gc-sections",))):
            exe = os.path.join(work, label)
            rc, _, err = zc(["--zerocc-link", *flags, obj, "-o", exe])
            if rc != 0:
                check(label, False, f"link failed: {err.strip()}")
                continue
            code, out = run_exe(exe)
            check(label, code == 0 and out == expect,
                  f"rc={code} out={out!r}")
        sexe, serr = link_system(work, [obj], exe="startup_sys")
        scode, sout = run_exe(sexe) if sexe else (None, "")
        check("startup_arrays_system", scode == 0 and sout == expect,
              f"rc={scode} out={sout!r} {serr.strip()}")


def case_section_routing():
    # Sprint 1443: NOBITS input into content .data zero-fills (was
    # heap garbage), PROGBITS input into .bss keeps its initializer
    # (was silently dropped), hosted .rodata (NOLOAD) is not loaded
    # (was folded into .bss), and a startup section with mismatched
    # name/type fails loudly instead of dropping its entries.
    asm = """
    .section .bss.progbits,"aw",@progbits
    .globl pbval
    .align 8
pbval: .quad 42
    .section .data.nobits,"aw",@nobits
    .globl nbval
    .align 8
nbval: .skip 64
    .section .data.after,"aw",@progbits
    .globl afterval
    .align 8
afterval: .quad 7
    .text
    .globl main
main:
    cmpq $42,pbval(%rip)
    jne 1f
    cmpq $0,nbval(%rip)
    jne 1f
    cmpq $0,nbval+56(%rip)
    jne 1f
    cmpq $7,afterval(%rip)
    jne 1f
    mov $42,%eax
    ret
1:  mov $13,%eax
    ret
"""
    with tempfile.TemporaryDirectory(prefix="zerocc_routing_") as work:
        asm_path = os.path.join(work, "routing.s")
        Path(asm_path).write_text(asm)
        obj = os.path.join(work, "routing.o")
        p = subprocess.run(["gcc", "-c", asm_path, "-o", obj],
                           capture_output=True, text=True)
        if p.returncode != 0:
            check("section_routing", False, f"assemble failed: {p.stderr}")
            return
        exe = os.path.join(work, "routing_app")
        rc, _, err = zc(["--zerocc-link", "--no-zerocc-rt", obj, "-o", exe])
        code = run_exe(exe)[0] if rc == 0 else None
        sexe, _ = link_system(work, [obj], exe="routing_sys")
        scode = run_exe(sexe)[0] if sexe else None
        check("section_routing", code == 42 and scode == 42,
              f"own rc={code} system rc={scode} {err.strip()} (want 42)")

        # Hosted script .rodata (NOLOAD): ro is not loaded (reads 0),
        # .data/.bss keep their values; the section stays .rodata.
        c_path = os.path.join(work, "noload.c")
        Path(c_path).write_text(
            '__attribute__((section(".rodata"))) const int ro = 7;\n'
            "int dat = 42; int bssv;\n"
            "int main(void) { return (ro == 0 && dat == 42 && bssv == 0)"
            " ? 42 : 13; }\n")
        ld_path = os.path.join(work, "noload.ld")
        Path(ld_path).write_text(
            "SECTIONS {\n .text : { *(.text*) }\n"
            " .rodata (NOLOAD) : { *(.rodata*) }\n"
            " .data : { *(.data*) }\n .bss : { *(.bss*) *(COMMON) }\n}\n")
        exe = os.path.join(work, "noload_app")
        rc, _, err = zc(["--zerocc-link", "-T", ld_path, c_path, "-o", exe])
        code = run_exe(exe)[0] if rc == 0 else None
        check("hosted_rodata_noload", code == 42,
              f"rc={code} {err.strip()} (want 42)")

        # Startup name/type mismatch: INIT_ARRAY type under a foreign
        # name (objcopy rename; gas auto-corrects the type by name).
        bad_obj = os.path.join(work, "bad.o")
        p = subprocess.run(["gcc", "-c", src("startup_arrays.c"),
                            "-o", bad_obj],
                           capture_output=True, text=True)
        if p.returncode == 0:
            p = subprocess.run(
                ["objcopy", "--rename-section",
                 ".init_array.00050=.myinit", bad_obj],
                capture_output=True, text=True)
        if p.returncode != 0:
            check("startup_mismatch", False, f"fixture failed: {p.stderr}")
            return
        rc, _, err = zc(["--zerocc-link", "--no-zerocc-rt", bad_obj,
                         "-o", os.path.join(work, "bad_app")])
        check("startup_mismatch",
              rc != 0 and "mismatched type" in err,
              f"rc={rc} err={err.strip()!r}")


def case_strip_bss_preservation():
    strip = shutil.which("strip")
    if not strip:
        check("strip_bss_preservation", False, "strip not found")
        return

    with tempfile.TemporaryDirectory(prefix="zerocc_bss_strip_") as work:
        obj = os.path.join(work, "bss_strip.o")
        rc, _, err = zc(["-c", src("bss_strip.c"), "-o", obj])
        if rc != 0:
            check("strip_bss_preservation", False, f"compile failed: {err.strip()}")
            return

        own, err = link_own(work, [obj])
        if own is None:
            check("strip_bss_preservation", False, f"own link failed: {err.strip()}")
            return
        own_before = run_exe(own)
        stripped = os.path.join(work, "app_own_stripped")
        shutil.copy2(own, stripped)
        strip_result = subprocess.run([strip, stripped], capture_output=True, text=True)
        own_after = run_exe(stripped) if strip_result.returncode == 0 else None

        gcc_exe = os.path.join(work, "app_gcc")
        gcc_result = subprocess.run(["gcc", "-static", src("bss_strip.c"), "-o", gcc_exe],
                                    capture_output=True, text=True)
        gcc_before = run_exe(gcc_exe) if gcc_result.returncode == 0 else None
        if gcc_before is not None:
            gcc_strip = subprocess.run([strip, gcc_exe], capture_output=True, text=True)
            gcc_after = run_exe(gcc_exe) if gcc_strip.returncode == 0 else None
        else:
            gcc_after = None

        ok = (own_before[0] == 0 and own_after is not None and own_after[0] == 0 and
              gcc_before is not None and gcc_before[0] == 0 and
              gcc_after is not None and gcc_after[0] == 0)
        detail = ""
        if not ok:
            detail = (f"own={own_before[0]}, stripped-own="
                      f"{own_after[0] if own_after else strip_result.returncode}, "
                      f"gcc={gcc_before[0] if gcc_before else gcc_result.returncode}, "
                      f"stripped-gcc={gcc_after[0] if gcc_after else 'unavailable'}")
        check("strip_bss_preservation", ok, detail)


def _arm_got_object(path, count):
    """Synthesize an ELF32 ARM object: _start plus `count` data symbols,
    each referenced by one R_ARM_GOT_BREL relocation in .text."""
    def strs(names):
        blob, off = b"\0", {}
        for n in names:
            off[n] = len(blob)
            blob += n.encode() + b"\0"
        return blob, off
    symnames = ["_start"] + [f"v{i}" for i in range(count)]
    strtab, soff = strs(symnames)
    shnames = [".text", ".data", ".rel.text", ".symtab", ".strtab", ".shstrtab"]
    shstrtab, shoff = strs(shnames)
    text = struct.pack("<II", 0xE3A00000, 0xE12FFF1E) + b"\0\0\0\0" * count
    data = b"".join(struct.pack("<I", i) for i in range(count))
    rel = b"".join(struct.pack("<II", 8 + 4 * i, ((2 + i) << 8) | 26)
                   for i in range(count))
    syms = [struct.pack("<IIIBBH", 0, 0, 0, 0, 0, 0),
            struct.pack("<IIIBBH", soff["_start"], 0, 8, 0x12, 0, 1)]
    syms += [struct.pack("<IIIBBH", soff[f"v{i}"], 4 * i, 4, 0x11, 0, 2)
             for i in range(count)]
    secs = [(".text", 1, 0x6, text, 4, 0, 0, 0),
            (".data", 1, 0x3, data, 4, 0, 0, 0),
            (".rel.text", 9, 0, rel, 4, 4, 1, 8),
            (".symtab", 2, 0, b"".join(syms), 4, 5, 1, 16),
            (".strtab", 3, 0, strtab, 1, 0, 0, 0),
            (".shstrtab", 3, 0, shstrtab, 1, 0, 0, 0)]
    off, blobs, placed = 52, [], []
    for name, typ, flags, blob, al, link, info, ent in secs:
        pad = (-off) % al
        blobs.append(b"\0" * pad)
        off += pad
        placed.append((name, typ, flags, len(blob), al, link, info, ent, off))
        blobs.append(blob)
        off += len(blob)
    eh = struct.pack("<16sHHIIIIIHHHHHH",
                     b"\x7fELF\x01\x01\x01" + b"\0" * 9,
                     1, 40, 1, 0, 0, off, 0x05000000, 52, 0, 0, 40, 7, 6)
    sh = [struct.pack("<IIIIIIIIII", *([0] * 10))]
    for name, typ, flags, size, al, link, info, ent, o in placed:
        sh.append(struct.pack("<IIIIIIIIII", shoff[name], typ, flags, 0, o,
                              size, link, info, al, ent))
    with open(path, "wb") as f:
        f.write(eh + b"".join(blobs) + b"".join(sh))


def case_arm32_got_demand():
    """Sprint 1463: GOT sized from live R_ARM_GOT_BREL demand -- 300
    distinct targets all get slots (old 256 cap wrote offset 0), and a
    link with no GOT use reserves no 1 KiB."""
    with tempfile.TemporaryDirectory(prefix="zc-arm32-got-") as work:
        for count in (300, 0):
            label = f"arm32_got_demand_{count}"
            obj, exe = os.path.join(work, "got.o"), os.path.join(work, "app")
            _arm_got_object(obj, count)
            rc, _, err = zc(["--target", "aarch32", "--zerocc-link",
                             "--no-zerocc-rt", obj, "-o", exe])
            if rc:
                check(label, False, f"link failed: {err.strip()}")
                continue
            with open(exe, "rb") as f:
                img = f.read()
            e_shoff, = struct.unpack_from("<I", img, 32)
            secs = [struct.unpack_from("<IIIIII", img, e_shoff + 40 * i)
                    for i in range(6)]
            text_off, data_addr, data_off, data_size = (
                secs[1][4], secs[2][3], secs[2][4], secs[2][5])
            if count == 0:
                check(label, data_size < 1024,
                      f".data size {data_size} still reserves a GOT")
                continue
            slots = struct.unpack_from(f"<{count}I", img, text_off + 8)
            vals = [struct.unpack_from("<I", img, data_off + s)[0]
                    for s in slots]
            ok = (all(s != 0 for s in slots) and
                  all(v == data_addr + 4 * i for i, v in enumerate(vals)) and
                  data_size == 8 * count)
            check(label, ok,
                  f"zero slots={sum(s == 0 for s in slots)} "
                  f"data_size={data_size}")


def case_arm32_abs32_addend():
    name = "arm32_abs32_addend"
    assembler = shutil.which("arm-linux-gnueabihf-as") or shutil.which("arm-linux-as")
    qemu = shutil.which("qemu-arm-static") or shutil.which("qemu-arm")
    if not assembler or not qemu:
        result(name, "skip", "requires an ARM assembler and qemu-arm")
        return

    with tempfile.TemporaryDirectory(prefix="zc-arm32-abs32-") as work:
        caller, slots, exe = (os.path.join(work, n) for n in ("main.o", "slots.o", "app"))
        for mode in ("rel", "mixed_rel_rela"):
            for gc in (False, True):
                label = f"{name}_{mode}" + ("_gc" if gc else "")
                cdef = ["-DUSE_RELA"] if mode == "mixed_rel_rela" else []
                adef = ["--defsym", "USE_RELA=1"] if cdef else []
                p = subprocess.run([assembler, *adef, "-o", slots,
                                    src("arm32_abs32_addend_neg.s")],
                                   capture_output=True, text=True, timeout=30)
                if p.returncode:
                    check(label, False, f"assemble failed: {p.stderr.strip()}")
                    continue
                target = ["--target", "aarch32"]
                rc, _, err = zc([*target, *cdef, "-O0", "-c",
                                 src("arm32_abs32_addend.c"), "-o", caller])
                if rc:
                    check(label, False, f"compile failed: {err.strip()}")
                    continue
                gc_flags = ["--gc-sections"] if gc else []
                rc, _, err = zc([*target, "--zerocc-link", "--no-zerocc-rt",
                                 *gc_flags, caller, slots, "-o", exe])
                if rc:
                    check(label, False, f"link failed: {err.strip()}")
                    continue
                p = subprocess.run([qemu, exe], capture_output=True, text=True, timeout=30)
                check(label, p.returncode == 0, f"exit={p.returncode} {p.stderr.strip()}")


def case_arm32_float_abi():
    name = "arm32_float_abi"
    gcc = shutil.which("arm-linux-gnueabihf-gcc") or shutil.which("arm-linux-gcc")
    qemu = shutil.which("qemu-arm-static") or shutil.which("qemu-arm")
    if not gcc or not qemu:
        result(name, "skip", "requires ARM cross GCC and qemu-arm")
        return

    with tempfile.TemporaryDirectory(prefix="zc-arm32-float-abi-") as work:
        fixture = src("arm32_float_abi.c")
        inputs = {}
        archives = {}
        for abi in ("hard", "softfp"):
            for role in ("caller", "provider"):
                obj = os.path.join(work, f"{abi}-{role}.o")
                role_flag = ["-DABI_PROVIDER"] if role == "provider" else []
                cmd = [gcc, "-march=armv7-a", "-mfpu=vfpv3-d16", f"-mfloat-abi={abi}",
                       *role_flag, "-O2", "-c", fixture, "-o", obj]
                p = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
                if p.returncode:
                    check(name, False, f"{abi} {role} compile failed: {p.stderr.strip()}")
                    return
                inputs[abi, role] = obj
            archive = os.path.join(work, f"lib{abi}.a")
            ok, err = make_archive(archive, [inputs[abi, "provider"]])
            if not ok:
                check(name, False, f"{abi} archive failed: {err.strip()}")
                return
            archives[abi] = archive

        target = ["--target", "aarch32"]
        untagged = os.path.join(work, "untagged.o")
        rc, _, err = zc([*target, "-DABI_UNTAGGED", "-c", fixture, "-o", untagged])
        if rc:
            check(name, False, f"untagged compile failed: {err.strip()}")
            return

        compatible = os.path.join(work, "compatible.o")
        p = subprocess.run([gcc, "-x", "assembler-with-cpp", "-DABI_COMPATIBLE_ASM",
                            "-c", fixture, "-o", compatible],
                           capture_output=True, text=True, timeout=30)
        if p.returncode:
            check(name, False, f"compatible assemble failed: {p.stderr.strip()}")
            return

        exe = os.path.join(work, "app")
        for label, objs, expect_flags in arm32_float_abi_cases(inputs, archives, untagged, compatible):
            Path(exe).unlink(missing_ok=True)
            rc, _, err = zc([*target, "--zerocc-link", "--no-zerocc-rt", *objs, "-o", exe])
            if expect_flags is None:
                correct = (rc != 0 and not Path(exe).exists() and "conflicting ARM float ABI" in err
                           and os.path.basename(objs[1]) in err and os.path.basename(objs[0]) in err)
                check(f"{name}_{label}", correct, f"link exit={rc}; {err.strip()}")
            elif rc:
                check(f"{name}_{label}", False, f"link failed: {err.strip()}")
            else:
                with open(exe, "rb") as linked:
                    flags = struct.unpack_from("<I", linked.read(40), 36)[0]
                p = subprocess.run([qemu, exe], capture_output=True, text=True, timeout=30)
                check(f"{name}_{label}", flags == expect_flags and p.returncode == 0,
                      f"flags={flags:#x}, expected={expect_flags:#x}; run exit={p.returncode}")


def arm32_float_abi_cases(inputs, archives, untagged, compatible):
    for abi, opposite, flags in (("hard", "softfp", 0x05000400),
                                 ("softfp", "hard", 0x05000200)):
        caller = inputs[abi, "caller"]
        provider = inputs[abi, "provider"]
        yield f"{abi}_direct", [caller, provider], flags
        yield f"{abi}_compatible", [compatible, caller, provider], flags
        yield f"{abi}_selected", [caller, archives[abi]], flags
        yield f"{abi}_unused", [caller, provider, archives[opposite]], flags
        yield f"{abi}_mixed_direct", [caller, inputs[opposite, "provider"]], None
        yield f"{abi}_mixed_selected", [caller, archives[opposite]], None
    yield "untagged", [untagged], 0x05000000


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--strict", action="store_true", help="make any skipped test fail the gate")
    args = parser.parse_args(argv)
    RESULTS.clear()
    if not os.path.isfile(BIN) or not os.access(BIN, os.X_OK):
        print("FAIL required compiler: run `make build/bin/zerocc` first")
        return 2
    missing = [tool for tool in ("gcc", "readelf", "strip") if not shutil.which(tool)]
    if missing:
        print("FAIL required tools not on PATH: " + ", ".join(missing))
        return 2

    print("-- functional (own linker + gcc differential) --")
    case_link_run("hi", ["hi_main.c", "hi_impl.c"])
    case_link_run("cross_global", ["cg_main.c", "cg_impl.c"])
    case_link_run("cross_double", ["dfg_main.c", "dfg_impl.c"])
    case_link_run("uninit", ["uninit.c"])
    # cross-TU pointer initializer `int *p = &x;`: the emitter now registers a
    # by-name (kind-2) data reloc for extern targets, emitted as a .rela..data
    # R_X86_64_64 against the UND symbol and resolved by both linkers.
    case_link_run("cross_ptr", ["ptr_main.c", "ptr_impl.c"])
    # same shape, but the main TU is gcc-compiled: also exercises the linker's
    # handling of gcc-style section families (.data.rel.ro, .eh_frame).
    case_link_run("cross_ptr_gccobj", ["ptr_main.c", "ptr_impl.c"],
                  gcc_sources=(0,))
    # external SHN_COMMON (gcc -fcommon tentative definitions) must link,
    # zero-fill, keep alignment, and not overlap .bss (Sprint 928).
    case_link_run("common_gccobj", ["common_main.c", "common_impl.c"],
                  gcc_sources=(1,), gcc_flags=("-fcommon",))
    # .bss memsz must include alignment gaps (Sprint 934): small
    # foreign .bss then page-aligned .bss segfaulted past p_memsz.
    case_link_run("bss_gap_gccobj",
                  ["bss_gap_main.c", "bss_gap_small.c", "bss_gap_big.c"],
                  gcc_sources=(1, 2))
    case_link_run("big", ["big_main.c", "big_impl.c"])
    case_link_run("str2", ["str2_main.c", "str2_impl.c"])
    case_link_run("chain3", ["c3_top.c", "c3_mid.c", "c3_leaf.c"])
    case_strip_bss_preservation()
    case_hosted_t_script()
    case_align8192()
    case_startup_arrays()
    case_section_routing()

    print("-- x86-64 relocatable partial linking --")
    case_partial_link()

    print("-- x86-64 static PIE without zero_rt --")
    case_static_pie_no_runtime()

    print("-- archives (member extraction) --")
    case_link_run("ar_str2", ["str2_main.c", "str2_impl.c"], archives_of=(1,))
    case_link_run("ar_hi", ["hi_main.c", "hi_impl.c"], archives_of=(1,))
    case_archive_member_satisfaction()

    print("-- multithreading (C11 threads + pthread cross-ISA) --")
    case_thread_run("c11_threads", "test/jit/thread_test.c")
    case_thread_run("posix_pthreads", "test/jit/pthread_test.c")

    print("-- -fsanitize=leak (freestanding atexit leak report) --")
    case_leak_report()

    print("-- stack protector (-fstack-protector cross-ISA) --")
    case_stack_protect_run()

    print("-- native ar archive writer & reader --")
    case_archive_identity()
    case_ar_tests()

    print("-- error paths --")
    case_link_error("dup_def", ["dup_a.c", "dup_b.c"], "multiple definition")
    case_link_error("nomain", ["nomain.c"], "main")
    case_link_error("undef", ["undef_main.c"], "undefined symbol", no_rt=True)

    print("-- --gc-sections (dead code & data elimination) --")
    case_gc_sections_tests()

    print("-- -flto Fat-LTO objects & archives --")
    case_lto_fat_tests()

    print("-- riscv32 (QEMU differential) --")
    case_riscv32_run("rv32_hi", ["hi_main.c", "hi_impl.c"])
    case_riscv32_run("rv32_data", ["a64_data.c"])
    case_riscv32_run("rv32_ar", ["hi_main.c", "hi_impl.c"], archives_of=(1,))

    print("-- ARM32 GOT demand sizing (Sprint 1463) --")
    case_arm32_got_demand()
    print("-- ARM32 ABS32 addends (QEMU) --")
    case_arm32_abs32_addend()
    print("-- Hosted ARM32 float ABI attributes (QEMU) --")
    case_arm32_float_abi()

    print("-- aarch64 (QEMU differential) --")
    case_aarch64_run("a64_hi", ["hi_main.c", "hi_impl.c"])
    case_aarch64_run("a64_data", ["a64_data.c"])
    case_aarch64_run("a64_ar", ["hi_main.c", "hi_impl.c"], archives_of=(1,))

    print("-- riscv64 (QEMU differential) --")
    case_riscv64_run("rv64_hi", ["hi_main.c", "hi_impl.c"])
    case_riscv64_run("rv64_data", ["a64_data.c"])
    case_riscv64_run("rv64_ar", ["hi_main.c", "hi_impl.c"], archives_of=(1,))

    return summarize(args.strict)


if __name__ == "__main__":
    sys.exit(main())
