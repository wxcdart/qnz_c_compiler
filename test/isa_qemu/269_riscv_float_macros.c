/* Sprint 1577: RISC-V float ABI macros were never predefined. */
#include <stdio.h>
int main(void) {
    int flen = 0, dbl = 0, soft = 0, div = 0;
#ifdef __riscv_flen
    flen = __riscv_flen;
#endif
#ifdef __riscv_float_abi_double
    dbl = __riscv_float_abi_double;
#endif
#ifdef __riscv_float_abi_soft
    soft = 1;
#endif
#ifdef __riscv_fdiv
    div = __riscv_fdiv + __riscv_fsqrt;
#endif
    printf("%d %d %d %d\n", flen, dbl, soft, div);
    return 0;
}
