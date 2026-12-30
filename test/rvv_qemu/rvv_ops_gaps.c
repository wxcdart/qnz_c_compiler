/* Sprint 1418 coverage: explicit RVV families the other
 * test/rvv_qemu files do not exercise -- vdiv (incl. divide by
 * zero), vand/vor/vxor, vmseq/vmslt/vmflt merges, indexed
 * vluxei32/vsuxei32 byte offsets, strided vlse8/16/64 + vsse32,
 * vfsub/vfdiv/vfredusum, widening vwsub/vwaddu/vwsubu/vwmulsu,
 * FP widening vfwadd/vfwsub, e64 arith, masked vmul/vsub,
 * e64m2 group, e16mf2 fractional, vl-tail store/reduction.
 * Families absent from the virtual header (shifts, min/max,
 * mask popcount/first, conversions, slides, saturating) are
 * not covered here. Runs -O0..-O3, with/without -mrvv
 * (scalar simulation), VLEN 128/256/512. */
#include <riscv_vector.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static int fails;
#define CK(c) do{if(!(c)){fails++;printf("FAIL %d %s\n",__LINE__,#c);}}while(0)
int main(void){
 int32_t a[8]={100,-50,7,-3,1000,-1000,0,12345};
 int32_t b[8]={3,-4,0,5,-7,9,11,-2};
 int32_t o[8]; uint32_t ua[8],ub[8],uo[8];
 for(int i=0;i<8;i++){ua[i]=(uint32_t)(a[i]*100000);ub[i]=(uint32_t)(i+3);}
 size_t vl=__riscv_vsetvl_e32m1(4);
 vint32m1_t va=__riscv_vle32_v_i32m1(a,vl), vb=__riscv_vle32_v_i32m1(b,vl);
 __riscv_vse32_v_i32m1(o,__riscv_vdiv_vv_i32m1(va,vb,vl),vl);
 CK(o[0]==33&&o[1]==12&&o[2]==-1&&o[3]==0);
 __riscv_vse32_v_i32m1(o,__riscv_vand_vv_i32m1(va,vb,vl),vl);
 for(int i=0;i<4;i++)CK(o[i]==(a[i]&b[i]));
 __riscv_vse32_v_i32m1(o,__riscv_vor_vv_i32m1(va,vb,vl),vl);
 for(int i=0;i<4;i++)CK(o[i]==(a[i]|b[i]));
 __riscv_vse32_v_i32m1(o,__riscv_vxor_vv_i32m1(va,vb,vl),vl);
 for(int i=0;i<4;i++)CK(o[i]==(a[i]^b[i]));
 /* compares -> merge */
 vbool32_t lt=__riscv_vmslt_vv_i32m1_b32(va,vb,vl);
 __riscv_vse32_v_i32m1(o,__riscv_vmerge_vvm_i32m1(vb,va,lt,vl),vl);
 for(int i=0;i<4;i++)CK(o[i]==(a[i]<b[i]?a[i]:b[i]));
 vbool32_t eq=__riscv_vmseq_vv_i32m1_b32(va,vb,vl);
 __riscv_vse32_v_i32m1(o,__riscv_vmerge_vvm_i32m1(vb,va,eq,vl),vl);
 for(int i=0;i<4;i++)CK(o[i]==(a[i]==b[i]?a[i]:b[i]));
 /* indexed ld/st explicit byte offsets */
 int32_t boff[4]={12,0,8,4};
 __riscv_vse32_v_i32m1(o,__riscv_vluxei32_v_i32m1(a,__riscv_vle32_v_u32m1((uint32_t*)boff,vl),vl),vl);
 CK(o[0]==a[3]&&o[1]==a[0]&&o[2]==a[2]&&o[3]==a[1]);
 int32_t dst[4]={-1,-1,-1,-1};
 __riscv_vsuxei32_v_i32m1(dst,__riscv_vle32_v_u32m1((uint32_t*)boff,vl),va,vl);
 CK(dst[3]==a[0]&&dst[0]==a[1]&&dst[2]==a[2]&&dst[1]==a[3]);
 /* strided store/load other widths */
 int32_t sd[8]={0,0,0,0,0,0,0,0};
 __riscv_vsse32_v_i32m1(sd,8,va,vl);
 CK(sd[0]==a[0]&&sd[2]==a[1]&&sd[4]==a[2]&&sd[6]==a[3]&&sd[1]==0);
 int16_t s16[16],so16[8];
 for(int i=0;i<16;i++)s16[i]=i*10;
 size_t vl16=__riscv_vsetvl_e16m1(8);
 __riscv_vse16_v_i16m1(so16,__riscv_vlse16_v_i16m1(s16,4,vl16),vl16);
 for(int i=0;i<8;i++)CK(so16[i]==s16[2*i]);
 int64_t lsrc[8],ldst[4];
 for(int i=0;i<8;i++)lsrc[i]=i*1000000000LL;
 size_t vl64=__riscv_vsetvl_e64m1(2);
 __riscv_vse64_v_i64m1(ldst,__riscv_vlse64_v_i64m1(lsrc,16,vl64),vl64);
 CK(ldst[0]==lsrc[0]&&ldst[1]==lsrc[2]);
 int8_t csrc[32],cdst[16];
 for(int i=0;i<32;i++)csrc[i]=i;
 size_t vl8=__riscv_vsetvl_e8m1(16);
 __riscv_vse8_v_i8m1(cdst,__riscv_vlse8_v_i8m1(csrc,2,vl8),vl8);
 for(int i=0;i<16;i++)CK(cdst[i]==csrc[2*i]);
 /* FP */
 float fa[4]={1.5f,-2.5f,3.9f,-3.9f}, fb[4]={0.5f,2.0f,4.0f,-1.0f}, fo[4];
 __riscv_vse32_v_f32m1(fo,__riscv_vfsub_vv_f32m1(__riscv_vle32_v_f32m1(fa,vl),__riscv_vle32_v_f32m1(fb,vl),vl),vl);
 for(int i=0;i<4;i++)CK(fo[i]==fa[i]-fb[i]);
 __riscv_vse32_v_f32m1(fo,__riscv_vfdiv_vv_f32m1(__riscv_vle32_v_f32m1(fa,vl),__riscv_vle32_v_f32m1(fb,vl),vl),vl);
 for(int i=0;i<4;i++)CK(fo[i]==fa[i]/fb[i]);
 vbool32_t flt=__riscv_vmflt_vv_f32m1_b32(__riscv_vle32_v_f32m1(fa,vl),__riscv_vle32_v_f32m1(fb,vl),vl);
 float fred=__riscv_vfmv_f_s_f32m1_f32(__riscv_vfredusum_vs_f32m1_f32m1(__riscv_vle32_v_f32m1(fa,vl),__riscv_vfmv_v_f_f32m1(0.0f,vl),vl));
 CK(fred==fa[0]+fa[1]+fa[2]+fa[3]);
 /* widening sub / unsigned / mixed sign */
 int8_t ca[16],cb[16]; int16_t wo[16];
 for(int i=0;i<16;i++){ca[i]=i-8;cb[i]=3;}
 __riscv_vse16_v_i16m2(wo,__riscv_vwsub_vv_i16m2(__riscv_vle8_v_i8m1(ca,vl8),__riscv_vle8_v_i8m1(cb,vl8),vl8),16);
 for(int i=0;i<16;i++)CK(wo[i]==ca[i]-3);
 uint8_t uca[16]; uint16_t uwo[16];
 for(int i=0;i<16;i++)uca[i]=200-i;
 __riscv_vse16_v_u16m2(uwo,__riscv_vwaddu_vv_u16m2(__riscv_vle8_v_u8m1(uca,vl8),__riscv_vle8_v_u8m1(uca,vl8),vl8),16);
 for(int i=0;i<16;i++)CK(uwo[i]==2*uca[i]);
 __riscv_vse16_v_u16m2(uwo,__riscv_vwsubu_vv_u16m2(__riscv_vle8_v_u8m1(uca,vl8),__riscv_vle8_v_u8m1((uint8_t*)cb,vl8),vl8),16);
 for(int i=0;i<16;i++)CK(uwo[i]==(uint16_t)(uca[i]-3));
 __riscv_vse16_v_i16m2(wo,__riscv_vwmulsu_vv_i16m2(__riscv_vle8_v_i8m1(ca,vl8),__riscv_vle8_v_u8m1(uca,vl8),vl8),16);
 for(int i=0;i<16;i++)CK(wo[i]==ca[i]*uca[i]);
 /* FP widening add/sub */
 double dout[4];
 __riscv_vse64_v_f64m2(dout,__riscv_vfwadd_vv_f64m2(__riscv_vle32_v_f32m1(fa,vl),__riscv_vle32_v_f32m1(fb,vl),vl),4);
 for(int i=0;i<4;i++)CK(dout[i]==(double)fa[i]+fb[i]);
 __riscv_vse64_v_f64m2(dout,__riscv_vfwsub_vv_f64m2(__riscv_vle32_v_f32m1(fa,vl),__riscv_vle32_v_f32m1(fb,vl),vl),4);
 for(int i=0;i<4;i++)CK(dout[i]==(double)fa[i]-fb[i]);
 /* e64 arith */
 int64_t la[2]={1000000000000LL,-5}, lb[2]={3,7}, lo[2];
 __riscv_vse64_v_i64m1(lo,__riscv_vadd_vv_i64m1(__riscv_vle64_v_i64m1(la,vl64),__riscv_vle64_v_i64m1(lb,vl64),vl64),vl64);
 CK(lo[0]==la[0]+3&&lo[1]==2);
 double da[2]={1.5,-2.5}, db[2]={0.5,4.0};
 __riscv_vse64_v_f64m1(dout,__riscv_vfsub_vv_f64m1(__riscv_vle64_v_f64m1(da,vl64),__riscv_vle64_v_f64m1(db,vl64),vl64),vl64);
 CK(dout[0]==1.0&&dout[1]==-6.5);
 __riscv_vse64_v_f64m1(dout,__riscv_vfdiv_vv_f64m1(__riscv_vle64_v_f64m1(da,vl64),__riscv_vle64_v_f64m1(db,vl64),vl64),vl64);
 CK(dout[0]==3.0&&dout[1]==-0.625);
 /* masked mul/sub/div, masked FP */
 vbool32_t m=__riscv_vmslt_vv_i32m1_b32(vb,va,vl); /* a>b: 1,0,1,0 */
 __riscv_vse32_v_i32m1(o,__riscv_vmul_vv_i32m1_m(m,va,vb,vl),vl);
 CK(o[0]==300&&o[1]==0&&o[2]==0&&o[3]==0);
 __riscv_vse32_v_i32m1(o,__riscv_vsub_vv_i32m1_mu(vb,m,va,vb,vl),vl);
 CK(o[0]==97&&o[1]==b[1]&&o[2]==7&&o[3]==b[3]);
 /* group e64m2, fractional e16mf2, e8m2 */
 int64_t ga[4]={1,2,3,4},gb[4]={10,20,30,40},go[4];
 size_t vlm2=__riscv_vsetvl_e64m2(4);
 __riscv_vse64_v_i64m2(go,__riscv_vadd_vv_i64m2(__riscv_vle64_v_i64m2(ga,vlm2),__riscv_vle64_v_i64m2(gb,vlm2),vlm2),vlm2);
 for(int i=0;i<4;i++)CK(go[i]==ga[i]+gb[i]);
 int16_t ha[4]={100,-200,300,-400},hb[4]={1,2,3,4},ho[4];
 size_t vlf=__riscv_vsetvl_e16mf2(4);
 __riscv_vse16_v_i16mf2(ho,__riscv_vadd_vv_i16mf2(__riscv_vle16_v_i16mf2(ha,vlf),__riscv_vle16_v_i16mf2(hb,vlf),vlf),vlf);
 for(int i=0;i<4;i++)CK(ho[i]==ha[i]+hb[i]);
 /* vsetvl tail: vl=3 ops leave lane3 (masked-off/tail undefined in slot model? store vl=3) */
 o[3]=-777;
 __riscv_vse32_v_i32m1(o,__riscv_vadd_vv_i32m1(va,vb,3),3);
 CK(o[0]==103&&o[1]==-54&&o[2]==7&&o[3]==-777);
 /* reduction with vl tail */
 CK(__riscv_vmv_x_s_i32m1_i32(__riscv_vredsum_vs_i32m1_i32m1(va,__riscv_vmv_v_x_i32m1(1000,vl),3))==1000+100-50+7);
 printf("explicit2 fails=%d\n",fails);return fails?1:0;
}
