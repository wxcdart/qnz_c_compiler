/* Full-width images for AAPCS64 quad HFA lanes. The existing low-64
 * bank and its private va_list cursor stride are unchanged. */
#ifndef ZERO_CC_AARCH64_VARARG_SAVE_H
#define ZERO_CC_AARCH64_VARARG_SAVE_H

#define ZC_A64_VA_Q_SLOT_BYTES 16
#define ZC_A64_VA_Q_SAVE_BYTES (8 * ZC_A64_VA_Q_SLOT_BYTES)

#endif
