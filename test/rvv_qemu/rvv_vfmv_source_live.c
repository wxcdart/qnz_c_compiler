/* Sprint 1394 (outside PR #2, issue #1): the esz=2 RVV vfmv.v.f
 * emitters narrowed the scalar source register in place
 * (fcvt.s.d fs1, fs1; restore fcvt.d.s fs1, fs1), clobbering a live
 * f64 source. The fix narrows via the backend FP scratch f15/fa5
 * (fp_scratch_reg1, excluded from allocation in regalloc) in both
 * the raw and text emitters. Execution checks the broadcast lane
 * and that every live double survives bit-exactly; the rvv_qemu
 * gate additionally rejects any same-register fcvt.s.d narrow
 * in this file's text and raw output, which is the emitter
 * contract the in-place sequence violated. */
#include <riscv_vector.h>
#include <stdint.h>
#include <string.h>

__attribute__((noinline)) static double probe(double a, double b, double c,
                                              double d, double e, double f,
                                              double g, double h, float *out) {
    size_t vl = __riscv_vsetvl_e32m1(4);
    vfloat32m1_t v = __riscv_vfmv_v_f_f32m1((float)a, vl);
    __riscv_vse32_v_f32m1(out, v, vl);
    return a + b + c + d + e + f + g + h;
}

int main(void) {
    float out[4] = {0, 0, 0, 0};
    double r = probe(1.2345678901234567, 2.3456789012345678,
                     3.4567890123456789, 4.567890123456789,
                     5.6789012345678901, 6.7890123456789012,
                     7.8901234567890123, 8.9012345678901234, out);
    double expect = 1.2345678901234567 + 2.3456789012345678 +
                    3.4567890123456789 + 4.567890123456789 +
                    5.6789012345678901 + 6.7890123456789012 +
                    7.8901234567890123 + 8.9012345678901234;
    uint64_t rb, eb;
    memcpy(&rb, &r, 8);
    memcpy(&eb, &expect, 8);
    if (rb != eb) return 1;
    if (out[0] != (float)1.2345678901234567) return 2;
    return 0;
}
