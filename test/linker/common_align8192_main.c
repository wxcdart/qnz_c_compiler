/* Sprint 1442: an _Alignas(8192) SHN_COMMON must keep its alignment
 * (was capped to 8, rc13 vs GCC rc42).  pad_data puts content in
 * .data before the common so the capped offset is observable. */
extern char common_align8192_buf[16];

int common_align8192_pad = 1;

int main(void) {
    if (((unsigned long)common_align8192_buf & 8191UL) != 0) return 13;
    if (common_align8192_pad != 1) return 14;
    if (common_align8192_buf[0] != 0) return 15;
    common_align8192_buf[0] = 1;
    return 42;
}
