#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_POSIX_TYPES_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_POSIX_TYPES_H

/* Linux musl's bits/alltypes.h uses this guard and a signed 64-bit type.
 * The compiler's existing __INT64_TYPE__ has the right rank for each ISA. */
#define ZC_VIRTUAL_LINUX_OFF_T \
    "#ifndef __DEFINED_off_t\n" \
    "typedef __INT64_TYPE__ off_t;\n" \
    "#define __DEFINED_off_t\n" \
    "#endif\n"

/* unistd.h and sys/types.h also had off_t outside the Linux path. */
#define ZC_VIRTUAL_POSIX_OFF_T \
    "#ifdef __linux__\n" \
    ZC_VIRTUAL_LINUX_OFF_T \
    "#else\n" \
    "typedef long off_t;\n" \
    "#endif\n"

#endif
