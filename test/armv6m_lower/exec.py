#!/usr/bin/env python3
"""Compile C with zerocc for Cortex-M0, link it and run it under QEMU user mode.

The GCC reference is the same source built for the same core. This checks
compiler output and AAPCS interop, not a bare-metal boot.
"""

import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import bin_tools  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / 'test/armv6m_lower/exec'
STRING_C = ROOT / 'zero_rt/core/string.c'
ZC = ['--target=thumbv6m-none-eabi', '-mcpu=cortex-m0', '-ffreestanding']
REFUSALS = {
    'atomic add': '_Atomic int a; void f(void) { a += 1; }',
}


def sh(*args, check=True):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True, timeout=60)
    if check and r.returncode:
        raise SystemExit(f'{args[0]} exited {r.returncode}: {args}\n{r.stdout}{r.stderr}')
    return r


def check_v6m(dump, obj, what):
    """BL, MRS, MSR and DMB are the only 32-bit ARMv6-M instructions emitted."""
    for line in sh(dump, '-d', obj).stdout.splitlines():
        m = re.match(r'^\s*[0-9a-f]+:\s+[0-9a-f]{4} [0-9a-f]{4}\s+(\S+)', line)
        if m and m[1] not in ('bl', 'mrs', 'msr', 'dmb'):
            raise SystemExit(f'{what}: not ARMv6-M: {line}')


def check_line_table(dump, obj, what):
    """Every -g line row must start an instruction."""
    starts = {int(m[1], 16) for m in re.finditer(
        r'^\s*([0-9a-f]+):\s', sh(dump, '-d', obj).stdout, re.M)}
    rows = [int(m[1], 16) for m in re.finditer(
        r'^\S+\s+\d+\s+(0x[0-9a-f]+|0)\b',
        sh(dump, '--dwarf=decodedline', obj).stdout, re.M)]
    if not rows or any(a not in starts for a in rows):
        raise SystemExit(f'{what}: bad line table ({len(rows)} rows)')


def main():
    assembler, ld, dump = bin_tools()
    qemu = os.environ.get('QEMU_ARM') or shutil.which('qemu-arm') or shutil.which('qemu-arm-static')
    gcc = os.environ.get('ARM_GCC') or shutil.which('arm-none-eabi-gcc') \
        or shutil.which('arm-linux-gnueabihf-gcc')
    zerocc = ROOT / 'build/bin/zerocc'
    if not (qemu and gcc and zerocc.exists()):
        raise SystemExit('armv6m-exec: needs qemu-arm, an ARM gcc (ARM_GCC) and build/bin/zerocc')
    m0 = ['-march=armv6s-m', '-mthumb', '-mfloat-abi=soft', '-ffreestanding',
          '-fno-tree-loop-distribute-patterns', '-fno-jump-tables', '-fno-stack-protector',
          '-fno-pic', '-fno-pie']
    with tempfile.TemporaryDirectory(prefix='zc-m0-') as td:
        wd = Path(td)
        start = wd / 'start.o'
        sh(assembler, '-march=armv6s-m', '-o', start, SRC / 'start.s')

        libgcc = os.environ.get('ARM_V6M_LIBGCC') or \
            sh(gcc, *m0, '-print-libgcc-file-name').stdout.strip()

        def build_and_run(objects):
            # libgcc supplies the integer and floating-point helpers.
            sh(ld, '-o', wd / 'a.elf', start, *objects, libgcc)
            return sh(qemu, '-cpu', 'cortex-m0', wd / 'a.elf', check=False).returncode

        runs = 0
        for name, gcc_side in (('basic', None), ('wide', None), ('mixed_zc', 'mixed_gcc'),
                               ('float_zc', 'float_gcc'), ('strings', 'zero_rt'),
                               ('packed', None)):
            # Reference: everything built by GCC.
            objects = []
            for part in filter(None, (name, gcc_side)):
                source = STRING_C if part == 'zero_rt' else SRC / f'{part}.c'
                sh(gcc, *m0, '-O1', '-c', source, '-o', wd / f'ref_{part}.o')
                objects.append(wd / f'ref_{part}.o')
            want = build_and_run(objects)
            for level in range(4):
                obj = wd / f'{name}{level}.o'
                sh(zerocc, *ZC, f'-O{level}', '-c', SRC / f'{name}.c', '-o', obj)
                check_v6m(dump, obj, f'{name} -O{level}')
                support = objects[1:]
                if gcc_side == 'zero_rt':  # the runtime is zerocc-built too
                    rt = wd / f'string{level}.o'
                    sh(zerocc, *ZC, f'-O{level}', '-I', ROOT / 'zero_rt', '-c', STRING_C,
                       '-o', rt)
                    check_v6m(dump, rt, f'string.c -O{level}')
                    support = [rt]
                got = build_and_run([obj] + support)
                if got != want:
                    raise SystemExit(f'{name} -O{level}: exit {got}, GCC reference {want}')
                runs += 1
                if level in (0, 2):  # -g drops some passes, so run it too
                    sh(zerocc, *ZC, f'-O{level}', '-g', '-c', SRC / f'{name}.c', '-o', obj)
                    check_v6m(dump, obj, f'{name} -O{level} -g')
                    check_line_table(dump, obj, f'{name} -O{level} -g')
                    got = build_and_run([obj] + support)
                    if got != want:
                        raise SystemExit(f'{name} -O{level} -g: exit {got}, GCC reference {want}')
                    runs += 1
        # The heap from the M0 archive, against the host toolchain's libc.
        archive = ROOT / 'build/lib/zero_rt_baremetal_v6m.a'
        host = wd / 'rt_ref'
        # arm-none-eabi-gcc cannot build a Linux program, so this one may differ.
        hosted = os.environ.get('ARM_HOSTED_GCC') or shutil.which('arm-linux-gnueabihf-gcc') or gcc
        sh(hosted, '-static', '-O1', SRC / 'rt.c', '-o', host)
        want = sh(qemu, host, check=False).returncode
        area = wd / 'area.o'
        (wd / 'area.c').write_text('char zc_heap_area[65536];\n', encoding='ascii')
        sh(zerocc, *ZC, '-c', wd / 'area.c', '-o', area)
        libgcc = sh(gcc, *m0, '-print-libgcc-file-name').stdout.strip()
        libgcc = os.environ.get('ARM_V6M_LIBGCC') or libgcc
        for level in range(4):
            obj = wd / f'rt{level}.o'
            sh(zerocc, *ZC, f'-O{level}', '-c', SRC / 'rt.c', '-o', obj)
            got = build_and_run([obj, area, archive, '--defsym=_ebss=zc_heap_area',
                                 '--defsym=_stack_top=zc_heap_area+65536'])
            if got != want:
                raise SystemExit(f'rt -O{level}: exit {got}, host reference {want}')
            runs += 1
        check_v6m(dump, archive, 'zero_rt_baremetal_v6m.a')
        for what, code in REFUSALS.items():
            src, obj = wd / 'r.c', wd / 'r.o'
            obj.unlink(missing_ok=True)
            src.write_text(code + '\n', encoding='ascii')
            r = sh(zerocc, *ZC, '-c', src, '-o', obj, check=False)
            if r.returncode == 0 or obj.exists():
                raise SystemExit(f'{what}: expected a refusal and no object')
        src.write_text('int x;\n', encoding='ascii')
        for extra in ('-S', '-fPIC'):
            if sh(zerocc, *ZC, extra, '-c', src, '-o', obj, check=False).returncode == 0:
                raise SystemExit(f'{extra}: expected a refusal')
    print(f'armv6m-exec: {runs}/{runs} compiled programs match GCC on an emulated Cortex-M0; '
          f'{len(REFUSALS) + 2}/{len(REFUSALS) + 2} unsupported inputs refused')


if __name__ == '__main__':
    main()
