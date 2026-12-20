#ifndef ZERO_CC_LINKER_PARTIAL_LINK_H
#define ZERO_CC_LINKER_PARTIAL_LINK_H

/* Strict driver for the standalone x86-64 ELF64 ET_REL -> ET_REL mode.
 * argv has already had response files expanded. */
int zc_partial_link_main(int argc, char *const argv[]);

#endif
