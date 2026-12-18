/* Check named operation slots after the real backend registry initializes. */
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "backend_capability_slots.h"

static int check_vsetvli(ZeroCCISA isa, const char *name, int expected) {
    const ZeroCCISABackend *be = zero_cc_get_backend(isa);
    if (!be || !be->rvv) {
        fprintf(stderr, "%s: expected an attached RVV vtable group\n", name);
        return 1;
    }
    int raw = ZC_VSETVLI_RAW(be) != NULL;
    int text = ZC_VSETVLI_TEXT(be) != NULL;
    if (raw != expected || text != expected) {
        fprintf(stderr, "%s: VSETVLI raw=%d text=%d, want %d for both\n",
                name, raw, text, expected);
        return 1;
    }
    printf("%s: VSETVLI raw=%d text=%d (group is wired)\n", name, raw, text);
    return 0;
}

int main(void) {
    int failed = check_vsetvli(ISA_RISCV64, "riscv64", 1);
    failed |= check_vsetvli(ISA_X86_64, "x86-64", 0);
    failed |= check_vsetvli(ISA_AARCH64, "aarch64", 0);
    return failed != 0;
}
