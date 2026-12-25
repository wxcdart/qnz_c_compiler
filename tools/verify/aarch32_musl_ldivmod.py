#!/usr/bin/env python3
"""Check AArch32 RTABI signed division and a musl fork link without libgcc."""
import argparse
from pathlib import Path
import random
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root

FIXTURES = find_repo_root() / 'test/sysroot'
MIN = -(1 << 63)
MAX = (1 << 63) - 1
MASK = (1 << 64) - 1


def run(args, work, env=None):
    result = subprocess.run(args, cwd=work, env=env, capture_output=True, text=True, timeout=30)
    if result.returncode:
        raise SystemExit(f'{args[0]} exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result.stdout


def vectors(path):
    edges = (MIN, MIN + 1, -(1 << 32), -7, -2, -1, 0, 1, 2, 7, 1 << 32, MAX - 1, MAX)
    pairs = [(n, d) for n in edges for d in edges if d and (n, d) != (MIN, -1)]
    rng = random.Random(1225)
    for i in range(1024):
        numerator = rng.randint(MIN, MAX)
        denominator = rng.getrandbits(1 + i % 63) or 1
        pairs.append((numerator, -denominator if i & 1 else denominator))
    entries = []
    for n, d in pairs:
        magnitude = abs(n) // abs(d)
        quotient = -magnitude if (n < 0) != (d < 0) else magnitude
        remainder = n - quotient * d
        args = ', '.join(f'0x{x & MASK:016x}ULL' for x in (n, d))
        words = [f'0x{(x >> shift) & 0xffffffff:08x}U' for x in (quotient, remainder) for shift in (0, 32)]
        entries.append(f'    {{ {args}, {{ {", ".join(words)} }} }},\n')
    path.write_text(''.join(entries))
    return len(entries)


def verify_archive(lib, work):
    symbols = run(['nm', '-A', '-g', '--defined-only', lib / 'libzerort.a'], work)
    for name, member, binding in (
        ('__aeabi_ldivmod', 'aeabi_ldivmod.o', 'T'),
        ('__aeabi_uldivmod', 'aeabi_uldivmod.o', 'T'),
        ('__aeabi_ldiv0', 'aeabi_uldivmod.o', 'W'),
    ):
        owners = [line for line in symbols.splitlines() if line.endswith(f' {name}')]
        if len(owners) != 1 or f':{member}:' not in owners[0] or not owners[0].endswith(f' {binding} {name}'):
            raise SystemExit(f'expected one {name} from project-owned {member}: {owners}')


def link_and_check(cc, target, objects, exe, qemu, work, env):
    exe.unlink(missing_ok=True)
    link = run([cc, *target, '--zerocc-link', '-v', *objects, '-o', exe], work, env)
    if "Linking with ZeroCC's own linker" not in link:
        raise SystemExit('did not use the own linker')
    elf = run(['readelf', '-h', '-l', exe], work)
    if 'ARM' not in elf or 'INTERP' in elf or 'DYNAMIC' in elf:
        raise SystemExit('expected a static AArch32 ELF')
    symbols = run(['nm', '--defined-only', exe], work)
    if not re.search(r'\bT __aeabi_ldivmod$', symbols, re.M):
        raise SystemExit('the executable does not contain the signed RTABI helper')
    output = run([qemu, exe], work, env)
    if output:
        raise SystemExit(f'unexpected runtime output: {output!r}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('--compiler', '--sysroot', '--qemu', '--reference-cc'):
        parser.add_argument(flag, required=True, type=Path)
    parser.add_argument('--with-libgcc', action='store_true')
    args = parser.parse_args()
    cc, sysroot, qemu, reference = (p.resolve() for p in
                                   (args.compiler, args.sysroot, args.qemu, args.reference_cc))
    lib = sysroot / 'lib'
    required = ('crt1.o', 'libc.a', 'libzerort.a', 'libm.a')
    if any(not (lib / name).is_file() for name in required):
        parser.error('incomplete AArch32 musl sysroot')
    if (lib / 'libm.a').read_bytes() != b'!<arch>\n':
        parser.error('expected the empty musl libm archive')
    if (lib / 'libgcc.a').is_file() != args.with_libgcc or (
        not args.with_libgcc and any(lib.glob('libgcc*'))
    ):
        parser.error('the sysroot compiler archives disagree with --with-libgcc')
    target = ['--target', 'aarch32', f'--sysroot={sysroot}']
    counts = {'register': 0, 'fork': 0}
    with tempfile.TemporaryDirectory(prefix='zc_arm_ldivmod_') as scratch:
        work = Path(scratch)
        empty = {'PATH': str(work / 'no-toolchain'), 'LC_ALL': 'C'}
        count = vectors(work / 'div_vectors.h')
        verify_archive(lib, work)
        bridge = work / 'bridge.o'
        run([reference, '-marm', '-c', FIXTURES / 'aarch32_ldivmod_call.S', '-o', bridge], work)
        if not re.search(r'\bU __aeabi_ldivmod$', run(['nm', '-u', bridge], work), re.M):
            raise SystemExit('the independent register probe does not reference __aeabi_ldivmod')
        fixture = FIXTURES / 'aarch32_ldivmod_fork.c'
        modes = [('fallback', ['-DZC_TEST_FALLBACK'])] if args.with_libgcc else [
            ('default', []), ('override', ['-DZC_TEST_DIV0_OVERRIDE'])]
        for level in range(4):
            common = [cc, *target, '-std=c11', f'-O{level}', f'-I{work}', '-c', fixture]
            for label, defs in modes:
                caller = work / 'caller.o'
                run([*common, *defs, '-o', caller], work, empty)
                link_and_check(cc, target, [caller, bridge], work / 'register-check', qemu, work, empty)
                print(f'PASS register -O{level} {label}')
                counts['register'] += 1
            fork = work / 'fork.o'
            dep = work / 'fork.d'
            run([*common, '-DZC_TEST_FORK_ONLY', '-MD', '-MF', dep, '-o', fork], work, empty)
            if str(sysroot / 'include/unistd.h') not in dep.read_text():
                raise SystemExit('the fork probe did not use the configured musl unistd.h')
            undefined = run(['nm', '-u', fork], work)
            if not re.search(r'\bU fork$', undefined, re.M) or '__aeabi_ldivmod' in undefined:
                raise SystemExit('the fork caller must depend on musl, not explicitly on the helper')
            link_and_check(cc, target, [fork], work / 'fork-check', qemu, work, empty)
            print(f'PASS fork -O{level}')
            counts['fork'] += 1
    route = 'fallback present' if args.with_libgcc else 'no compiler archive'
    print(f"{counts['register']}/{4 * len(modes)} register and {counts['fork']}/4 real fork cases "
          f"({route}); {count} defined quotient/remainder vectors per register case")


if __name__ == '__main__':
    main()
