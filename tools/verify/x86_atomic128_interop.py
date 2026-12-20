#!/usr/bin/env python3
"""Compare 16-byte atomic loads/stores against a live GCC/libatomic peer."""
import argparse
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / 'test/abi_interop/x86_atomic128'
BASIC = ROOT / 'test/jit/atomic_int128_load_store.c'


def run(*argv):
    subprocess.run(list(argv), check=True, timeout=60)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zerocc', type=Path, default=ROOT / 'build/bin/zerocc')
    parser.add_argument('--gcc', default='gcc')
    parser.add_argument('--rt', type=Path, default=ROOT / 'build/sysroot/x86_64/lib/libzerort.a')
    parser.add_argument('--qemu', help='Optional qemu-x86_64 executable for legacy CPU checks')
    args = parser.parse_args()
    zc, rt = args.zerocc.resolve(), args.rt.resolve()
    gcc = shlex.split(args.gcc)
    with tempfile.TemporaryDirectory(prefix='zc-atomic128-') as tmp:
        tmp = Path(tmp)
        driver = tmp / 'driver.o'
        provider = FIXTURE / 'provider.c'
        run(*gcc, '-O2', '-c', FIXTURE / 'gcc_driver.c', '-o', driver)
        for level in range(4):
            opt = f'-O{level}'
            run(zc, '--run', opt, BASIC)
            raw = tmp / 'basic'
            run(zc, opt, BASIC, '-o', raw)
            run(raw)
            if args.qemu:
                for cpu in ('max', 'Nehalem', 'qemu64,-cx16'):
                    run(args.qemu, '-cpu', cpu, raw)
            for mode in ('gcc', 'raw', 'text'):
                obj = tmp / f'provider-{mode}.o'
                exe = tmp / f'interoperation-{mode}'
                if mode == 'gcc':
                    run(*gcc, opt, '-c', provider, '-o', obj)
                elif mode == 'raw':
                    run(zc, opt, '-c', provider, '-o', obj)
                else:
                    asm = tmp / 'provider.s'
                    run(zc, opt, '-S', provider, '-o', asm)
                    run(*gcc, '-c', asm, '-o', obj)
                run(*gcc, '-no-pie', driver, obj, rt, '-pthread', '-latomic', '-o', exe)
                run(exe)
                print(f'{opt} {mode}: both GCC-mixed directions passed', flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
