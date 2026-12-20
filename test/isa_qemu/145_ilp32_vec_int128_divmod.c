/* Sprint 879: 16-byte vector lanes use the scalar address ABI on ILP32.
 * isa-skip: aarch32 riscv32 (GCC lacks __int128 on these targets; run
 * ZeroCC's raw and text binaries under QEMU against an LP64 GCC oracle).
 */
typedef __int128 i128;
typedef unsigned __int128 u128;
typedef i128 sv __attribute__((vector_size(32)));
typedef u128 uv __attribute__((vector_size(32)));

#define bits(v, hi, lo) \
    ((unsigned long long)((u128)(v) >> 64) == (hi) && \
     (unsigned long long)(v) == (lo))

int main(void) {
    volatile i128 a = ((i128)1 << 100) + 5;
    volatile i128 b = ((i128)1 << 68) + 7;
    volatile sv sx = {-a, 100}, sy = {b, -9};
    sv sq = sx / sy, sr = sx % sy;
    if (!bits(sq[0], ~0ULL, 0xffffffff00000001ULL)) return 1;
    if (!bits(sr[0], 0xfffffffffffffff0ULL, 0x00000006fffffff4ULL)) return 2;
    if (!bits(sq[1], ~0ULL, 0xfffffffffffffff5ULL) || !bits(sr[1], 0, 1)) return 3;

#if __SIZEOF_POINTER__ == 4 || defined(ZC_TEST_ILP32_WIDE_BROADCAST)
    volatile long long s = -7;
    sv bq = sx / s, br = sx % s;
    if (!bits(bq[0], 0x249249249ULL, 0x2492492492492493ULL) || !bits(br[0], 0, 0)) return 4;
    if (!bits(bq[1], ~0ULL, 0xfffffffffffffff2ULL) || !bits(br[1], 0, 2)) return 5;
#endif

    volatile uv ux = {~(u128)0, ((u128)1 << 127) + 17};
    volatile uv uy = {((u128)1 << 64) + 3, 11};
    uv uq = ux / uy, ur = ux % uy;
    if (!bits(uq[0], 0, 0xfffffffffffffffdULL) || !bits(ur[0], 0, 8)) return 6;
    if (!bits(uq[1], 0x0ba2e8ba2e8ba2e8ULL, 0xba2e8ba2e8ba2e8dULL) || !bits(ur[1], 0, 2)) return 7;

#if __SIZEOF_POINTER__ == 4 || defined(ZC_TEST_ILP32_WIDE_BROADCAST)
    volatile unsigned long long u = 0x100000001ULL;
    uv ubq = ux / u, ubr = ux % u;
    if (!bits(ubq[0], 0xffffffffULL, 0xffffffffULL) || !bits(ubr[0], 0, 0)) return 8;
    if (!bits(ubq[1], 0x7fffffffULL, 0x800000007fffffffULL) || !bits(ubr[1], 0, 0x80000012ULL)) return 9;
#endif
    return 0;
}
