#ifndef ZERO_CC_DRIVER_ASM_SOURCE_H
#define ZERO_CC_DRIVER_ASM_SOURCE_H

/* Assemble preprocessed x86-64 source to an ELF64 relocatable object. */
int zc_asm_source_elf(const char *input, char *text, const char *output);

#endif
