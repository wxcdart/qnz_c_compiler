#!/usr/bin/env python3
"""Compare registers, APSR, SP and memory after an A32 word and its Thumb-1 expansion."""

import os
from pathlib import Path
import random
import re
import shlex
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
REGS = tuple(range(13)) + (14,)
WINDOW = 64          # words of memory compared around the stack pointer
SP_AT = 128          # byte offset of the initial SP inside the window
BASE_AT = 192        # byte offset of base registers; +-48 stays above SP
BSS = 0x01000000     # same data address in both images
WORDS_PER_CASE = 16 + WINDOW  # 14 registers, APSR, SP, memory


def run(*args, data=None):
    return subprocess.run(args, input=data, check=True, capture_output=True,
                          timeout=60).stdout


def dp(op, *, c=14, s=0, n=0, d=0, operand=1, imm=False):
    return (c << 28) | (imm << 25) | (op << 21) | (s << 20) | (n << 16) | (d << 12) | operand


def cases():
    # Boundary-heavy values make carry/borrow and signed overflow visible.
    edges = [0, 1, 2, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFE,
             0xFFFFFFFF, 0x01234567, 0x99ABCDEF]
    rng = random.Random(1637)
    for op in range(16):
        for i in range(160):
            s = int(i % 2 == 0 or 8 <= op <= 11)
            n = 0 if op in (13, 15) else rng.choice(REGS)
            m = rng.choice(REGS)
            d = 0 if 8 <= op <= 11 else rng.choice((n, m, rng.choice(REGS)))
            shape = i // 2 % 5
            imm = shape == 4
            operand = m
            if imm:
                operand = rng.randrange(256)
                if not s or op in (2, 3, 4, 5, 6, 10, 11):
                    operand |= rng.randrange(16) << 8
            elif shape:
                sh = rng.choice((1, 7, 16, 31) if shape == 1 else (0, 1, 7, 16, 31))
                operand |= (shape - 1) << 5 | sh << 7
            flags = (i // 10 % 16) << 28 | (i % 2) << 27
            cond = 14 if i % 3 else i // 3 % 14
            regs = [rng.choice(edges) if rng.randrange(2) else rng.getrandbits(32)
                    for _ in REGS]
            yield dp(op, c=cond, s=s, n=n, d=d, operand=operand, imm=imm), flags, regs
    for i in range(192):
        rm, rs = rng.choice(REGS), rng.choice(REGS)
        rd = rng.choice((rm, rs, rng.choice(REGS)))
        flags = (i % 16) << 28
        cond = 14 if i % 3 else i // 3 % 14
        w = cond << 28 | (i % 2) << 20 | rd << 16 | rs << 8 | 0x90 | rm
        yield w, flags, [rng.choice(edges) for _ in REGS]
    for top in (False, True):
        for d in REGS:
            for i, value in enumerate((0, 1, 0x80, 0x100, 0x7F80, 0xABCD, 0xFFFF)):
                w = 0xE3000000 | (top << 22) | (value & 0xF000) << 4 | d << 12 | (value & 0xFFF)
                yield w, (i + d) % 16 << 28, [0xFEDCBA98] * len(REGS)


def memory_cases():
    """(word, flags, regs). A string register value is an assembler expression."""
    rng = random.Random(1638)

    def regs():
        return [rng.getrandbits(32) for _ in REGS]

    def put(values, r, v):
        values[REGS.index(r)] = v

    # (name, misc, bit22 byte, load, sh, size)
    forms = [('str', 0, 0, 0, 0, 4), ('ldr', 0, 0, 1, 0, 4), ('strb', 0, 1, 0, 0, 1),
             ('ldrb', 0, 1, 1, 0, 1), ('strh', 1, 0, 0, 1, 2), ('ldrh', 1, 0, 1, 1, 2),
             ('ldrsb', 1, 0, 1, 2, 1), ('ldrsh', 1, 0, 1, 3, 2)]
    for _, misc, byte, load, sh, size in forms:
        for i in range(120):
            mode = i % 3            # 0 offset, 1 pre-index writeback, 2 post-index
            reg = (i // 3) % 2
            up = (i // 6) % 2
            use_sp = mode == 0 and i % 5 == 0
            rn = 13 if use_sp else rng.choice(REGS)
            rm = rng.choice([r for r in REGS if r != rn])
            rt = rng.choice([r for r in REGS if not (mode and r == rn)])
            if mode == 0 and i % 7 == 0 and not use_sp:
                rt = rn
            values = regs()
            if use_sp:
                up = 1  # nothing below SP is a valid access
            else:
                put(values, rn, f'window + {BASE_AT}')
            offset = rng.randrange(0, 48 // size) * size
            shift = 0
            if reg:
                shift = rng.choice((0, 1, 2)) if not misc else 0
                step = rng.randrange(0, 12)
                while (step << shift) % size:
                    step += 1
                put(values, rm, step)
            cond = 14 if i % 4 else rng.randrange(14)
            w = cond << 28 | (mode != 2) << 24 | up << 23 | (mode == 1) << 21 | load << 20
            w |= rn << 16 | rt << 12
            if misc:
                w |= 0x90 | sh << 5
                w |= rm if reg else 1 << 22 | (offset & 0xF0) << 4 | (offset & 15)
            else:
                w |= 1 << 26 | byte << 22
                w |= 1 << 25 | shift << 7 | rm if reg else offset
            yield w, (i % 16) << 28, values
    lists = [1 << r for r in REGS] + [0x501F, 0x4800, 0x100F, 0x0F00, 0x5F00, 0x40F0,
                                      0x00FF, 0x5FFF, 0x1F80, 0x4001]
    lists += [sum(1 << r for r in rng.sample(REGS, rng.randrange(1, 14))) for _ in range(60)]
    # The single-register push and pop spellings.
    for i, r in enumerate(REGS * 2):
        base = 0x052D0004 if i < len(REGS) else 0x049D0004
        yield (14 if i % 3 else i % 14) << 28 | base | r << 12, (i % 16) << 28, regs()
    for load in (0, 1):
        for i, regs_list in enumerate(lists):
            cond = 14 if i % 4 else rng.randrange(14)
            base = 0xE8BD0000 if load else 0xE92D0000
            yield base & 0x0FFFFFFF | cond << 28 | regs_list, (i % 16) << 28, regs()


def unaligned_cases():
    """LDR, LDRH, LDRSH, STR and STRH through misaligned addresses."""
    rng = random.Random(1646)
    # (bit22, load, sh, misc)
    forms = [(0, 1, 0, 0), (0, 0, 0, 0), (0, 1, 1, 1), (0, 1, 3, 1), (0, 0, 1, 1)]
    for byte, load, sh, misc in forms:
        for i in range(96):
            mode = i % 3            # 0 offset, 1 pre-index writeback, 2 post-index
            up = (i // 6) % 2
            use_sp = mode == 0 and i % 5 == 0
            rn = 13 if use_sp else rng.choice(REGS)
            rt = rng.choice([r for r in REGS if not (mode and r == rn)])
            values = [rng.getrandbits(32) for _ in REGS]
            if use_sp:
                up = 1
            else:
                values[REGS.index(rn)] = f'window + {BASE_AT + i % 4}'
            offset = rng.randrange(40)
            cond = 14 if i % 4 else rng.randrange(14)
            w = cond << 28 | (mode != 2) << 24 | up << 23 | (mode == 1) << 21 | load << 20
            w |= rn << 16 | rt << 12
            if misc:
                w |= 0x90 | sh << 5 | 1 << 22 | (offset & 0xF0) << 4 | (offset & 15)
            else:
                w |= 1 << 26 | byte << 22 | offset
            yield w, (i % 16) << 28, values


def shift_extend_cases():
    rng = random.Random(1639)
    amounts = [0, 1, 2, 7, 31, 32, 33, 63, 255, 256, 0x120, 0xFFFFFF00, 0x80000001]
    edges = [0, 1, 0x80, 0x7F, 0x8000, 0x7FFF, 0x80000000, 0xFFFFFFFF, 0x12348081]
    for i in range(640):
        rd, rm, rs = (rng.choice(REGS) for _ in range(3))
        values = [rng.choice(edges) if rng.randrange(2) else rng.getrandbits(32) for _ in REGS]
        values[REGS.index(rs)] = rng.choice(amounts)
        cond = 14 if i % 3 else rng.randrange(14)
        w = cond << 28 | 0x01A00010 | (i % 2) << 20 | rd << 12 | rs << 8 | (i // 2 % 4) << 5 | rm
        yield w, (i // 8 % 16) << 28, values
    for i in range(240): # MLA
        rd, rm, rs, ra = (rng.choice(REGS) for _ in range(4))
        cond = 14 if i % 3 else rng.randrange(14)
        values = [rng.getrandbits(32) for _ in REGS]
        yield (cond << 28 | 0x00200090 | rd << 16 | ra << 12 | rs << 8 | rm,
               (i % 16) << 28, values)
    for op in (0x06AF0070, 0x06BF0070, 0x06EF0070, 0x06FF0070):
        for i in range(80):
            rd, rm = rng.choice(REGS), rng.choice(REGS)
            values = [rng.choice(edges) if rng.randrange(2) else rng.getrandbits(32) for _ in REGS]
            cond = 14 if i % 3 else rng.randrange(14)
            yield cond << 28 | op | rd << 12 | rm, (i % 16) << 28, values
    # ADD Rd, SP, #v for every Rd, across each way it is lowered.
    for i, (v, imm12) in enumerate(((0, 0), (3, 3), (28, 28), (255, 255), (1016, 0xFFE),
                                    (1020, 0xFFF), (1024, 0xB01), (4096, 0xA01))):
        for rd in REGS:
            values = [rng.getrandbits(32) for _ in REGS]
            cond = 14 if (i + rd) % 3 else (i + rd) % 14
            yield cond << 28 | 0x028D0000 | rd << 12 | imm12, (rd + i) % 16 << 28, values
    # MSR APSR_nzcvq, Rm, as the soft-float expansion restores flags.
    for rm in REGS * 4:
        values = [rng.getrandbits(32) for _ in REGS]
        values[REGS.index(rm)] = rng.randrange(16) << 28
        yield 0xE128F000 | rm, rng.randrange(16) << 28, values


def check_control(harness, assembler, dump, wd):
    """BX/BLX and branch slots against the assembler's encoding of the same text."""
    conds = ('eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le')
    words, lines = [], []
    for reg in list(range(13)) + [14]:
        for link, base in (('', 0xE12FFF10), ('l', 0xE12FFF30)):
            words.append(base | reg)
            lines.append(f'b{link}x r{reg}')
    got = run(harness, data=''.join(f'{w:08x}\n' for w in words).encode()).decode().splitlines()
    # Slot offsets around every split of the BL immediate.
    offsets = [0, 2, 4, 6, 100, -2, -4, -100]
    for bit in (11, 12, 22, 23):
        offsets += [(1 << bit) + d for d in (-2, 0, 2, 4, 6)]
        offsets += [-(1 << bit) + d for d in (-2, 0, 2, 4, 6)]
    slots = [(c, o) for c in (14, *range(14)) for o in offsets]
    # First and last reachable offsets, then just past them.
    limit = 1 << 24
    slots += [(14, -limit + 4), (14, limit + 2), (0, -limit + 6), (0, limit + 4)]
    bad = [(14, -limit + 2), (14, limit + 4), (0, -limit + 4), (0, limit + 6), (14, 3), (15, 0)]
    enc = run(harness, '--slots',
              data=''.join(f'{c} {o}\n' for c, o in slots + bad).encode()).decode().splitlines()
    if len(got) != len(words) or enc[len(slots):] != ['refused'] * len(bad):
        raise SystemExit('control encoders lost a response or accepted a bad slot')
    for c, o in slots:
        if c < 14:
            # b<inverse> over the 4-byte BL.
            lines.append(f'b{conds[c ^ 1]}.n . + 6')
            lines.append(f'bl . + ({o - 2})')
        else:
            lines.append(f'bl . + ({o})')
    src, obj = wd / 'ctl.s', wd / 'ctl.o'
    src.write_text('.syntax unified\n.thumb\n' + '\n'.join(lines) + '\n', encoding='ascii')
    # ARMv6-M BL reaches +-16 MB like ARMv7-M, but GNU as limits it to +-4 MB
    # under armv6s-m. The encodings are the same, so armv7-m is the oracle.
    run(assembler, '-march=armv7-m', '-o', obj, src)
    binary = wd / 'ctl.bin'
    run(dump.replace('objdump', 'objcopy'), '-O', 'binary', '-j', '.text', obj, binary)
    data = binary.read_bytes()
    want = [h for row in got + enc[:len(slots)] for h in (int(x, 16) for x in row.split())]
    have = list(struct.unpack(f'<{len(data) // 2}H', data))
    # The section may be padded to its alignment.
    if have[:len(want)] != want or len(have) - len(want) > 1:
        at = next((i for i, (a, b) in enumerate(zip(want, have)) if a != b), len(want))
        raise SystemExit(f'control encoding differs from the assembler at halfword {at}')
    return len(words) + len(slots), len(bad)


def literal(value):
    return value if isinstance(value, str) else f'{value:#x}'


def assembly(spec, sequences, thumb):
    mode = '.thumb\n.thumb_func' if thumb else '.arm'
    out = ['.syntax unified', '.text', '.global _start', mode, '_start:']
    for i, ((w, flags, regs), encoded) in enumerate(zip(spec, sequences, strict=True)):
        offset = WORDS_PER_CASE * 4 * i
        # Refill the window, then point SP into its middle.
        out += ['ldr r0, =window', 'ldr r1, =pattern', f'movs r2, #{WINDOW}',
                f'.Lfill{i}:', 'ldr r3, [r1]', 'str r3, [r0]', 'adds r1, #4', 'adds r0, #4',
                'subs r2, #1', f'bne .Lfill{i}', f'ldr r0, =window + {SP_AT}', 'mov sp, r0']
        high = list(zip(REGS[8:], regs[8:]))
        for r, value in high:
            out += [f'ldr r0, ={literal(value)}', f'mov r{r}, r0']
        out += [f'ldr r0, ={flags:#x}', 'msr APSR_nzcvq, r0']
        out += [f'ldr r{r}, ={literal(value)}' for r, value in enumerate(regs[:8])]
        out.append(f'.type case_{i}, %function')
        if thumb:
            out.append('.thumb_func')
        out.append(f'case_{i}:')
        if thumb:
            at = 0
            while at < len(encoded):
                h = encoded[at]
                if h >= 0xE800:
                    out.append(f'.inst.w 0x{h:04x}{encoded[at + 1]:04x}')
                    at += 2
                else:
                    out.append(f'.inst.n 0x{h:04x}')
                    at += 1
        else:
            out.append(f'.inst 0x{w:08x}')
        out += [f'done_{i}:', f'.size case_{i}, . - case_{i}', 'push {r0-r7}']
        out += [f'mov r{r}, r{live}' for r, (live, _) in enumerate(high)]
        out += ['mrs r6, APSR', f'ldr r7, =results + {offset}', 'stmia r7!, {r0-r6}']
        for off in range(0, 32, 4):
            out += [f'ldr r6, [sp, #{off}]', f'str r6, [r7, #{off}]']
        out += ['add sp, sp, #32', 'mov r0, sp', 'str r0, [r7, #32]', 'adds r7, #36',
                'ldr r0, =window', f'movs r2, #{WINDOW}', f'.Lcopy{i}:', 'ldr r3, [r0]',
                'str r3, [r7]', 'adds r0, #4', 'adds r7, #4', 'subs r2, #1', f'bne .Lcopy{i}',
                f'b .Lnext{i}', '.ltorg', f'.Lnext{i}:']
    out += ['movs r0, #1', 'ldr r1, =results', f'ldr r2, ={len(spec) * WORDS_PER_CASE * 4}',
            'movs r7, #4', 'svc #0', 'movs r0, #0', 'movs r7, #1', 'svc #0', '.ltorg',
            '.balign 4', 'pattern:']
    # High bits set in many bytes, so signed loads see both signs.
    out += [f'.word {(0x8192A3B4 + 0x13579BDF * k) & 0xFFFFFFFF:#x}' for k in range(WINDOW)]
    out += ['.bss', '.balign 8', 'window:', f'.space {WINDOW * 4}',
            'results:', f'.space {len(spec) * WORDS_PER_CASE * 4}']
    return '\n'.join(out) + '\n'


def bin_tools():
    prefix = os.environ.get('ARM_BINUTILS_PREFIX')
    if prefix:
        return (prefix + 'as', prefix + 'ld', prefix + 'objdump')
    for candidate in ('arm-linux-gnueabihf-', 'arm-none-eabi-', 'arm-linux-'):
        paths = tuple(shutil.which(candidate + x) for x in ('as', 'ld', 'objdump'))
        if all(paths):
            return paths
    raise SystemExit('armv6m-lower: missing ARM binutils (set ARM_BINUTILS_PREFIX)')


def check_disassembly(dis, enc):
    allowed = {'adds', 'adcs', 'ands', 'asrs', 'bics', 'cmn', 'cmp', 'eors', 'lsls', 'lsrs',
               'mov', 'movs', 'mrs', 'msr', 'muls', 'mvns', 'orrs', 'pop', 'push', 'sbcs', 'subs',
               'tst', 'nop', 'uxth', 'uxtb', 'sxth', 'sxtb', 'rors', 'ldr', 'str', 'ldrb', 'strb', 'ldrh', 'strh', 'ldrsb', 'ldrsh', 'add', 'sub', 'beq', 'bne', 'bcs', 'bcc', 'bmi', 'bpl', 'bvs',
               'bvc', 'bhi', 'bls', 'bge', 'blt', 'bgt', 'ble', 'b'}
    seen = {}
    case = None
    for line in dis.splitlines():
        if re.match(r'^\S+ <[^>]+>:$', line):
            label = re.search(r'<case_(\d+)>:', line)
            case = int(label[1]) if label else None
            if case is not None:
                seen[case] = 0
        if case is not None:
            m = re.match(r'^\s*[0-9a-f]+:\s+([0-9a-f]{4})(?: ([0-9a-f]{4}))?\s+([a-z][.a-z0-9]*)', line)
            if m:
                op = m[3].removesuffix('.n')
                if op not in allowed or bool(m[2]) != (op in {'mrs', 'msr'}):
                    raise SystemExit(f'non-ARMv6-M opcode in lowered sequence: {line}')
                else:
                    seen[case] += 2 if m[2] else 1
    for i, encoded in enumerate(enc):
        if seen.get(i) != len(encoded):
            raise SystemExit(f'case {i}: decoded {seen.get(i)} of {len(encoded)} halfwords')


def main():
    assembler, ld, dump = bin_tools()
    qemu = os.environ.get('QEMU_ARM') or shutil.which('qemu-arm') or shutil.which('qemu-arm-static')
    if not qemu:
        raise SystemExit('armv6m-lower: missing qemu-arm (set QEMU_ARM)')
    spec = list(cases()) + list(memory_cases()) + list(shift_extend_cases())
    # LDRD, STRD, LDM/STM other than push/pop, PC and SP transfers,
    # writeback into the transferred register or SP, shifted (non-LSL) index.
    refused = [0xE1C000D0, 0xE1C000F0, 0xE8900003, 0xE8A00003, 0xE8BD8000, 0xE92D2000,
               0xE590F000, 0xE580D000, 0xE5B00004, 0xE7900021, 0xE6B00004,
               0xE4B00004, 0xE59F0000, 0xEA000000,
               # Register-shifted ADD, MUL-space MOV, rotated and 16-bit-pair extends,
               # extend with an addend, BX PC, BX SP, MOV PC by a register shift.
               0xE0810312, 0xE6AF0470, 0xE68F0070, 0xE6CF0070, 0xE6A10070,
               0xE12FFF1F, 0xE12FFF1D, 0xE1A0F211, 0xEF000000, 0xEE300A00, 0xE710F110, 0xE1901F9F, 0xE1801F92,
               0xE1A00060,  0xE0800211, 0xE1A0000F, 0xF3000000]
    with tempfile.TemporaryDirectory(prefix='zc-armv6m-') as td:
        wd = Path(td)
        harness = wd / 'probe'
        run(*shlex.split(os.environ.get('HOST_CC', 'cc')), '-std=c11', '-Wall', '-Wextra', '-Werror',
            '-I' + str(ROOT / 'src'), ROOT / 'test/armv6m_lower/probe.c',
            ROOT / 'src/zero_cc/isa/aarch32/armv6m_lower.c', '-o', harness)
        words = [w for w, _, _ in spec] + refused
        # The same transfers, and misaligned ones, with the address check on.
        any_spec = list(memory_cases()) + list(unaligned_cases())
        any_rows = run(harness, '--any',
                       data=''.join(f'{w:08x}\n' for w, _, _ in any_spec).encode()
                       ).decode().splitlines()
        listing = run(harness, data=''.join(f'{w:08x}\n' for w in words).encode()).decode().splitlines()
        if len(listing) != len(words) or listing[len(spec):] != ['refused'] * len(refused):
            raise SystemExit('lowerer accepted an unsupported instruction or lost a response')
        controls, bad_slots = check_control(harness, assembler, dump, wd)
        enc = []
        for w, row in zip(words[:len(spec)], listing[:len(spec)], strict=True):
            if row == 'refused':
                raise SystemExit(f'unexpected refusal on A32 0x{w:08x}')
            enc.append([int(h, 16) for h in row.split()])
        for (w, _, _), row in zip(any_spec, any_rows, strict=True):
            if row == 'refused':
                raise SystemExit(f'unexpected refusal with address checks on A32 0x{w:08x}')
            enc.append([int(h, 16) for h in row.split()])
        spec += any_spec
        answers = []
        for thumb, arch, cpu in ((False, 'armv7-a', 'cortex-a15'), (True, 'armv6s-m', 'cortex-m0')):
            asm, obj, elf = wd / 'code.s', wd / 'code.o', wd / 'code'
            asm.write_text(assembly(spec, enc, thumb), encoding='ascii')
            run(assembler, '-march=' + arch, '-o', obj, asm)
            run(ld, '-e', '_start', f'-Tbss={BSS:#x}', '-o', elf, obj)
            if thumb:
                dis = run(dump, '-d', elf).decode()
                check_disassembly(dis, enc)
            answers.append(run(qemu, '-cpu', cpu, elf))
        size = struct.calcsize(f'<{WORDS_PER_CASE}I')
        if any(len(a) != len(spec) * size for a in answers):
            raise SystemExit(f'short QEMU output: {[len(a) for a in answers]} bytes')
        for i, (w, _, _) in enumerate(spec):
            a, b = (struct.unpack_from(f'<{WORDS_PER_CASE}I', reply, i * size) for reply in answers)
            # A32 and Thumb require parity for NZCVQ, not reserved/status bits.
            # Below the lower of the two SPs is scratch space.
            live = 16 + max(0, (min(a[15], BSS + SP_AT) - BSS) // 4)
            if (a[:6] != b[:6] or (a[6] ^ b[6]) & 0xF8000000 or a[7:16] != b[7:16]
                    or a[live:] != b[live:]):
                diff = [(k, hex(x), hex(y)) for k, (x, y) in enumerate(zip(a, b)) if x != y]
                raise SystemExit(f'case {i}, A32 0x{w:08x}, SP {a[15]:#x}: (index, A32, Thumb) {diff[:8]}')
    print(f'armv6m-lower: {len(spec)}/{len(spec)} register, NZCVQ, SP and memory cases passed; '
          f'{len(refused)}/{len(refused)} unsupported words refused; '
          f'{controls}/{controls} BX/BLX and branch-slot encodings match the assembler, '
          f'{bad_slots}/{bad_slots} bad slots refused')


if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as ex:
        raise SystemExit(f'{ex.cmd[0]} exited {ex.returncode}:\n' +
                         ex.stderr.decode(errors='replace')) from ex
