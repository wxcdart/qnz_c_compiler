#!/usr/bin/env python3
"""Install checksummed tarballs and test the no-GCC consumer paths.

Sprint 652 adds bundled musl math coverage to the installed-package
gate: a math-only smoke against the x86-64 native artifact's bundled
sysroot and the AArch64 companion, both linked by ZeroCC's own linker
with an empty PATH, plus a declared-vs-defined coverage matrix for
math.h/complex.h/fenv.h in each shipped sysroot.  The GNU cross-link
interop gate is separate; a green GNU run never stands in for this
path.  AArch64 long-double libm calls are a recorded exclusion (the
internal value model is double-width, musl expects binary128).
"""
import argparse
import hashlib
import os
import re
import struct
from pathlib import Path
import shutil
import subprocess
import tempfile
import tarfile

ROOT = Path(__file__).resolve().parents[2]
OWN_LINKER = "Linking with ZeroCC's own linker..."

NUMERIC_FIXTURE = ROOT / "test/sysroot/numeric_helpers.c"
WIDE_ATOMIC_FIXTURE = ROOT / "test/driver/wide_atomic_operations.c"
MATH_FIXTURE = ROOT / "test/sysroot/math_smoke.c"
STDIO_FIXTURE = ROOT / "test/sysroot/hello_stdio.c"
MUSL_OWNERSHIP_FIXTURE = ROOT / "test/sysroot/asan_musl_ownership.c"

ASAN_CASES = (
    (ROOT / "test/jit/asan_test.c", "asan_test passed\n", None, []),
    (ROOT / "test/jit/asan_global_clean.c", "asan_test passed\n", None, []),
    (ROOT / "test/jit/asan_float_args.c", "asan_float_args passed\n", None, []),
    (MUSL_OWNERSHIP_FIXTURE, "musl startup and allocation passed\nmusl exit handler ran\n",
     None, ["asan-arg"]),
    (ROOT / "test/san/asan_overflow.c", None, "stack-buffer-overflow", []),
    (ROOT / "test/san/asan_global_overflow.c", None, "global-buffer-overflow", []),
    (ROOT / "test/sysroot/asan_heap_bounds.c", "bundled heap clean passed\n", None, ["clean"]),
    (ROOT / "test/sysroot/asan_heap_bounds.c", None, "heap-buffer-overflow", ["left"]),
    (ROOT / "test/sysroot/asan_heap_bounds.c", None, "heap-buffer-overflow", ["right"]),
    (ROOT / "test/sysroot/asan_heap_bounds.c", None, "heap-buffer-overflow", ["cross"]),
    (ROOT / "test/sysroot/asan_heap_bounds.c", None, "heap-buffer-overflow", ["zero"]),
    (ROOT / "test/sysroot/asan_heap_bounds.c", None, "heap-buffer-overflow", ["shrink"]),
    (ROOT / "test/sysroot/asan_heap_lifetime.c", "bundled heap lifetime passed\n", None, ["reuse"]),
    (ROOT / "test/sysroot/asan_heap_lifetime.c", None, "heap-use-after-free", ["free-read"]),
    (ROOT / "test/sysroot/asan_heap_lifetime.c", None, "heap-use-after-free", ["free-write"]),
    (ROOT / "test/sysroot/asan_heap_lifetime.c", None, "heap-use-after-free", ["realloc-old"]),
)


def neon_fixtures():
    fixtures = sorted((ROOT / "test/neon_qemu").glob("*.c"))
    if not fixtures:
        raise RuntimeError("No NEON fixtures found")
    return fixtures


def required_fixtures(neon):
    """One inventory for both the clean input mount and the gate preflight."""
    paths = sorted({*neon, NUMERIC_FIXTURE, WIDE_ATOMIC_FIXTURE, MATH_FIXTURE,
                    STDIO_FIXTURE, MUSL_OWNERSHIP_FIXTURE,
                    *(path for path, *_ in ASAN_CASES)})
    missing = [str(path.relative_to(ROOT)) for path in paths if not path.is_file()]
    if missing:
        raise RuntimeError(f"Missing installed-gate fixtures: {', '.join(missing)}")
    return paths


def stage_fixtures(destination):
    for path in required_fixtures(neon_fixtures()):
        staged = destination / path.relative_to(ROOT)
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, staged)


def run(cmd, **kwargs):
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=60, **kwargs)
    if result.returncode:
        raise RuntimeError(f"{cmd[0]} exited {result.returncode}:\n{result.stdout}")
    return result.stdout


def checked_archive(path):
    checksum = path.with_name(path.name + ".sha256")
    if not checksum.is_file():
        raise RuntimeError(f"Checksum missing: {checksum}")
    expected = checksum.read_text().split()[0]
    actual = hashlib.sha256(path.read_bytes()).hexdigest()
    if expected != actual:
        raise RuntimeError(f"Checksum mismatch: {path.name}")
    return checksum


def archive_defined_symbols(path):
    """Defined global/weak symbols in an ar archive of ELF64 objects.

    Pure Python: the clean consumer has no nm/binutils, by design.
    """
    data = path.read_bytes()
    if not data.startswith(b"!<arch>\n"):
        raise RuntimeError(f"Not an ar archive: {path}")
    symbols = set()
    pos = 8
    while pos + 60 <= len(data):
        header = data[pos:pos + 60]
        try:
            size = int(header[48:58].decode("ascii").strip() or "0")
        except ValueError:
            break
        body = data[pos + 60:pos + 60 + size]
        pos += 60 + size + (size & 1)
        if len(body) < 64 or body[:4] != b"\x7fELF" or body[4] != 2 or body[5] != 1:
            continue
        shoff, = struct.unpack_from("<Q", body, 0x28)
        shentsize, shnum, shstrndx = struct.unpack_from("<HHH", body, 0x3A)
        sections = []
        for i in range(shnum):
            off = shoff + i * shentsize
            if off + 64 > len(body):
                break
            sections.append(struct.unpack_from("<IIQQQQIIQQ", body, off))
        for sh in sections:
            if sh[1] != 2:  # SHT_SYMTAB
                continue
            link = sh[6]
            if link >= len(sections):
                continue
            strtab = body[sections[link][4]:sections[link][4] + sections[link][5]]
            for off in range(sh[4], sh[4] + sh[5] - 23, 24):
                name_off, info, _other, shndx = struct.unpack_from("<IBBH", body, off)
                if shndx == 0 or info >> 4 not in (1, 2):  # defined GLOBAL/WEAK
                    continue
                end = strtab.find(b"\0", name_off)
                if 0 <= name_off < end:
                    symbols.add(strtab[name_off:end].decode("ascii", "replace"))
    return symbols


def declared_functions(header):
    text = header.read_text(errors="replace")
    if header.name == "math.h":
        return set(re.findall(r"^(?:double|float|long double)\s+([A-Za-z_]\w*)\s*\(",
                              text, re.M))
    return set(re.findall(r"^[\w ]+?\b([A-Za-z_]\w*)\s*\([^;]*\);", text, re.M))


def math_coverage_matrix(target, sysroot):
    """Print declared-vs-defined counts; return failure count."""
    defined = archive_defined_symbols(sysroot / "lib/libc.a")
    failures = 0
    for name in ("math.h", "complex.h", "fenv.h"):
        declared = declared_functions(sysroot / "include" / name)
        missing = sorted(declared - defined)
        print(f"coverage {target} {name}: {len(declared) - len(missing)}/{len(declared)} "
              f"declared symbols defined in musl libc.a")
        if missing:
            print(f"FAIL coverage {target} {name} missing: {', '.join(missing)}")
            failures += 1
    if target == "aarch64":
        print("coverage aarch64 long-double libm calls: excluded "
              "(double-width internal model vs musl binary128 ABI)")
    return failures


def check_native_numeric_helpers(compiler, sysroot, env, work):
    """Check the x86-64 package, not the full runtime or host libraries."""
    symbols = archive_defined_symbols(sysroot / "lib/libzerort.a")
    required = {"__addtf3", "__multf3", "__divtf3",
                "__bid_addsd3", "__bid_mulsd3", "__bid_divsd3",
                "__bid_adddd3", "__bid_muldd3", "__bid_divdd3",
                "__bid_addtd3", "__bid_multd3", "__bid_divtd3"}
    if missing := sorted(required - symbols):
        raise RuntimeError(f"Bundled x86-64 libzerort.a is missing: {', '.join(missing)}")
    if forbidden := sorted({"malloc", "free", "printf"} & symbols):
        raise RuntimeError(f"Unexpected libc symbols in slim libzerort.a: {', '.join(forbidden)}")

    fixture = NUMERIC_FIXTURE
    failures = 0
    modes = ("binary128", "Decimal32", "Decimal64", "Decimal128")
    for mode, name in enumerate(modes, start=1):
        for opt in range(4):
            label = f"numeric helpers {name} -O{opt}"
            exe = work / f"numeric-{mode}-O{opt}"
            try:
                log = run([compiler, "--bundled-sysroot", "-v", f"-O{opt}",
                           f"-DZC_NUMERIC_MODE={mode}", fixture, "-o", exe], env=env, cwd=work)
                prefix = "Linking bundled sysroot: "
                linked = {Path(line[len(prefix):]).resolve() for line in log.splitlines()
                          if line.startswith(prefix)}
                if (OWN_LINKER not in log or "Linking with system linker" in log
                        or linked != {sysroot.resolve()}):
                    raise RuntimeError(f"Not linked with the installed bundled sysroot:\n{log}")
                if run([exe], env=env, cwd=work).strip() != "numeric helpers: ok":
                    raise RuntimeError("Unexpected arithmetic result")
            except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
                print(f"FAIL {label}: {exc}")
                failures += 1
            else:
                print(f"ok   {label} (installed ZeroCC, bundled own linker, empty PATH)")
    return len(modes) * 4, failures


def check_wide_atomics(compiler, target, sysroot, env, work, qemu=None):
    required = {"__zc_wide_atomic_load", "__zc_wide_atomic_store",
                "__zc_wide_atomic_exchange", "__zc_wide_atomic_compare_exchange"}
    symbols = archive_defined_symbols(sysroot / "lib/libzerort.a")
    if missing := sorted(required - symbols):
        raise RuntimeError(f"Bundled libzerort.a is missing: {', '.join(missing)}")
    if any(sysroot.rglob("libatomic*")):
        raise RuntimeError("The package must not provide libatomic")
    fixture = WIDE_ATOMIC_FIXTURE
    flags = ["--target", target, f"--sysroot={sysroot}"] if qemu else ["--bundled-sysroot"]
    runner = [qemu] if qemu else []
    total = 0
    failures = 0
    for size in (32, 64):
        for vector in (0, 1):
            for api in ("gnu", "c11"):
                for opt in (0, 2):
                    total += 1
                    label = f"wide atomics {target} {size}/{vector}/{api} -O{opt}"
                    exe = work / f"wide-{target}-{size}-{vector}-{api}-O{opt}"
                    args = [f"-DWIDE_BYTES={size}", f"-DWIDE_VECTOR={vector}", "-DCONTENTION"]
                    if api == "c11":
                        args.append("-DWIDE_C11")
                    try:
                        log = run([compiler, *flags, "-static", "-v", f"-O{opt}",
                                   *args, fixture, "-o", exe], env=env, cwd=work)
                        prefix = "Linking bundled sysroot: "
                        linked = {Path(line[len(prefix):]).resolve() for line in log.splitlines()
                                  if line.startswith(prefix)}
                        if (OWN_LINKER not in log or "Linking with system linker" in log
                                or linked != {sysroot.resolve()}):
                            raise RuntimeError(f"Did not use the installed bundled runtime:\n{log}")
                        if run([*runner, exe], env=env, cwd=work).strip() != "wide atomics: ok":
                            raise RuntimeError("Unexpected whole-object or contention result")
                    except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
                        print(f"FAIL {label}: {exc}")
                        failures += 1
                    else:
                        print(f"ok   {label} (installed ZeroCC, own linker, empty PATH)")
    return total, failures



def check_native_asan(compiler, sysroot, env, work):
    symbols = archive_defined_symbols(sysroot / "lib/libzerort.a")
    required = {"__asan_init", "__asan_check_memory_access",
                "__asan_poison_stack_var", "__asan_poison_global_var",
                "__asan_report_error", "__asan_shadow_offset", "__zc_asan_check_range"}
    if missing := sorted(required - symbols):
        raise RuntimeError(f"Bundled ASan is missing: {', '.join(missing)}")
    libc = {"_start", "zeroc_main_wrapper", "mmap", "write", "_exit", "exit", "atexit",
            "malloc", "calloc", "realloc", "free"}
    if unexpected := sorted(libc & symbols):
        raise RuntimeError(f"Bundled ASan replaces musl symbols: {', '.join(unexpected)}")
    failures = 0
    for fixture, output, report, args in ASAN_CASES:
        for opt in range(4):
            mode = args[0] if args else "default"
            label = f"bundled ASan {fixture.stem}/{mode} -O{opt}"
            exe = work / f"{fixture.stem}-{mode}-asan-O{opt}"
            try:
                log = run([compiler, "--bundled-sysroot", "-static", "-v", f"-O{opt}",
                           "-fsanitize=address", fixture, "-o", exe], env=env, cwd=work)
                prefix = "Linking bundled sysroot: "
                linked = {Path(line[len(prefix):]).resolve() for line in log.splitlines()
                          if line.startswith(prefix)}
                if (OWN_LINKER not in log or "Linking with system linker" in log
                        or linked != {sysroot.resolve()}):
                    raise RuntimeError(f"Did not use the installed bundled runtime:\n{log}")
                heap_prefix = "Linking bundled heap ASan: "
                heap = {Path(line[len(heap_prefix):]).resolve() for line in log.splitlines()
                        if line.startswith(heap_prefix)}
                if heap != {(sysroot / "lib/asan_heap_musl.o").resolve()}:
                    raise RuntimeError(f"Did not select the bundled heap provider:\n{log}")
                image = exe.read_bytes()
                if image[:6] != b"\x7fELF\x02\x01":
                    raise RuntimeError("Expected a little-endian 64-bit ELF executable")
                phoff, = struct.unpack_from("<Q", image, 0x20)
                psize, pcount = struct.unpack_from("<HH", image, 0x36)
                # PT_DYNAMIC or PT_INTERP would allow dependency on a host runtime.
                if any(struct.unpack_from("<I", image, phoff + psize * i)[0] in (2, 3)
                       for i in range(pcount)):
                    raise RuntimeError("ASan test did not link as a static executable")
                got = subprocess.run([exe, *args], env=env, cwd=work, text=True,
                                     capture_output=True, timeout=20)
                if report:
                    ok = got.returncode == 1 and f"==ERROR: AddressSanitizer: {report} " in got.stderr
                    if mode == "cross":
                        ok = ok and "READ of size 4 " in got.stderr
                    if mode in ("left", "shrink", "free-write"):
                        ok = ok and "WRITE of size 1 " in got.stderr
                    if mode in ("free-read", "realloc-old"):
                        ok = ok and "READ of size 1 " in got.stderr
                else:
                    ok = got.returncode == 0 and got.stdout.endswith(output) and not got.stderr
                if not ok:
                    raise RuntimeError(f"Unexpected rc={got.returncode}: stdout={got.stdout!r}, stderr={got.stderr!r}")
            except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
                print(f"FAIL {label}: {exc}")
                failures += 1
            else:
                print(f"ok   {label} (installed ZeroCC, bundled own linker, empty PATH)")
    label = "ordinary bundled allocation without sanitizer"
    exe = work / "ordinary-allocation"
    fixture = MUSL_OWNERSHIP_FIXTURE
    try:
        log = run([compiler, "--bundled-sysroot", "-static", "-v", "-O2", fixture, "-o", exe],
                  env=env, cwd=work)
        if OWN_LINKER not in log or "Linking bundled heap ASan:" in log:
            raise RuntimeError(f"Unexpected ordinary linker inputs:\n{log}")
        if not run([exe, "asan-arg"], env=env, cwd=work).endswith("musl exit handler ran\n"):
            raise RuntimeError("Ordinary musl startup or exit failed")
    except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
        print(f"FAIL {label}: {exc}")
        failures += 1
    else:
        print(f"ok   {label}")
    return len(ASAN_CASES) * 4 + 1, failures


def check(tarball, sysroot_tarball, work):
    fixtures = neon_fixtures()
    required_fixtures(fixtures)
    qemu = shutil.which("qemu-aarch64") or shutil.which("qemu-aarch64-static")
    if not qemu:
        raise RuntimeError("qemu-aarch64 not found")
    checksum = checked_archive(tarball)
    checked_archive(sysroot_tarball)
    suffix = "-linux-x86_64.tar.gz"
    if (not tarball.name.endswith(suffix)
            or sysroot_tarball.name != tarball.name[:-len(suffix)] + "-linux-aarch64-sysroot.tar.gz"):
        raise RuntimeError("Expected version-matched native and AArch64 sysroot tarballs")
    with tarfile.open(tarball, "r:gz") as native:
        for member in native:
            path = Path(member.name)
            if (any(part == "libgcc.a" or part.startswith(("libgcc_s.so", "libasan")) for part in path.parts)
                    or path.parts[1:3] == ("sysroot", "aarch64")):
                raise RuntimeError(f"Unexpected content in native package: {member.name}")
    with tarfile.open(sysroot_tarball, "r:gz") as target:
        for member in target:
            path = Path(member.name)
            if "libgcc.a" in path.parts or "bin" in path.parts or any(p.startswith("libgcc_s.so") for p in path.parts):
                raise RuntimeError(f"Unexpected content in target sysroot: {member.name}")

    prefix = work / "prefix"
    empty_path = work / "empty-path"
    empty_path.mkdir()
    env = {"PATH": str(empty_path), "TMPDIR": str(work), "LC_ALL": "C"}
    # Keep install utilities on PATH but drop inherited compiler/sysroot settings.
    print(run(["sh", ROOT / "tools/toolchain/install.sh", "--tarball", tarball,
               "--sha256", checksum, "--prefix", prefix],
              env={**env, "HOME": str(work), "PATH": os.defpath}, cwd=work), end="")
    if (prefix / "sysroot/aarch64").exists():
        raise RuntimeError("AArch64 sysroot must not be part of the native install")
    run(["tar", "-xzf", sysroot_tarball, "-C", work], cwd=work)
    sysroot = work / sysroot_tarball.name.removesuffix(".tar.gz")
    for relative in ("include/stdio.h", "lib/libc.a", "lib/crt1.o", "lib/libzerort.a"):
        if not (sysroot / relative).is_file():
            raise RuntimeError(f"Bundled AArch64 sysroot is missing {relative}")
    if (sysroot / "lib/libm.a").read_bytes() != b"!<arch>\n":
        raise RuntimeError("Bundled AArch64 libm.a must be an empty compatibility archive")
    if not (sysroot / "COPYRIGHT.musl").is_file():
        raise RuntimeError("Target sysroot musl COPYRIGHT notice missing")

    native_sysroot = prefix / "sysroot/x86_64"
    for relative in ("include/math.h", "include/errno.h", "lib/libc.a",
                     "lib/crt1.o", "lib/libzerort.a"):
        if not (native_sysroot / relative).is_file():
            raise RuntimeError(f"Bundled x86-64 sysroot is missing {relative}")
    if (native_sysroot / "lib/libm.a").read_bytes() != b"!<arch>\n":
        raise RuntimeError("Bundled x86-64 libm.a must be an empty compatibility archive")

    failures = math_coverage_matrix("x86_64", native_sysroot)
    failures += math_coverage_matrix("aarch64", sysroot)
    numeric_total, numeric_failures = check_native_numeric_helpers(
        prefix / "bin/zerocc", native_sysroot, env, work)
    failures += numeric_failures
    wide_total = 0
    for target, path, runner in (("x86_64", native_sysroot, None), ("aarch64", sysroot, qemu)):
        checked, failed = check_wide_atomics(prefix / "bin/zerocc", target, path, env, work, runner)
        wide_total += checked
        failures += failed

    asan_total, asan_failures = check_native_asan(prefix / "bin/zerocc", native_sysroot, env, work)
    failures += asan_failures
    if "__asan_init" in archive_defined_symbols(sysroot / "lib/libzerort.a"):
        raise RuntimeError("Native bundled ASan appears in the AArch64 companion")

    # Math-only smoke on each shipped target: installed compiler, empty
    # PATH, own linker, musl libc.a as the math provider (-lm resolves
    # to the empty compatibility archive).
    math_fixture = MATH_FIXTURE
    math_cases = [
        ("x86_64", ["--bundled-sysroot"], None, "math-smoke: all ok (64 checks)"),
        ("aarch64", ["--target", "aarch64", f"--sysroot={sysroot}"], qemu,
         "math-smoke: all ok (58 checks)"),
    ]
    math_total = 0
    for target, flags, runner, expected in math_cases:
        for opt in range(4):
            math_total += 1
            label = f"math_smoke {target} -O{opt}"
            exe = work / f"math-{target}-O{opt}"
            try:
                log = run([prefix / "bin/zerocc", "-v", f"-O{opt}"] + flags +
                          [math_fixture, "-lm", "-o", exe], env=env, cwd=work)
                if OWN_LINKER not in log or "Linking with system linker" in log:
                    raise RuntimeError(f"Not linked through ZeroCC's own linker:\n{log}")
                output = run(([runner, exe] if runner else [exe]), env=env, cwd=work)
                if output.strip() != expected:
                    raise RuntimeError(f"Unexpected math output:\n{output}")
            except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
                print(f"FAIL {label}: {exc}")
                failures += 1
            else:
                print(f"ok   {label} (installed ZeroCC, bundled musl math, own linker, empty PATH)")

    # NEON's integer-only output cannot catch ABI errors in binary128 helpers
    # used by musl's floating vfprintf. Keep a formatted-float regression.
    cases = [(fixture, None) for fixture in fixtures]
    cases.append((STDIO_FIXTURE, "hello 42-musl 141.42 errno=2 argc=1 strlen=7"))
    for fixture, expected in cases:
        for opt in range(4):
            label = f"{fixture.name} -O{opt}"
            exe = work / f"{fixture.stem}-O{opt}"
            try:
                log = run([prefix / "bin/zerocc", "-v", f"-O{opt}", "--target", "aarch64",
                           f"--sysroot={sysroot}", fixture, "-o", exe], env=env, cwd=work)
                if (OWN_LINKER not in log or "Linking with system linker" in log
                        or f"Linking bundled sysroot: {sysroot}" not in log):
                    raise RuntimeError(f"Not linked through ZeroCC's bundled path:\n{log}")
                output = run([qemu, exe], env=env, cwd=work)
                ok = output.strip().endswith(": all ok") if expected is None else output.strip() == expected
                if not ok:
                    raise RuntimeError(f"Unexpected fixture output:\n{output}")
            except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
                print(f"FAIL {label}: {exc}")
                failures += 1
            else:
                print(f"ok   {label} (installed ZeroCC, separate musl, own linker, empty PATH)")
    total = len(cases) * 4 + math_total + numeric_total + wide_total + asan_total
    print(f"installed_neon_gate: {total - failures}/{total} passed "
          f"(incl. {math_total} bundled musl math, {numeric_total} numeric helper, "
          f"{wide_total} wide atomic and {asan_total} bundled ASan runs)")
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage-fixtures", type=Path, metavar="DIR",
                        help="Copy the gate's inputs under DIR, keeping repository-relative paths")
    parser.add_argument("tarball", nargs="?", type=Path, help="Release tarball, with .sha256 sidecar")
    parser.add_argument("sysroot_tarball", nargs="?", type=Path,
                        help="Matching AArch64 sysroot tarball, with .sha256 sidecar")
    args = parser.parse_args()
    if args.stage_fixtures is not None and (args.tarball or args.sysroot_tarball):
        parser.error("--stage-fixtures must be used without tarballs")
    if args.stage_fixtures is None and not (args.tarball and args.sysroot_tarball):
        parser.error("provide both tarballs, or --stage-fixtures DIR")
    try:
        if args.stage_fixtures is not None:
            stage_fixtures(args.stage_fixtures)
            return 0
        with tempfile.TemporaryDirectory(prefix="zc_installed_neon_") as tmp:
            return check(args.tarball.resolve(), args.sysroot_tarball.resolve(), Path(tmp))
    except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
        print(f"installed_neon_gate: FAIL: {exc}")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
