#include <stdint.h>

int8_t ext_i8;
int16_t ext_i16;

/* Read in the defining TU, independently of extern-load lowering. */
int read_i8(void) { return ext_i8; }
int read_i16(void) { return ext_i16; }
