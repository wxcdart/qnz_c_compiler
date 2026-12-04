/* i8/u8/i16/u16 vadd/vsub through the virtual riscv_vector.h. */
#include <riscv_vector.h>
#include <stdio.h>
int main(void) {
    int8_t a8[16], b8[16], o8[16]; uint8_t ua[16], ub[16], uo[16];
    int16_t a16[8], b16[8], o16[8]; uint16_t va[8], vb[8], vo[8];
    for (int i = 0; i < 16; i++) { a8[i] = (int8_t)(i * 9 - 60); b8[i] = (int8_t)(100 - i * 7); ua[i] = (uint8_t)(i * 17); ub[i] = (uint8_t)(250 - i * 3); }
    for (int i = 0; i < 8; i++) { a16[i] = (int16_t)(i * 1000 - 9000); b16[i] = (int16_t)(20000 - i * 2500); va[i] = (uint16_t)(i * 9000); vb[i] = (uint16_t)(60000 - i * 700); }
    size_t vl = __riscv_vsetvl_e8m1(16);
    __riscv_vse8_v_i8m1(o8, __riscv_vadd_vv_i8m1(__riscv_vle8_v_i8m1(a8, vl), __riscv_vle8_v_i8m1(b8, vl), vl), vl);
    for (int i = 0; i < 16; i++) if (o8[i] != (int8_t)(a8[i] + b8[i])) { printf("i8 add %d\n", i); return 1; }
    __riscv_vse8_v_i8m1(o8, __riscv_vsub_vv_i8m1(__riscv_vle8_v_i8m1(a8, vl), __riscv_vle8_v_i8m1(b8, vl), vl), vl);
    for (int i = 0; i < 16; i++) if (o8[i] != (int8_t)(a8[i] - b8[i])) { printf("i8 sub %d\n", i); return 2; }
    __riscv_vse8_v_u8m1(uo, __riscv_vadd_vv_u8m1(__riscv_vle8_v_u8m1(ua, vl), __riscv_vle8_v_u8m1(ub, vl), vl), vl);
    for (int i = 0; i < 16; i++) if (uo[i] != (uint8_t)(ua[i] + ub[i])) { printf("u8 add %d\n", i); return 3; }
    size_t v2 = __riscv_vsetvl_e16m1(8);
    __riscv_vse16_v_i16m1(o16, __riscv_vadd_vv_i16m1(__riscv_vle16_v_i16m1(a16, v2), __riscv_vle16_v_i16m1(b16, v2), v2), v2);
    for (int i = 0; i < 8; i++) if (o16[i] != (int16_t)(a16[i] + b16[i])) { printf("i16 add %d\n", i); return 4; }
    __riscv_vse16_v_i16m1(o16, __riscv_vsub_vv_i16m1(__riscv_vle16_v_i16m1(a16, v2), __riscv_vle16_v_i16m1(b16, v2), v2), v2);
    for (int i = 0; i < 8; i++) if (o16[i] != (int16_t)(a16[i] - b16[i])) { printf("i16 sub %d\n", i); return 5; }
    __riscv_vse16_v_u16m1(vo, __riscv_vadd_vv_u16m1(__riscv_vle16_v_u16m1(va, v2), __riscv_vle16_v_u16m1(vb, v2), v2), v2);
    for (int i = 0; i < 8; i++) if (vo[i] != (uint16_t)(va[i] + vb[i])) { printf("u16 add %d\n", i); return 6; }
    printf("rvv_vadd_narrow all ok\n");
    return 0;
}
