#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_POSIX_TYPES_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_POSIX_TYPES_H

/* Linux musl's bits/alltypes.h uses this guard and a signed 64-bit type.
 * The compiler's existing __INT64_TYPE__ has the right rank for each ISA. */
#define ZC_VIRTUAL_LINUX_OFF_T \
    "#ifndef __DEFINED_off_t\n" \
    "typedef __INT64_TYPE__ off_t;\n" \
    "#define __DEFINED_off_t\n" \
    "#endif\n"

/* Match the Linux musl signed size type and its bits/alltypes.h guard. */
#define ZC_VIRTUAL_LINUX_SSIZE_T \
    "#ifndef __DEFINED_ssize_t\n" \
    "#if __SIZEOF_POINTER__ == 4\n" \
    "typedef int ssize_t;\n" \
    "#else\n" \
    "typedef long ssize_t;\n" \
    "#endif\n" \
    "#define __DEFINED_ssize_t\n" \
    "#endif\n"

#define ZC_VIRTUAL_POSIX_SSIZE_T \
    "#ifdef __linux__\n" \
    ZC_VIRTUAL_LINUX_SSIZE_T \
    "#else\n" \
    "typedef long ssize_t;\n" \
    "#endif\n"

/* unistd.h and sys/types.h also had off_t outside the Linux path. */
#define ZC_VIRTUAL_POSIX_OFF_T \
    "#ifdef __linux__\n" \
    ZC_VIRTUAL_LINUX_OFF_T \
    "#else\n" \
    "typedef long off_t;\n" \
    "#endif\n"

/* Keep the hosted process and UID ABI independent of pointer width. */
#define ZC_VIRTUAL_LINUX_PID_T \
    "#ifndef __DEFINED_pid_t\n" \
    "typedef int pid_t;\n" \
    "#define __DEFINED_pid_t\n" \
    "#endif\n"

#define ZC_VIRTUAL_LINUX_UID_T \
    "#ifndef __DEFINED_uid_t\n" \
    "typedef unsigned int uid_t;\n" \
    "#define __DEFINED_uid_t\n" \
    "#endif\n"

#define ZC_VIRTUAL_LINUX_GID_T \
    "#ifndef __DEFINED_gid_t\n" \
    "typedef unsigned int gid_t;\n" \
    "#define __DEFINED_gid_t\n" \
    "#endif\n"

#define ZC_VIRTUAL_LINUX_GETEUID \
    ZC_VIRTUAL_LINUX_UID_T \
    "uid_t geteuid(void);\n"

#endif
