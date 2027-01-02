#!/usr/bin/env python3
"""Link Cortex-M0 programs with zerocc alone and run them under QEMU.

zerocc compiles, adds the bare-metal startup and its integer helpers, and links.
The image is then reloaded the way a board holds it (every byte at its flash
address, RAM empty), so the startup code has to copy .data itself. Output of the
M0 run must equal the same program built by the host compiler. This is a
user-mode emulator, not a board and not a system boot.
"""

import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
RAM_BYTES = 0x10000


def flash_image(linked):
    """Rewrite a linked ELF so only flash holds content, as on a device."""
    data = linked.read_bytes()
    entry, phoff = struct.unpack_from('<II', data, 24)
    phentsize, phnum = struct.unpack_from('<HH', data, 42)
    loads = []
    for i in range(phnum):
        kind, off, vaddr, paddr, filesz = struct.unpack_from('<IIIII', data, phoff + i * phentsize)
        if kind == 1:
            loads.append((vaddr, paddr, data[off:off + filesz]))
    flash_base = min(v for v, _, _ in loads)
    ram_base = max(v for v, _, _ in loads)
    flash = bytearray()
    for _, paddr, body in loads:
        start = paddr - flash_base
        if len(flash) < start + len(body):
            flash.extend(bytes(start + len(body) - len(flash)))
        flash[start:start + len(body)] = body
    header = bytearray(data[:52])
    struct.pack_into('<III', header, 24, entry, 52, 0)  # no section headers
    struct.pack_into('<HHHHH', header, 42, 32, 2, 40, 0, 0)
    ph = struct.pack('<8I', 1, 0x1000, flash_base, flash_base, len(flash), len(flash), 5, 0x1000)
    ph += struct.pack('<8I', 1, 0x1000, ram_base, ram_base, 0, RAM_BYTES, 6, 0x1000)
    out = bytes(header) + ph
    return out + bytes(0x1000 - len(out)) + bytes(flash)


def main():
    qemu = os.environ.get('QEMU_ARM') or shutil.which('qemu-arm-static') or shutil.which('qemu-arm')
    host = os.environ.get('CC') or shutil.which('gcc')
    zerocc = ROOT / 'build/bin/zerocc'
    if not (qemu and host and zerocc.exists()):
        raise SystemExit('armv6m-link: needs qemu-arm, a host C compiler and build/bin/zerocc')
    source = ROOT / 'test/armv6m_lower/link/helpers.c'
    passed = 0
    with tempfile.TemporaryDirectory(prefix='zc-m0link-') as td:
        wd = Path(td)
        subprocess.run([host, '-O1', '-w', str(source), '-o', str(wd / 'host')], check=True)
        want = subprocess.run([str(wd / 'host')], capture_output=True, timeout=60)
        for level in ('-O0', '-O1', '-O2', '-O3', '-Os'):
            linked, image = wd / 'linked.elf', wd / 'image.elf'
            subprocess.run([str(zerocc), '--target=thumbv6m-none-eabi', '-mcpu=cortex-m0', level,
                            str(source), '-o', str(linked)], check=True, timeout=120)
            image.write_bytes(flash_image(linked))
            image.chmod(0o755)
            got = subprocess.run([qemu, '-cpu', 'cortex-m0', str(image)],
                                 capture_output=True, timeout=120)
            if (got.returncode, got.stdout) != (want.returncode, want.stdout):
                raise SystemExit(f'armv6m-link {level}: exit {got.returncode} '
                                 f'{got.stdout!r}{got.stderr[:200]!r}, host '
                                 f'exit {want.returncode} {want.stdout!r}')
            passed += 1
    print(f'armv6m-link: {passed}/5 images linked by zerocc matched the host under qemu-arm')


if __name__ == '__main__':
    sys.exit(main())
