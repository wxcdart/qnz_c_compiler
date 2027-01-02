#!/usr/bin/env python3
"""Boot a zerocc-built Cortex-M0 image on QEMU's micro:bit machine.

The vector table and linker script are test files; startup, heap, output and
exit come from zero_rt_baremetal_v6m.a. This is an emulator, not a board.
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import bin_tools  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
BOOT = ROOT / 'test/armv6m_lower/boot'


def sh(*args, check=True):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True, timeout=60)
    if check and r.returncode:
        raise SystemExit(f'{args[0]} exited {r.returncode}: {args}\n{r.stdout}{r.stderr}')
    return r


def main():
    assembler, ld, _ = bin_tools()
    qemu = os.environ.get('QEMU_SYSTEM_ARM') or shutil.which('qemu-system-arm')
    gcc = os.environ.get('ARM_GCC') or shutil.which('arm-none-eabi-gcc')
    zerocc = ROOT / 'build/bin/zerocc'
    if not (qemu and gcc and zerocc.exists()):
        raise SystemExit('armv6m-boot: needs qemu-system-arm, arm-none-eabi-gcc (ARM_GCC) '
                         'and build/bin/zerocc')
    libgcc = os.environ.get('ARM_V6M_LIBGCC') or sh(
        gcc, '-mcpu=cortex-m0', '-mthumb', '-print-libgcc-file-name').stdout.strip()
    with tempfile.TemporaryDirectory(prefix='zc-m0boot-') as td:
        wd = Path(td)
        vectors = wd / 'vectors.o'
        sh(assembler, '-mcpu=cortex-m0', '-mthumb', '-o', vectors, BOOT / 'vectors.s')
        for level in range(4):
            obj, elf = wd / 'main.o', wd / 'boot.elf'
            sh(zerocc, '--target=thumbv6m-none-eabi', '-mcpu=cortex-m0', '-ffreestanding',
               f'-O{level}', '-c', BOOT / 'main.c', '-o', obj)
            sh(ld, '-T', BOOT / 'microbit.ld', '-o', elf, vectors, obj,
               ROOT / 'build/lib/zero_rt_baremetal_v6m.a', libgcc)
            r = sh(qemu, '-M', 'microbit', '-nographic', '-monitor', 'none', '-serial', 'null',
                   '-semihosting-config', 'enable=on,target=native', '-kernel', elf, check=False)
            # main returns 42 only after .data, .bss and the heap check out.
            if r.returncode != 42 or 'boot ok' not in r.stdout + r.stderr:
                raise SystemExit(f'-O{level}: exit {r.returncode}, output '
                                 f'{(r.stdout + r.stderr)!r}')
    print('armv6m-boot: 4/4 images booted on QEMU micro:bit, printed and exited 42')


if __name__ == '__main__':
    main()
