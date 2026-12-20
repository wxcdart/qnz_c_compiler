#!/usr/bin/env python3
"""Compare emitted Win64 UNWIND_INFO against disassembled prologue effects.

This checker covers the prologue instruction forms in the regression fixture,
not arbitrary machine code. It reads .pdata and .xdata itself, independently
of binutils's version-dependent unwind annotation printer.
"""

import argparse
from pathlib import Path
import re
import struct
import subprocess
import tempfile


REGS = ('rax', 'rcx', 'rdx', 'rbx', 'rsp', 'rbp', 'rsi', 'rdi',
        'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15')
NONVOL = ('rbx', 'rbp', 'rsi', 'rdi', 'r12', 'r13', 'r14', 'r15')
LINE = re.compile(r'^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2}\s+)+)(\S+)(?:\s+(.*))?$')
SAVE = re.compile(r'^(QWORD|XMMWORD) PTR \[(rsp|rbp)([+-]0x[0-9a-f]+)?\],(\w+)$')
FRAME = re.compile(r'^rbp,\[rsp(\+0x[0-9a-f]+)?\]$')
RESTORE = re.compile(r'^(\w+),(QWORD|XMMWORD) PTR \[(rsp|rbp)([+-]0x[0-9a-f]+)?\]$')
NONVOL_XMM = tuple(f'xmm{reg}' for reg in range(6, 16))


def unwind_records(data):
    pe, = struct.unpack_from('<I', data, 60)
    _, n_sections, _, _, _, opt_len, _ = struct.unpack_from('<HHIIIHH', data, pe + 4)
    opt = pe + 24
    image, = struct.unpack_from('<Q', data, opt + 24)
    table, length = struct.unpack_from('<II', data, opt + 112 + 3 * 8)
    sections = [struct.unpack_from('<8sIIII', data, opt + opt_len + 40 * i)
                for i in range(n_sections)]

    def rva_to_off(rva, expected):
        for name, _, start, raw_len, raw_off in sections:
            if name.rstrip(b'\0') == expected and start <= rva < start + raw_len:
                return raw_off + rva - start
        raise ValueError(f'RVA 0x{rva:x} is not in {expected!r}')

    if not length or length % 12:
        raise ValueError(f'invalid exception table length {length}')
    off = rva_to_off(table, b'.pdata')
    last_end = 0
    for pos in range(off, off + length, 12):
        begin, end, info = struct.unpack_from('<III', data, pos)
        if begin < last_end or end <= begin or info % 4:
            raise ValueError('unordered or invalid RUNTIME_FUNCTION entry')
        last_end = end
        uw = rva_to_off(info, b'.xdata')
        version, size, count, frame = struct.unpack_from('<BBBB', data, uw)
        if version != 1:
            raise ValueError(f'unsupported unwind version/flags 0x{version:02x}')
        codes = list(struct.unpack_from(f'<{count}H', data, uw + 4))
        parsed = []
        while codes:
            slot = codes.pop(0)
            code_end, op, extra = slot & 255, (slot >> 8) & 15, slot >> 12
            if op == 0:
                action = ('push', REGS[extra])
            elif op == 1 and extra == 0:
                action = ('alloc', 8 * codes.pop(0))
            elif op == 1 and extra == 1:
                action = ('alloc', codes.pop(0) | (codes.pop(0) << 16))
            elif op == 2:
                action = ('alloc', 8 * (extra + 1))
            elif op == 3 and extra == 0 and frame & 15:
                action = ('frame', REGS[frame & 15], (frame >> 4) * 16)
            elif op == 4:
                action = ('save', REGS[extra], 8 * codes.pop(0))
            elif op == 5:
                action = ('save', REGS[extra], codes.pop(0) | (codes.pop(0) << 16))
            elif op == 8:
                action = ('save', f'xmm{extra}', 16 * codes.pop(0))
            elif op == 9:
                action = ('save', f'xmm{extra}', codes.pop(0) | (codes.pop(0) << 16))
            else:
                raise ValueError(f'unexpected unwind op {op}, info {extra}')
            if not 0 < code_end <= size or (parsed and code_end >= parsed[-1][0]):
                raise ValueError('unwind code offsets are outside or unordered within the prologue')
            parsed.append((code_end, action))
        if bool(frame) != any(action[0] == 'frame' for _, action in parsed):
            raise ValueError('frame header and unwind operations disagree')
        yield image + begin, image + end, size, list(reversed(parsed))


def normalized(operands):
    return re.sub(r'\s*,\s*', ',', operands)


def probe_prefix(insns, start):
    """Return the next index and fixed bytes covered by exactly this loop."""
    if len(insns) - start < 6:
        raise ValueError('truncated fixed-frame probe')
    rows = insns[start:start + 6]
    op = [(mnemonic, normalized(operands)) for _, _, mnemonic, operands in rows]
    pages = re.fullmatch(r'r11d,(0x[0-9a-f]+)', op[1][1]) if op[1][0] == 'mov' else None
    wanted = [('sub', 'rax,0x1000'), ('cmp', 'BYTE PTR [rax],0x0'), ('dec', 'r11d')]
    branch, dest = op[5]
    if (op[0] != ('mov', 'rax,rsp') or not pages or int(pages[1], 16) == 0 or
            op[2:5] != wanted or branch not in ('jne', 'jnz') or int(dest, 16) != rows[2][0]):
        raise ValueError('unexpected fixed-frame probe instruction or branch target')
    actual = 4096 * int(pages[1], 16)
    i = start + 6
    if i < len(insns) and insns[i][2] == 'cmp':
        tail = re.fullmatch(r'BYTE PTR \[rax-(0x[0-9a-f]+)\],0x0', normalized(insns[i][3]))
        if not tail or not 0 < int(tail[1], 16) < 4096:
            raise ValueError('invalid short final frame probe')
        actual += int(tail[1], 16)
        i += 1
    if i >= len(insns) or (insns[i][2], normalized(insns[i][3])) != ('sub', f'rsp,0x{actual:x}'):
        raise ValueError('fixed frame probe does not cover the actual stack allocation')
    return i


def verify_body_probes(rows):
    """Any large immediate body allocation must touch the fixed SP first
    and then use the same checked descending guard-page probe."""
    for stop, (_, _, op, operands) in enumerate(rows):
        alloc = re.fullmatch(r'rsp,(0x[0-9a-f]+)', normalized(operands)) if op == 'sub' else None
        if not alloc or int(alloc[1], 16) < 4096:
            continue
        start = next((j for j in range(stop - 1, max(-1, stop - 9), -1)
                      if (rows[j][2], normalized(rows[j][3])) == ('mov', 'rax,rsp')), None)
        if (start is None or start == 0 or
                (rows[start - 1][2], normalized(rows[start - 1][3])) != ('cmp', 'BYTE PTR [rsp],0x0')):
            raise ValueError('missing fixed-SP touch or body allocation probe')
        if probe_prefix(rows, start) != stop:
            raise ValueError('body allocation does not match its probe')


def actual_prologue(insns, begin, size):
    rows = [row for row in insns if begin <= row[0] < begin + size]
    actions = []
    rsp = 0
    rbp = None
    end = begin
    i = 0
    while i < len(rows):
        pc, width, mnemonic, operands = rows[i]
        if pc != end:
            raise ValueError('gap in disassembled prologue')
        end = pc + width
        offset = end - begin
        operands = normalized(operands)
        save = SAVE.fullmatch(operands) if mnemonic in ('mov', 'movups') else None
        frame = FRAME.fullmatch(operands) if mnemonic == 'lea' else None
        if mnemonic == 'push' and operands in NONVOL:
            rsp -= 8
            actions.append((offset, ('push', operands)))
        elif (mnemonic, operands) == ('mov', 'rax,rsp'):
            i = probe_prefix(rows, i)
            end = rows[i][0]
            continue
        elif mnemonic == 'sub' and operands.startswith('rsp,0x'):
            alloc = int(operands[4:], 0)
            if alloc >= 4096 and (i == 0 or rows[i - 1][2] not in ('cmp', 'jne', 'jnz')):
                raise ValueError('missing guard-page probe for a large fixed allocation')
            rsp -= alloc
            actions.append((offset, ('alloc', alloc)))
        elif frame or (mnemonic == 'mov' and operands == 'rbp,rsp'):
            bias = int(frame.group(1) or '0', 0) if frame else 0
            rbp = rsp + bias
            actions.append((offset, ('frame', 'rbp', bias)))
        elif save and save.group(4) in NONVOL + NONVOL_XMM:
            kind, base, disp, reg = save.groups()
            vector = reg in NONVOL_XMM
            if kind != ('XMMWORD' if vector else 'QWORD') or mnemonic != ('movups' if vector else 'mov'):
                raise ValueError('wrong save instruction width')
            addr = (rsp if base == 'rsp' else rbp) + int(disp or '0', 0)
            actions.append((offset, ('save', reg, addr)))
        else:
            raise ValueError(f'unrecognized instruction in recorded prologue: {mnemonic} {operands}')
        i += 1
    if end != begin + size:
        raise ValueError('prologue size does not end at an instruction boundary')
    return [(offset, ('save', action[1], action[2] - rsp) if action[0] == 'save' else action)
            for offset, action in actions]


def verify_restores(body, stop, entries, anchor):
    expected = {action[1]: action[2] for _, action in entries if action[0] == 'save'}
    if not expected:
        return True
    for mnemonic, operands in reversed(body[:stop]):
        restore = RESTORE.fullmatch(operands) if mnemonic in ('mov', 'movups') else None
        if not restore:
            break
        reg, kind, base, disp = restore.groups()
        if reg not in expected or (base == 'rbp' and anchor is None):
            break
        is_xmm = reg in NONVOL_XMM
        addr = (anchor if base == 'rbp' else 0) + int(disp or '0', 0)
        if (addr != expected[reg] or kind != ('XMMWORD' if is_xmm else 'QWORD') or
                mnemonic != ('movups' if is_xmm else 'mov')):
            return False
        del expected[reg]
        if not expected:
            return True
    return False


def compare(path, objdump):
    asm = subprocess.check_output([objdump, '-d', '-Mintel', '--insn-width=16', str(path)], text=True)
    insns = [(int(m[1], 16), len(m[2].split()), m[3], m[4] or '')
             for line in asm.splitlines() if (m := LINE.fullmatch(line))]
    mismatches = []
    for begin, end, size, entries in unwind_records(path.read_bytes()):
        try:
            actual = actual_prologue(insns, begin, size)
        except (TypeError, ValueError) as error:
            mismatches.append(f'0x{begin:x}: {error}')
            continue
        if entries != actual:
            mismatches.append(f'0x{begin:x}: unwind {entries!r}; emitted {actual!r}')
        if any(action[0] == 'save' and action[2] < 0 for _, action in actual):
            mismatches.append(f'0x{begin:x}: saved nonvolatile below final RSP')
        # Fixtures contain normal returns, no hand-written epilogues. Check
        # the recognized Win64 suffix, independently of the prologue checker.
        body_rows = [row for row in insns if begin + size <= row[0] < end]
        try:
            verify_body_probes(body_rows)
        except ValueError as error:
            mismatches.append(f'0x{begin:x}: {error}')
        body = [(op, normalized(arg)) for _, _, op, arg in body_rows]
        alloc = sum(action[1] for _, action in entries if action[0] == 'alloc')
        anchor = next((action[2] for _, action in entries if action[0] == 'frame'), None)
        ret_positions = [n for n, (op, _) in enumerate(body) if op == 'ret']
        for ret in ret_positions:
            restore_end = ret - (2 if anchor is not None else int(bool(alloc)))
            if restore_end < 0 or not verify_restores(body, restore_end, entries, anchor):
                mismatches.append(f'0x{begin:x}: absent or mismatching nonvolatile restore')
            if anchor is not None:
                disp = alloc - anchor
                lea = ('lea', 'rsp,[rbp' + (f'+0x{disp:x}' if disp else '+0x0') + ']')
                if body[max(0, ret - 2):ret] not in ([lea, ('pop', 'rbp')],
                                                     [('lea', 'rsp,[rbp]'), ('pop', 'rbp')] if not disp else []):
                    mismatches.append(f'0x{begin:x}: no matching Win64 framed epilogue')
            elif alloc and (not ret or body[ret - 1] != ('add', f'rsp,0x{alloc:x}')):
                mismatches.append(f'0x{begin:x}: no matching Win64 SP-only epilogue')
    return mismatches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zerocc', type=Path, required=True)
    parser.add_argument('--objdump', default='objdump')
    parser.add_argument('--run-rc', type=int, help='also check the PE fixture via the foreign loader')
    parser.add_argument('source', type=Path)
    args = parser.parse_args()
    bad = 0
    with tempfile.TemporaryDirectory(prefix='pe-unwind-prologue-') as tmp:
        for opt in range(4):
            for fp in ('-fomit-frame-pointer', '-fno-omit-frame-pointer'):
                exe = Path(tmp) / 'sample.exe'
                subprocess.run([str(args.zerocc.resolve()), '-mpe', '-fseh', f'-O{opt}', fp,
                                str(args.source), '-o', str(exe)], check=True)
                errors = compare(exe, args.objdump)
                if args.run_rc is not None:
                    run = subprocess.run([str(args.zerocc.resolve()), '--run', str(exe)],
                                         text=True, capture_output=True, timeout=8)
                    if run.returncode != args.run_rc:
                        errors.append(f'foreign loader exit {run.returncode}, expected {args.run_rc}')
                print(f'O{opt} {fp}: {len(errors)} mismatches', flush=True)
                for message in errors:
                    print(f'  {message}')
                bad += len(errors)
    return int(bad != 0)


if __name__ == '__main__':
    raise SystemExit(main())
