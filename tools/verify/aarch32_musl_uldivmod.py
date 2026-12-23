#!/usr/bin/env python3
"""Check the ARM RTABI divmod registers and full static musl stdio under QEMU.

The independent ARM assembler emits the register probe object only. ZeroCC
compiles the C caller and links with an empty PATH. Use --with-libgcc for a
separate compatibility check against a producer sysroot with fallback present.
"""
import argparse
from pathlib import Path
import random
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / 'test/sysroot'
MAX = (1 << 64) - 1
EXPECTED = '18446744073709551615 3.125\n'


def run(args, work, env=None):
    p = subprocess.run(args, cwd=work, env=env, capture_output=True, text=True, timeout=30)
    if p.returncode:
        raise SystemExit(f'{args[0]} exit {p.returncode}\n{p.stdout}{p.stderr}')
    return p


def vectors(path):
    edge = (0, 1, 2, 7, 1 << 31, (1 << 32) - 1, 1 << 32, (1 << 63) - 1, 1 << 63, MAX)
    inputs = [(n, d) for n in edge for d in edge if d]
    rng = random.Random(1142)
    for i in range(1024):
        n = rng.getrandbits(64)
        d = rng.getrandbits(1 + i % 64) or 1
        inputs.append((n, d))
    path.write_text(''.join('    { ' + ', '.join(f'0x{x:x}ULL' for x in (n, d, *divmod(n, d)))
                            + ' },\n' for n, d in inputs))
    return len(inputs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('--compiler', '--sysroot', '--qemu', '--reference-cc'):
        parser.add_argument(flag, required=True, type=Path)
    parser.add_argument('--with-libgcc', action='store_true')
    args = parser.parse_args()
    cc, sysroot, qemu, reference = [p.resolve() for p in (
        args.compiler, args.sysroot, args.qemu, args.reference_cc)]
    lib = sysroot / 'lib'
    if not all((lib / name).is_file() for name in ('crt1.o', 'libc.a', 'libzerort.a', 'libm.a')):
        parser.error('incomplete AArch32 musl sysroot')
    if (lib / 'libm.a').read_bytes() != b'!<arch>\n':
        parser.error('expected empty musl libm.a')
    if (lib / 'libgcc.a').is_file() != args.with_libgcc or (
        not args.with_libgcc and any(lib.glob('libgcc*'))
    ):
        parser.error('the sysroot libgcc files disagree with --with-libgcc')
    cases = 0
    with tempfile.TemporaryDirectory(prefix='zc_arm_uldivmod_') as scratch:
        work = Path(scratch)
        empty = {'PATH': str(work / 'no-toolchain'), 'LC_ALL': 'C'}
        count = vectors(work / 'div_vectors.h')
        defined = run(['nm', '-A', '-g', '--defined-only', lib / 'libzerort.a'], work).stdout
        for sym, binding in (('__aeabi_uldivmod', 'T'), ('__aeabi_ldiv0', 'W')):
            owners = [line for line in defined.splitlines() if line.endswith(f' {sym}')]
            if len(owners) != 1 or f':aeabi_uldivmod.o:' not in owners[0] or (
                not owners[0].endswith(f' {binding} {sym}')
            ):
                raise SystemExit(f'expected one {sym} from project-owned ARM object: {owners}')
        probe = work / 'rtabi.o'
        run([reference, '-marm', '-c', FIXTURES / 'aarch32_uldivmod_call.S', '-o', probe], work)
        if not re.search(r'\bU __aeabi_uldivmod$', run(['nm', '-u', probe], work).stdout, re.M):
            raise SystemExit('ARM probe does not call __aeabi_uldivmod')
        target = ['--target', 'aarch32', f'--sysroot={sysroot}']
        for level in range(4):
            for override in ((False,) if args.with_libgcc else (False, True)):
                obj = work / 'caller.o'
                defines = ['-DZC_TEST_DIV0_OVERRIDE'] if override else []
                if args.with_libgcc:
                    # Do not impose a new policy on the existing GNU
                    # provider. Its default hook may raise SIGFPE.
                    defines.append('-DZC_TEST_SKIP_DEFAULT_DIV0')
                run([cc, *target, f'-O{level}', f'-I{work}', *defines, '-c',
                     FIXTURES / 'aarch32_uldivmod.c', '-o', obj], work, empty)
                for opts in ([], ['-lm']):
                    exe = work / 'uldivmod-check'
                    exe.unlink(missing_ok=True)
                    hook = 'skip' if args.with_libgcc else 'override' if override else 'default'
                    label = f'-O{level}, {hook} div0, {"with" if opts else "without"} -lm'
                    link = run([cc, *target, '-v', obj, probe, *opts, '-o', exe], work, empty)
                    if "Linking with ZeroCC's own linker" not in link.stdout:
                        raise SystemExit(f'{label}: did not use the own linker')
                    elf = run(['readelf', '-h', '-l', exe], work).stdout
                    if 'ARM' not in elf or 'INTERP' in elf or 'DYNAMIC' in elf:
                        raise SystemExit(f'{label}: expected static AArch32 ELF')
                    p = run([qemu, exe], work, empty)
                    if p.stdout != EXPECTED or p.stderr:
                        raise SystemExit(f'{label}: unexpected musl output {p.stdout!r} {p.stderr!r}')
                    cases += 1
                    print(f'PASS {label}')
    mode = 'fallback-present' if args.with_libgcc else 'no-libgcc'
    total = 8 if args.with_libgcc else 16
    print(f'{cases}/{total} AArch32 {mode} link-and-run cases, {count} quotient/remainder vectors per case')


if __name__ == '__main__':
    main()
