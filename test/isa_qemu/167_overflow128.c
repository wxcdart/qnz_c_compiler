/* Sprint 1001: __builtin_*_overflow with __int128 was x86-64-only
 * wide path; off-x86 returned garbage.
 * Sprint 1023: the checked128_inline shape below is the zero_rt
 * helper with its multiply loop inlined beside the add/sub branch.
 * On RISC-V32 that pressure spills dst/src1/src2 of the 64-bit
 * multiply, the spill dispatch puts dst in-place into src1's scratch
 * pair, and mul64 wrote dlo before reading alo for mulhu/cross terms,
 * corrupting mag[1]. Keep the exact shape. */
#include <stdio.h>
#include <stdint.h>
static void inline128_negate(uint32_t *words) {
    uint64_t carry = 1;
    for (unsigned i = 0; i < 4; i++) {
        uint64_t v = (uint64_t)(~words[i]) + carry;
        words[i] = (uint32_t)v;
        carry = v >> 32;
    }
}

static int inline128_compare(const uint32_t *a, const uint32_t *b, int words) {
    for (int i = words - 1; i >= 0; i--) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}


__attribute__((noinline)) static uint32_t checked128_inline(const uint32_t *a, const uint32_t *b,
                               uint32_t flags, uint32_t *out) {
    uint32_t aw[4], bw[4], mag[8], bound[8];
    for (unsigned i = 0; i < 4; i++) { aw[i] = a[i]; bw[i] = b[i]; }
    for (unsigned i = 0; i < 8; i++) { mag[i] = 0; bound[i] = 0; }
    unsigned an = !(flags & 4) && (aw[3] >> 31);
    unsigned bn = !(flags & 8) && (bw[3] >> 31);
    if (an) inline128_negate(aw);
    if (bn) inline128_negate(bw);
    unsigned op = flags & 3, negative;
    if (op == 2) {
        negative = an ^ bn;
        for (unsigned i = 0; i < 4; i++) {
            uint64_t carry = 0;
            for (unsigned j = 0; j < 4; j++) {
                uint64_t v = (uint64_t)aw[i] * bw[j] + mag[i + j] + carry;
                mag[i + j] = (uint32_t)v;
                carry = v >> 32;
            }
            mag[i + 4] = (uint32_t)carry;
        }
    } else {
        if (op == 1) bn ^= 1;
        if (an == bn) {
            uint64_t carry = 0;
            negative = an;
            for (unsigned i = 0; i < 4; i++) {
                uint64_t v = (uint64_t)aw[i] + bw[i] + carry;
                mag[i] = (uint32_t)v;
                carry = v >> 32;
            }
            mag[4] = (uint32_t)carry;
        } else {
            int b_is_larger = inline128_compare(aw, bw, 4) < 0;
            uint32_t *hi = b_is_larger ? bw : aw, *lo = b_is_larger ? aw : bw;
            uint64_t borrow = 0;
            negative = b_is_larger ? bn : an;
            for (unsigned i = 0; i < 4; i++) {
                uint64_t v = (uint64_t)lo[i] + borrow;
                mag[i] = (uint32_t)((uint64_t)hi[i] - v);
                borrow = (uint64_t)hi[i] < v;
            }
        }
    }
    uint32_t nonzero = 0;
    for (unsigned i = 0; i < 8; i++) nonzero |= mag[i];
    if (!nonzero) negative = 0;
    unsigned dest_signed = (flags >> 4) & 1, bits = flags >> 5;
    if (dest_signed && negative) {
        unsigned k = bits - 1;
        bound[k / 32] = (uint32_t)1 << (k % 32);
    } else {
        unsigned k = bits - dest_signed;
        for (unsigned i = 0; i < k / 32; i++) bound[i] = UINT32_MAX;
        if (k % 32) bound[k / 32] = ((uint32_t)1 << (k % 32)) - 1;
    }
    unsigned overflow = (!dest_signed && negative) || inline128_compare(mag, bound, 8) > 0;
    if (negative) inline128_negate(mag);
    for (unsigned i = 0; i < 4; i++) out[i] = mag[i];
    return overflow;
}

static void run_inline(const char *n, const uint32_t *a, const uint32_t *b, uint32_t f){
  uint32_t out[4]={9,9,9,9};
  uint32_t ov=checked128_inline(a,b,f,out);
  printf("%s ov=%u out=%08x %08x %08x %08x\n",n,ov,out[0],out[1],out[2],out[3]);
}
int main(void){
  __int128 r; int ov;
  ov=__builtin_add_overflow((__int128)1<<126,(__int128)1<<126,&r);
  printf("add_ov %d hi %lld lo %llu\n",ov,(long long)(r>>64),(unsigned long long)r);
  ov=__builtin_add_overflow((__int128)5,(__int128)7,&r);
  printf("add_ok %d %lld\n",ov,(long long)r);
  ov=__builtin_sub_overflow(-((__int128)1<<126),(__int128)1<<126,&r);
  printf("sub_ov %d hi %lld\n",ov,(long long)(r>>64));
  ov=__builtin_mul_overflow((__int128)1<<64,(__int128)1<<64,&r);
  printf("mul_ov %d hi %lld lo %llu\n",ov,(long long)(r>>64),(unsigned long long)r);
  ov=__builtin_mul_overflow((__int128)1000000,(__int128)1000000,&r);
  printf("mul_ok %d %lld\n",ov,(long long)r);
  unsigned __int128 ur;
  ov=__builtin_add_overflow((unsigned __int128)-1,(unsigned __int128)1,&ur);
  printf("uadd_ov %d %llu\n",ov,(unsigned long long)ur);
  long long llr;
  ov=__builtin_add_overflow((__int128)1<<100,(__int128)1,&llr);
  printf("mixed_ov %d %lld\n",ov,llr);
  /* flags: op | dest_signed<<4 | bits<<5; mul=2, add=0, signed 128 */
  uint32_t a1[4]={1000000,0,0,0}, b1[4]={1000000,0,0,0};
  run_inline("inline_mul_1e6",a1,b1,2|16|(128u<<5));
  uint32_t a2[4]={0xffffffffu,0xffffffffu,0,0}, b2[4]={0xffffffffu,0,0,0};
  run_inline("inline_mul_wide",a2,b2,2|16|(128u<<5));
  uint32_t a3[4]={0x12345678u,0x9abcdef0u,0x11111111u,0};
  uint32_t b3[4]={0x22222222u,0x33333333u,0,0};
  run_inline("inline_mul_mix",a3,b3,2|16|(128u<<5));
  run_inline("inline_add_mix",a3,b3,0|16|(128u<<5));
  return 0;
}
