/* Sprint 934: .bss memsz must include alignment gaps. Foreign gcc
 * objects place a 3-byte .bss then a 4096-aligned 16-byte .bss; the
 * gap counted in symbol offsets but not memsz, so big_bss sat past
 * LOAD p_memsz and segfaulted on first touch. */
extern char small_bss[3];
extern char big_bss[16];

int main(void) {
    if (((unsigned long)big_bss & 4095UL) != 0) return 1;
    if (small_bss[0] != 0 || big_bss[0] != 0 || big_bss[15] != 0) return 2;
    big_bss[15] = 7;
    small_bss[0] = 3;
    if (big_bss[15] != 7 || small_bss[0] != 3) return 3;
    if (big_bss[0] != 0 || small_bss[2] != 0) return 4;
    return 0;
}
