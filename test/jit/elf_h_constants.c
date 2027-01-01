/* Sprint 1537: the built-in <elf.h> lacked most constants, among them
 * SHT_GNU_HASH, PT_GNU_STACK, R_X86_64_GOTPCRELX and AT_HWCAP. */
#include <elf.h>
#include <stdio.h>

int main(void) {
    int bad = 0;
    if (SHT_GNU_HASH != 0x6ffffff6 || PT_GNU_STACK != 0x6474e551) bad |= 1;
    if (R_X86_64_GOTPCRELX != 41 || R_AARCH64_CALL26 != 283 ||
        R_ARM_CALL != 28 || R_RISCV_CALL_PLT != 19) bad |= 2;
    if (AT_HWCAP != 16 || NT_GNU_BUILD_ID != 3 || DT_GNU_HASH != 0x6ffffef5) bad |= 4;
    if (DT_INIT_ARRAY != 25 || DT_BIND_NOW != 24 || PT_NULL != 0) bad |= 8;
    if (sizeof(Elf64_Ehdr) != 64 || sizeof(Elf64_Sym) != 24 ||
        sizeof(Elf64_Rela) != 24 || sizeof(Elf32_Ehdr) != 52 ||
        sizeof(Elf64_Nhdr) != 12) bad |= 16;
    if (ELF64_R_TYPE(ELF64_R_INFO(7, 41)) != 41 || ELF64_R_SYM(ELF64_R_INFO(7, 41)) != 7 ||
        ELF64_ST_INFO(STB_GLOBAL, STT_FUNC) != 0x12) bad |= 32;
    if (bad) printf("FAIL: %d\n", bad);
    else printf("ok\n");
    return bad;
}
