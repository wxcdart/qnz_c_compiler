#!/usr/bin/env python3
"""Integer vectorizer corpus: runtime trip counts (including non-multiples of the
vector width and zero), compared between -O0 and -O3. Exit 1 on any mismatch.
Usage: python3 tools/verify/vec_corpus_int.py [--zc build/bin/zerocc]
"""
import argparse, os, subprocess, sys, tempfile

CASES = {
 'add':        "for(int i=0;i<n;i++) o[i]=a[i]+b[i];",
 'mul_const':  "for(int i=0;i<n;i++) o[i]=a[i]*3+b[i];",
 'sum':        "int s=0; for(int i=0;i<n;i++) s+=a[i]; o[0]=s;",
 'dot':        "int s=0; for(int i=0;i<n;i++) s+=a[i]*b[i]; o[0]=s;",
 'max':        "int m=a[0]; for(int i=1;i<n;i++) if(a[i]>m) m=a[i]; o[0]=m;",
 'min_select': "for(int i=0;i<n;i++) o[i]=a[i]<b[i]?a[i]:b[i];",
 'stride2_ld': "for(int i=0;i<n/2;i++) o[i]=a[2*i]+b[i];",
 'stride2_st': "for(int i=0;i<n/2;i++) o[2*i]=a[i]+b[i];",
 'and':        "for(int i=0;i<n;i++) o[i]=a[i]&b[i];",
 'shl':        "for(int i=0;i<n;i++) o[i]=a[i]<<2;",
}
SRC = r'''#include <stdio.h>
static int A[300],B[300],O[300];
__attribute__((noinline)) void k(int *o,const int*a,const int*b,int n){ %s }
int main(void){ long h=0; int sizes[]={0,1,5,63,64,67,128};
 for(int s=0;s<7;s++){ for(int i=0;i<300;i++){A[i]=i*7-50;B[i]=(i%%11)-3;O[i]=-1;}
  k(O,A,B,sizes[s]); for(int i=0;i<300;i++) h=h*31+O[i]; }
 printf("%%ld\n",h); return 0; }
'''

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--zc', default='build/bin/zerocc')
    zc = ap.parse_args().zc; bad = 0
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
            ok = outs[0] == outs[3] and outs[0] not in ('BUILD-FAIL', 'NO-OUTPUT', 'TIMEOUT')
            bad += 0 if ok else 1
            print(f"{'ok  ' if ok else 'FAIL'} {name:12s}" + ('' if ok else f" O0={outs[0]} O3={outs[3]}"))
    print('vec_corpus_int:', 'all correct' if not bad else f'{bad} mismatches')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
