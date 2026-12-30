/* Sprint 1442: an 8192-aligned .bss with empty .data must keep its
 * alignment (was placed at 0x401000, rc13).  Linked --no-zerocc-rt
 * so .data stays empty; the buffer TU is gcc-compiled because zerocc
 * emits zero-init globals as .data. */
extern char bss_align8192_buf[16];

int main(void) {
    if (((unsigned long)bss_align8192_buf & 8191UL) != 0) return 13;
    if (bss_align8192_buf[0] != 0 || bss_align8192_buf[15] != 0) return 14;
    bss_align8192_buf[15] = 1;
    return bss_align8192_buf[15] == 1 ? 42 : 15;
}
