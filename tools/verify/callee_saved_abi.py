#!/usr/bin/env python3
"""Check that zerocc code preserves every callee-saved register for GCC callers.

A small assembly probe fills the target's callee-saved integer and FP
registers, calls one function from test/abi_interop/callee_saved/work.c
(compiled by zerocc), and reports the registers that changed.
"""

import argparse
from pathlib import Path
import subprocess
import tempfile


def a32():
    g=['r%d'%i for i in range(4,12)]; o=['.arch armv7ve','.fpu vfpv3-d16','.text','.globl probe','.type probe,%function','probe:','push {r4-r11,lr}','sub sp,sp,#4','vpush {d8-d15}','mov r12,r0']
    for i in range(8,16): o+=['movw r1,#%d'%(0x100+i),'mov r2,r1','vmov d%d,r1,r2'%i]
    for r in g: o.append('mov %s,#%d'%(r,100+int(r[1:])))
    o+=['blx r12','mov r0,#0']
    for k,r in enumerate(g): o+=['cmp %s,#%d'%(r,100+int(r[1:])),'orrne r0,r0,#%d'%(1<<k)]
    for i in range(8,16): o+=['movw r1,#%d'%(0x100+i),'vmov r2,r3,d%d'%i,'cmp r2,r1','cmpeq r3,r1','orrne r0,r0,#%d'%(1<<(8+i-8))]
    o+=['vpop {d8-d15}','add sp,sp,#4','pop {r4-r11,pc}']; return o
def a64():
    g=['x%d'%i for i in range(19,29)]; o=['.text','.globl probe','probe:','stp x29,x30,[sp,#-160]!']
    for i in range(19,29,2): o.append('stp x%d,x%d,[sp,#%d]'%(i,i+1,16+(i-19)*8))
    for i in range(8,16,2): o.append('stp d%d,d%d,[sp,#%d]'%(i,i+1,96+(i-8)*8))
    o.append('mov x16,x0')
    for i in range(19,29): o.append('mov x%d,#%d'%(i,100+i))
    for i in range(8,16): o+=['mov x9,#%d'%(100+i),'fmov d%d,x9'%i]
    o+=['blr x16','mov x0,#0']
    for k,i in enumerate(range(19,29)): o+=['cmp x%d,#%d'%(i,100+i),'cset x9,ne','orr x0,x0,x9,lsl #%d'%k]
    for i in range(8,16): o+=['fmov x10,d%d'%i,'cmp x10,#%d'%(100+i),'cset x9,ne','orr x0,x0,x9,lsl #%d'%(16+i-8)]
    for i in range(19,29,2): o.append('ldp x%d,x%d,[sp,#%d]'%(i,i+1,16+(i-19)*8))
    for i in range(8,16,2): o.append('ldp d%d,d%d,[sp,#%d]'%(i,i+1,96+(i-8)*8))
    o+=['ldp x29,x30,[sp],#160','ret']; return o
def rv(x):
    s,l=('sd','ld') if x==64 else ('sw','lw')
    g=['s%d'%i for i in range(0,12)]; f=['fs%d'%i for i in range(0,12)]
    o=['.text','.globl probe','probe:','addi sp,sp,-256','%s ra,0(sp)'%s]
    for k,r in enumerate(g): o.append('%s %s,%d(sp)'%(s,r,8+8*k))
    for k,r in enumerate(f): o.append('fsd %s,%d(sp)'%(r,112+8*k))
    o.append('mv t1,a0')
    for k,r in enumerate(g): o.append('li %s,%d'%(r,100+k))
    for k,r in enumerate(f): o+=['li t0,%d'%(100+k),'fcvt.d.w %s,t0'%r]
    o+=['jalr t1','li a0,0']
    for k,r in enumerate(g): o+=['li t0,%d'%(100+k),'sub t0,t0,%s'%r,'snez t0,t0','slli t0,t0,%d'%k,'or a0,a0,t0']
    for k,r in enumerate(f): o+=['li t0,%d'%(100+k),'fcvt.d.w ft0,t0','feq.d t0,ft0,%s'%r,'xori t0,t0,1','slli t0,t0,%d'%(16+k),'or a0,a0,t0']
    o.append('%s ra,0(sp)'%l)
    for k,r in enumerate(g): o.append('%s %s,%d(sp)'%(l,r,8+8*k))
    for k,r in enumerate(f): o.append('fld %s,%d(sp)'%(r,112+8*k))
    o+=['addi sp,sp,256','ret']; return o
def x86():
    g=['rbx','r12','r13','r14','r15','rbp']; o=['.text','.globl probe','probe:']+['pushq %%%s'%r for r in g]+['subq $8,%rsp','movq %rdi,%rax']
    for k,r in enumerate(g): o.append('movq $%d,%%%s'%(100+k,r))
    o+=['call *%rax','xorl %eax,%eax']
    for k,r in enumerate(g): o+=['cmpq $%d,%%%s'%(100+k,r),'je 1f','orl $%d,%%eax'%(1<<k),'1:']
    o+=['addq $8,%rsp']+['popq %%%s'%r for r in reversed(g)]+['ret']; return o
PROBES = {'aarch32': a32, 'aarch64': a64, 'x86-64': x86,
          'riscv64': lambda: rv(64), 'riscv32': lambda: rv(32)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', required=True, choices=sorted(PROBES))
    parser.add_argument('--gcc', required=True, help='target Linux GCC with static libc')
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--zerocc', default='./build/bin/zerocc')
    args = parser.parse_args()
    fixtures = Path(__file__).resolve().parents[2] / 'test/abi_interop/callee_saved'

    def run(*argv):
        return subprocess.run(argv, check=True, timeout=30, capture_output=True, text=True).stdout

    with tempfile.TemporaryDirectory(prefix='callee-saved-') as folder:
        out = Path(folder)
        (out / 'probe.s').write_text('\n'.join(PROBES[args.target]()) + '\n')
        run(args.gcc, '-c', out / 'probe.s', '-o', out / 'probe.o')
        run(args.gcc, '-O2', '-c', fixtures / 'main.c', '-o', out / 'main.o')
        for opt in ('-O0', '-O1', '-O2', '-O3'):
            for mode in ('raw', 'text'):
                zc = (args.zerocc, '--target', args.target, opt, fixtures / 'work.c')
                if mode == 'raw':
                    run(*zc, '-c', '-o', out / 'work.o')
                else:
                    run(*zc, '-S', '-o', out / 'work.s')
                    run(args.gcc, '-c', out / 'work.s', '-o', out / 'work.o')
                run(args.gcc, '-static', out / 'main.o', out / 'probe.o', out / 'work.o', '-o', out / 'app')
                got = run(args.qemu, out / 'app').strip()
                if got != 'done':
                    raise SystemExit(f'{args.target} {opt} {mode}: clobbered {got}')
        print(f'8 {args.target} callee-saved runs passed')


if __name__ == '__main__':
    main()
