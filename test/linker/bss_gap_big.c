/* Sprint 934 fixture: page-aligned foreign .bss after a small one,
 * forcing a ~4K alignment gap inside the output .bss. */
_Alignas(4096) char big_bss[16];
