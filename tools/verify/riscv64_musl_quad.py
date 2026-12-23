#!/usr/bin/env python3
"""Verify RV64 musl math and binary128 calls through the ZeroCC own linker.

The independent RV64 LP64D musl compiler emits caller objects only. All
executables are linked by ZeroCC and run under QEMU with an empty PATH.
Use --with-libgcc only to check compatibility with the existing fallback.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / 'test/sysroot/riscv64_musl_quad.c'
MATH = {'acosf', 'fmaf', 'lrintf', 'llrintf'}
ABI = {'__extenddftf2', '__addtf3', '__trunctfdf2'}


def run(args, work, env=None):
    result = subprocess.run(args, cwd=work, env=env, capture_output=True,
                            text=True, timeout=30)
    if result.returncode:
        raise SystemExit(f'{args[0]} exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('--compiler', '--sysroot', '--qemu', '--reference-cc'):
        parser.add_argument(flag, required=True, type=Path)
    parser.add_argument('--with-libgcc', action='store_true')
    args = parser.parse_args()
    cc, root, qemu, reference = [p.resolve() for p in (
        args.compiler, args.sysroot, args.qemu, args.reference_cc)]
    lib = root / 'lib'
    need = ('crt1.o', 'libc.a', 'libzerort.a', 'libm.a')
    if not all((lib / name).is_file() for name in need):
        parser.error('incomplete RV64 musl sysroot')
    if (lib / 'libm.a').read_bytes() != b'!<arch>\n':
        parser.error('expected the empty musl libm.a compatibility archive')
    if (lib / 'libgcc.a').is_file() != args.with_libgcc or (
        not args.with_libgcc and any(lib.glob('libgcc*'))
    ):
        parser.error('the sysroot libgcc files disagree with --with-libgcc')
    passed = 0
    with tempfile.TemporaryDirectory(prefix='zc_rv64_musl_quad_') as scratch:
        work = Path(scratch)
        empty = {'PATH': str(work / 'no-toolchain'), 'LC_ALL': 'C'}
        runtime = run(['nm', '-g', '--defined-only', lib / 'libzerort.a'], work).stdout
        symbols = set(re.findall(r'\b[TW] (\w+)$', runtime, re.M))
        if not ABI <= symbols:
            raise SystemExit(f'RV64 libzerort.a lacks {sorted(ABI - symbols)}')
        target = ['--target', 'riscv64', f'--sysroot={root}']
        for level in range(4):
            for name, compiler, options, env in (
                ('ZeroCC', cc, target, empty),
                ('reference', reference, ['-fPIC', '-mno-relax', '-fno-builtin',
                                          '-DZC_TEST_RV64_REFERENCE_CALLER'], None),
            ):
                obj = work / 'caller.o'
                run([compiler, *options, f'-O{level}', '-c', FIXTURE, '-o', obj], work, env)
                undef = run(['nm', '-u', obj], work).stdout
                required = MATH | (ABI if name == 'reference' else set())
                if not required <= set(re.findall(r'\bU (\w+)$', undef, re.M)):
                    raise SystemExit(f'{name} -O{level}: expected actual caller relocations\n{undef}')
                for opts in ([], ['-lm']):
                    label = f'{name} -O{level}, {"with" if opts else "without"} -lm'
                    exe = work / 'quad-check'
                    exe.unlink(missing_ok=True)
                    link = run([cc, *target, '-v', obj, *opts, '-o', exe], work, empty)
                    if "Linking with ZeroCC's own linker" not in link.stdout:
                        raise SystemExit(f'{label}: did not use the own linker')
                    elf = run(['readelf', '-h', '-l', exe], work).stdout
                    if ('RISC-V' not in elf or 'double-float ABI' not in elf or
                            'INTERP' in elf or 'DYNAMIC' in elf):
                        raise SystemExit(f'{label}: expected static RV64 LP64D ELF')
                    out = run([qemu, exe], work, empty)
                    if out.stdout != '3.125\n' or out.stderr:
                        raise SystemExit(f'{label}: wrong output {out.stdout!r} {out.stderr!r}')
                    passed += 1
                    print(f'PASS {label}')
    mode = 'fallback compatibility' if args.with_libgcc else 'no-libgcc'
    print(f'{passed}/16 RV64 {mode} link-and-run cases')


if __name__ == '__main__':
    main()
