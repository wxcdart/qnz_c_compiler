#!/usr/bin/env python3
"""Run the split-TU RV64 LP64D float ABI regression with GCC and QEMU."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gcc', required=True, help='RV64 Linux GCC with static LP64D libc')
    parser.add_argument('--qemu', default='qemu-riscv64-static')
    parser.add_argument('--zerocc', default='./build/bin/zerocc')
    parser.add_argument('--overflow', action='store_true', help='run named FP overflow cases instead')
    args = parser.parse_args()
    fixture_name = 'riscv64_overflow' if args.overflow else 'riscv64'
    fixtures = Path(__file__).resolve().parents[2] / 'test/abi_interop' / fixture_name

    def run(*argv):
        subprocess.run(argv, check=True, timeout=30)

    with tempfile.TemporaryDirectory(prefix='rv64-float-abi-') as folder:
        output = Path(folder)
        app = output / 'mixed'
        sides = ('caller', 'callee')
        gcc = {side: output / f'{side}-gcc.o' for side in sides}
        zc = {side: output / f'{side}-zc.o' for side in sides}
        for side in sides:
            run(args.gcc, '-O2', '-c', fixtures / f'{side}.c', '-o', gcc[side])
        run(args.gcc, '-static', gcc['caller'], gcc['callee'], '-o', app)
        run(args.qemu, app)
        for opt in ('-O0', '-O1', '-O2', '-O3'):
            for mode in ('raw', 'text'):
                for side in sides:
                    source = fixtures / f'{side}.c'
                    compile_zc = (args.zerocc, '--target', 'riscv64', opt)
                    if mode == 'raw':
                        run(*compile_zc, '-c', source, '-o', zc[side])
                    else:
                        asm = output / f'{side}.s'
                        run(*compile_zc, '-S', source, '-o', asm)
                        run(args.gcc, '-c', asm, '-o', zc[side])
                for caller, callee in ((zc['caller'], gcc['callee']), (gcc['caller'], zc['callee'])):
                    run(args.gcc, '-static', caller, callee, '-o', app)
                    print(f'{opt} {mode}: {caller.name} -> {callee.name}', flush=True)
                    run(args.qemu, app)
        print('16 mixed RV64 LP64D runs passed; GCC control passed')


if __name__ == '__main__':
    main()
