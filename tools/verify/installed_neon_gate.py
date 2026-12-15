#!/usr/bin/env python3
"""Install a checksummed tarball and test its AArch64 NEON path, without a toolchain."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import tarfile

ROOT = Path(__file__).resolve().parents[2]
OWN_LINKER = "Linking with ZeroCC's own linker..."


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


def check(tarball, sysroot_tarball, work):
    fixtures = sorted((ROOT / "test/neon_qemu").glob("*.c"))
    if not fixtures:
        raise RuntimeError("No NEON fixtures found")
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
            if "libgcc.a" in path.parts or path.parts[1:3] == ("sysroot", "aarch64"):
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

    failures = 0
    # NEON's integer-only output cannot catch ABI errors in binary128 helpers
    # used by musl's floating vfprintf. Keep a formatted-float regression.
    cases = [(fixture, None) for fixture in fixtures]
    cases.append((ROOT / "test/sysroot/hello_stdio.c", "hello 42-musl 141.42 errno=2 argc=1 strlen=7"))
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
    total = len(cases) * 4
    print(f"installed_neon_gate: {total - failures}/{total} passed")
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tarball", type=Path, help="Release tarball, with .sha256 sidecar")
    parser.add_argument("sysroot_tarball", type=Path, help="Matching AArch64 sysroot tarball, with .sha256 sidecar")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="zc_installed_neon_") as tmp:
        try:
            return check(args.tarball.resolve(), args.sysroot_tarball.resolve(), Path(tmp))
        except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
            print(f"installed_neon_gate: FAIL: {exc}")
            return 1


if __name__ == "__main__":
    raise SystemExit(main())
