/* Tentative definitions: SHN_COMMON when compiled by gcc -fcommon
 * (Sprint 928). zerocc's own emitter puts these in .bss, so the
 * regression case compiles this file with the system gcc. */
int common_buf[64];
int common_scalar;
_Alignas(64) int common_cache[16];
