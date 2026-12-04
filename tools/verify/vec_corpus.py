#!/usr/bin/env python3
"""Vectorizer corpus: strided, reduction, outer-loop and gather idioms on float data.

For each kernel, build at -O0 (reference) and -O3, compare the checksum, and count
SIMD instructions in the -O3 assembly of the kernel `k`. Exit 1 on any mismatch.
Vector counts are informational (they track which idioms the vectorizer handles).
Usage: python3 tools/verify/vec_corpus.py [--zc build/bin/zerocc]
"""
import argparse, os, re, subprocess, sys, tempfile

CASES = {
 'unit_add':      "for(int i=0;i<N;i++) o[i]=a[i]+b[i];",
 'saxpy':         "for(int i=0;i<N;i++) o[i]=2.0f*a[i]+b[i];",
 'scale_half':    "for(int i=0;i<N;i++) o[i]=a[i]*0.5f-b[i];",
 'const_left_sub':"for(int i=0;i<N;i++) o[i]=8.0f-a[i];",
 'stride2_load':  "for(int i=0;i<N/2;i++) o[i]=a[2*i]+b[i];",
 'stride2_store': "for(int i=0;i<N/2;i++) o[2*i]=a[i]+b[i];",
 'stride3_load':  "for(int i=0;i<N/3;i++) o[i]=a[3*i];",
 'stride_var':    "for(int i=0;i<N/4;i++) o[i]=a[i*S]*b[i];",
 'interleave_cmul': "for(int i=0;i<N/2;i++){o[2*i]=a[2*i]*b[2*i]-a[2*i+1]*b[2*i+1]; o[2*i+1]=a[2*i]*b[2*i+1]+a[2*i+1]*b[2*i];}",
 'reduce_sum':    "float s=0; for(int i=0;i<N;i++) s+=a[i]; o[0]=s;",
 'reduce_dot':    "float s=0; for(int i=0;i<N;i++) s+=a[i]*b[i]; o[0]=s;",
 'reduce_max':    "float m=a[0]; for(int i=1;i<N;i++) if(a[i]>m) m=a[i]; o[0]=m;",
 'reduce_strided':"float s=0; for(int i=0;i<N/2;i++) s+=a[2*i]; o[0]=s;",
 'outer_rows':    "for(int i=0;i<8;i++) for(int j=0;j<8;j++) o[i*8+j]=a[i*8+j]+b[j];",
 'outer_rows_ij': "for(int i=0;i<8;i++) for(int j=0;j<8;j++) o[i*8+j]=a[i*8+j]+b[i*8+j];",
 'outer_colsum':  "for(int j=0;j<8;j++){float s=0; for(int i=0;i<8;i++) s+=a[i*8+j]; o[j]=s;}",
 'gather':        "for(int i=0;i<N;i++) o[i]=a[idx[i]];",
}
# Known miscompiles, reported but not fixed: flattened i*8+j loop with two float inputs
# is vectorized without its step being scaled (wrong O3 result on main c8e6e162).
KNOWN_BAD = set()
SRC = r'''#include <stdio.h>
#define N 64
static float A[N*4],B[N*4],O[N*4]; static int IDX[N];
__attribute__((noinline)) void k(float *o,const float*a,const float*b,const int*idx,int S){ %s }
int main(void){ for(int i=0;i<N*4;i++){A[i]=i*0.5f+1;B[i]=(i%%7)+0.25f;} for(int i=0;i<N;i++) IDX[i]=(i*5)%%N;
 k(O,A,B,IDX,4); double h=0; for(int i=0;i<N*4;i++) h=h*1.0001+O[i]; printf("%%.6f\n",h); return 0; }
'''
SIMD = re.compile(r'\b(v?(movups|movaps|mulps|addps|subps|maxps|haddps|shufps|insertps|unpck\w*|pinsr\w*|vmovups|vaddps|vmulps))\b')

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--zc', default='build/bin/zerocc')
    zc = ap.parse_args().zc
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        for name, body in CASES.items():
            src = os.path.join(d, name + '.c'); open(src, 'w').write(SRC % body)
            outs = {}
            for O in (0, 3):
                exe = os.path.join(d, f'{name}.o{O}')
                r = subprocess.run([zc, f'-O{O}', src, '-o', exe], capture_output=True, text=True)
                if r.returncode: outs[O] = 'BUILD-FAIL'; continue
                try: outs[O] = subprocess.run([exe], capture_output=True, text=True, timeout=10).stdout.strip() or 'NO-OUTPUT'
                except subprocess.TimeoutExpired: outs[O] = 'TIMEOUT'
            asm = subprocess.run([zc, '-O3', '-S', src, '-o', '/dev/stdout'], capture_output=True, text=True).stdout
            m = re.search(r'^k:\n(.*?)\n\tret', asm, re.S | re.M)
            n = len(SIMD.findall(m.group(1))) if m else 0
            ok = outs[0] == outs[3] and outs[0] not in ('BUILD-FAIL', 'NO-OUTPUT', 'TIMEOUT')
            xf = (not ok) and name in KNOWN_BAD
            bad += 0 if (ok or xf) else 1
            print(f"{'ok  ' if ok else ('XFAIL' if xf else 'FAIL')} {name:16s} simd_insns={n:3d}" + ('' if ok else f"  O0={outs[0]} O3={outs[3]}"))
    print('vec_corpus:', 'all correct' if not bad else f'{bad} mismatches')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
