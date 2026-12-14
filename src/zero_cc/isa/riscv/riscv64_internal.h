#ifndef ZERO_CC_RISCV64_INTERNAL_H
#define ZERO_CC_RISCV64_INTERNAL_H
/* Shared declarations for the RISC-V 64 raw (machine-code) emitter files:
 * riscv64.c, riscv64_fp.c and riscv64_syscall_trap.c. Private to src/zero_cc/isa/riscv. */

#include <stdint.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

void riscv64_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void riscv64_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void riscv64_emit_vloadss(ZeroCCCompiler *c, int dst, int base, int32_t offset);
void riscv64_emit_vloadss_raw(ZeroCCCompiler *c, int dst, int base, int32_t offset);
void riscv64_emit_vstoress(ZeroCCCompiler *c, int src, int base, int32_t offset);
void riscv64_emit_vstoress_raw(ZeroCCCompiler *c, int src, int base, int32_t offset);
void riscv64_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset);
void riscv64_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_fp_neg(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2);
void riscv64_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src);
void riscv64_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src);
void riscv64_emit_fp_mov(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_fp_cvtss2sd(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_fp_cvttsd2ss(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_fp_cvtsd2ss(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int fp_dst, int int_src);
void riscv64_emit_vload(ZeroCCCompiler *c, int dst, int base, int32_t offset);
void riscv64_emit_vstore(ZeroCCCompiler *c, int src, int base, int32_t offset);
void riscv64_emit_vaddps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vsubps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vmulps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vdivps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vaddpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vsubpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vmulpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vdivpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpaddb(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpsubb(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpaddw(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpsubw(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpmullw(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpaddd(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpsubd(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vpmulld(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vmovaps(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_vandps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vorps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
void riscv_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
void riscv64_emit_mfence(ZeroCCCompiler *c);
void riscv64_emit_trap(ZeroCCCompiler *c);
void riscv64_emit_trap_asm(ZeroCCCompiler *c, FILE *out);
void riscv64_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr, int val, int desired, int width, FILE *out);
void riscv_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg);
void riscv_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out);
void riscv64_emit_ovf_trap(ZeroCCCompiler *c, int res, int a, int b,
                                  int width, int op);
void riscv64_emit_asan_check(ZeroCCCompiler *c, int phys, int size, int is_write);
void riscv64_emit_call(ZeroCCCompiler *c, const char *func_name);

#endif
