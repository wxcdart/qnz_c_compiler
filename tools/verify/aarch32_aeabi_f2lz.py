#!/usr/bin/env python3
"""Link and run AArch32 musl rounding and its EABI helpers without libgcc.

Pass a hard-float musl sysroot and a QEMU user-mode runner. Link the real
math objects and their memcpy support to test the helper independently of
other compiler helpers needed by full musl startup and stdio.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('--compiler', '--sysroot', '--qemu'):
        parser.add_argument(flag, required=True, type=Path)
    parser.add_argument('--helper', choices=('f2lz', 'd2lz', 'l2d'), default='f2lz')
    args = parser.parse_args()
    cc, sysroot, qemu = [p.resolve() for p in (args.compiler, args.sysroot, args.qemu)]
    lib = sysroot / 'lib'
    if any(lib.glob('libgcc*')) or (lib / 'libm.a').read_bytes() != b'!<arch>\n':
        parser.error('need a sysroot without libgcc and with empty musl libm.a')
    if not all((lib / name).is_file() for name in ('crt1.o', 'libc.a', 'libzerort.a')):
        parser.error('incomplete AArch32 sysroot')
    fixtures = {
        'f2lz': ('aarch32_llrintf.c', ('llrintf', 'rintf', 'memcpy')),
        'd2lz': ('aarch32_llround.c', ('llround', 'llroundf', 'round', 'roundf', 'memcpy')),
        'l2d': ('aarch32_difftime.c', ('difftime', 'memcpy')),
    }
    fixture_name, member_names = fixtures[args.helper]
    fixture = ROOT / 'test/sysroot' / fixture_name
    archive = lib / 'libc.a'
    members = subprocess.check_output(['ar', 't', archive], text=True).splitlines()
    passed = 0
    with tempfile.TemporaryDirectory(prefix=f'zc_arm_{args.helper}_') as scratch:
        work = Path(scratch)
        selected = []
        for name in member_names:
            matches = [m for m in members if m in (f'{name}.o', f'{name}.lo')]
            if len(matches) != 1:
                raise SystemExit(f'expected one real musl member for {name}, got {matches}')
            obj = work / f'musl-{name}.o'
            obj.write_bytes(subprocess.check_output(['ar', 'p', archive, matches[0]]))
            selected.append(obj)
        env = {'PATH': str(work / 'no-toolchain'), 'LC_ALL': 'C'}
        for level in range(4):
            caller = work / 'caller.o'
            subprocess.run([cc, '--target', 'aarch32',
                            f'-O{level}', '-c', fixture, '-o', caller],
                           cwd=work, env=env, check=True, timeout=30)
            for mode, flags in (('full', []), ('slim', ['--no-zerocc-rt', f'-L{lib}', '-lzerort'])):
                case = f'-O{level} {mode} zero_rt'
                exe = work / 'arm-check'
                exe.unlink(missing_ok=True)
                result = subprocess.run([cc, '--target', 'aarch32', '--zerocc-link', '-v',
                                         caller, *selected, *flags, '-o', exe],
                                        cwd=work, env=env, capture_output=True, text=True, timeout=30)
                if result.returncode or "Linking with ZeroCC's own linker" not in result.stdout:
                    raise SystemExit(f'{case}: link failed\n{result.stdout}{result.stderr}')
                run = subprocess.run([qemu, exe], cwd=work, env=env, capture_output=True,
                                     text=True, timeout=30)
                if run.returncode or run.stdout or run.stderr:
                    raise SystemExit(f'{case}: QEMU exit {run.returncode}\n{run.stdout}{run.stderr}')
                print(f'PASS {case}')
                passed += 1
    print(f'{passed}/8 scoped AArch32 no-libgcc link-and-run cases')


if __name__ == '__main__':
    main()
