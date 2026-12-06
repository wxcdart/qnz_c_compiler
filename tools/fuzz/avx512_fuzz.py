#!/usr/bin/env python3
"""
AVX-512 integer intrinsic fuzzer (Sprint 342).

Generates seeded random programs that chain 25-50 AVX-512 integer intrinsics
(add/sub/min/max/abs/blend/shift/logic/permute/popcnt/lzcnt/compress/expand,
with mask and maskz forms) over 14 vector registers, dumps the vectors, and
compares zerocc output against native gcc. Needs a host with AVX-512
(F/BW/DQ/CD/VL/VBMI/VBMI2/VPOPCNTDQ/BITALG); skips with exit 0 otherwise.

Usage: avx512_fuzz.py [--from N] [--to N] [--level N] [--zerocc PATH] [--keep DIR]
Exit 1 on any diff or zerocc failure. Failing sources are kept in --keep.
Each seed is deterministic, so a failure reproduces with --from S --to S.
"""
import argparse, os, random, shutil, subprocess, sys, tempfile

FLAGS = ["-mavx512f", "-mavx512bw", "-mavx512dq", "-mavx512cd", "-mavx512vl",
         "-mavx512vbmi", "-mavx512vbmi2", "-mavx512vpopcntdq", "-mavx512bitalg"]
NEED = ["avx512f", "avx512bw", "avx512dq", "avx512cd", "avx512vl", "avx512vbmi",
        "avx512_vbmi2", "avx512_vpopcntdq", "avx512_bitalg"]

def ops():
    L=[]
    for w in (8,16,32,64):
        for o in ("add","sub"): L.append(("_mm512_%s_epi%d"%(o,w),"VV",None))
        for o in ("min_epi","max_epi","min_epu","max_epu"): L.append(("_mm512_%s%d"%(o,w),"VV",None))
        L.append(("_mm512_abs_epi%d"%w,"V",None))
        L.append(("_mm512_mask_add_epi%d"%w,"VKVV",w)); L.append(("_mm512_maskz_sub_epi%d"%w,"KVV",w))
        L.append(("_mm512_mask_max_epi%d"%w,"VKVV",w)); L.append(("_mm512_maskz_min_epu%d"%w,"KVV",w))
        L.append(("_mm512_mask_blend_epi%d"%w,"KVV",w))
    for w in (32,64):
        for o in ("sllv","srlv","srav"): L.append(("_mm512_%s_epi%d"%(o,w),"VV",None))
        L.append(("_mm512_mullo_epi%d"%w,"VV",None)); L.append(("_mm512_mask_mullo_epi%d"%w,"VKVV",w))
        L.append(("_mm512_maskz_xor_epi%d"%w,"KVV",w)); L.append(("_mm512_and_epi%d"%w,"VV",None)); L.append(("_mm512_or_epi%d"%w,"VV",None))
        L.append(("_mm512_permutexvar_epi%d"%w,"VV",None)); L.append(("_mm512_mask_permutexvar_epi%d"%w,"VKVV",w))
        L.append(("_mm512_permutex2var_epi%d"%w,"VVV",None)); L.append(("_mm512_maskz_permutex2var_epi%d"%w,"KVVV",w))
        L.append(("_mm512_mask2_permutex2var_epi%d"%w,"VVKV",w)); L.append(("_mm512_mask_permutex2var_epi%d"%w,"VKVV",w))
        L.append(("_mm512_popcnt_epi%d"%w,"V",None)); L.append(("_mm512_maskz_popcnt_epi%d"%w,"KV",w))
        L.append(("_mm512_conflict_epi%d"%w,"V",None)); L.append(("_mm512_lzcnt_epi%d"%w,"V",None))
        L.append(("_mm512_mask_compress_epi%d"%w,"VKV",w)); L.append(("_mm512_maskz_expand_epi%d"%w,"KV",w))
    L+= [("_mm512_permutexvar_epi8","VV",None),("_mm512_mask_permutexvar_epi8","VKVV",8),("_mm512_permutex2var_epi8","VVV",None),
         ("_mm512_mask_permutex2var_epi8","VKVV",8),("_mm512_maskz_permutex2var_epi8","KVVV",8),("_mm512_mask2_permutex2var_epi8","VVKV",8),
         ("_mm512_mask_compress_epi8","VKV",8),("_mm512_maskz_expand_epi16","KV",16),("_mm512_multishift_epi64_epi8","VV",None)]
    return L

def gen(seed):
    R = random.Random(seed)
    O = ops()
    mt={8:"__mmask64",16:"__mmask32",32:"__mmask16",64:"__mmask8"}
    bits={8:64,16:32,32:16,64:8}
    out=["#include <stdio.h>","#include <stdint.h>","#include <string.h>","#include <immintrin.h>","static uint64_t rs=%d;"%(seed*2654435761%2**32+1),
    "static uint64_t nx(void){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return rs;}",
    "static __m512i rv(void){uint64_t b[8];for(int i=0;i<8;i++){b[i]=nx(); if(nx()%4==0)b[i]=(nx()%3)?0:~0ULL;}__m512i v;memcpy(&v,b,64);return v;}",
    "static void pv(const char*n,__m512i v){uint64_t b[8];memcpy(b,&v,64);printf(\"%s\",n);for(int i=0;i<8;i++)printf(\" %llx\",(unsigned long long)b[i]);printf(\"\\n\");}",
    "int main(void){"]
    NV=14
    for i in range(NV): out.append("  __m512i v%d=rv();"%i)
    for step in range(R.randint(25,50)):
        name,sig,w=R.choice(O); ww=w if w else 32
        args=[]
        for c in sig:
            if c=="V": args.append("v%d"%R.randrange(NV))
            else: args.append("(%s)0x%xULL"%(mt[ww],R.getrandbits(64)&((1<<bits[ww])-1)))
        dst=R.randrange(NV)
        out.append("  v%d=%s(%s);"%(dst,name,",".join(args)))
        if R.random()<0.25: out.append("  pv(\"s%d\",v%d);"%(step,dst))
    for i in range(NV): out.append("  pv(\"f%d\",v%d);"%(i,i))
    out.append("  return 0;}")
    return "\n".join(out)


def host_ok():
    try:
        t = open("/proc/cpuinfo").read()
    except OSError:
        return False
    return all(f in t.split() for f in NEED)

def sh(cmd, **kw):
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120, **kw)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--from", dest="lo", type=int, default=1)
    ap.add_argument("--to", dest="hi", type=int, default=40)
    ap.add_argument("--level", type=int, default=2, choices=[0, 1, 2, 3])
    ap.add_argument("--zerocc", default=os.environ.get("ZC_BIN", "build/bin/zerocc"))
    ap.add_argument("--gcc", default=os.environ.get("FUZZ_GCC", "gcc"))
    ap.add_argument("--keep", default="build/fuzz-avx512")
    a = ap.parse_args()
    if not host_ok():
        print("avx512_fuzz: host lacks the needed AVX-512 features, skipped")
        return 0
    tmp = tempfile.mkdtemp(prefix="avx512fuzz")
    bad = ran = 0
    for s in range(a.lo, a.hi + 1):
        c = os.path.join(tmp, "t.c")
        open(c, "w").write(gen(s))
        r = sh([a.gcc, "-O1", *FLAGS, "-w", "-o", tmp + "/g", c])
        if r.returncode:
            print("GCCFAIL seed=%d" % s); continue
        r = sh([a.zerocc, "-O%d" % a.level, *FLAGS, "-o", tmp + "/z", c])
        fail = None
        if r.returncode:
            fail = "ZCFAIL seed=%d %s" % (s, r.stdout[:150].replace("\n", " "))
        else:
            go = sh([tmp + "/g"]).stdout
            zo = sh([tmp + "/z"]).stdout
            ran += 1
            if go != zo:
                fail = "DIFF seed=%d opt=%s" % (s, "-O%d" % a.level)
        if fail:
            bad += 1
            print(fail)
            os.makedirs(a.keep, exist_ok=True)
            shutil.copy(c, os.path.join(a.keep, "seed_%d.c" % s))
    shutil.rmtree(tmp, ignore_errors=True)
    print("avx512_fuzz: ran=%d bad=%d opt=%s" % (ran, bad, "-O%d" % a.level))
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
