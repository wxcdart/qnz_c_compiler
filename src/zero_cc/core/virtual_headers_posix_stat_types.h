#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_POSIX_STAT_TYPES_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_POSIX_STAT_TYPES_H

/* These guarded text fragments match the Linux LP64 musl typedefs. */
#define ZC_VIRTUAL_LINUX_LP64_STAT "defined(__linux__) && __SIZEOF_POINTER__ == 8"

#define ZC_VIRTUAL_LP64_DEVICE_TYPES \
    "#ifndef __DEFINED_dev_t\ntypedef unsigned long dev_t;\n#define __DEFINED_dev_t\n#endif\n" \
    "#ifndef __DEFINED_ino_t\ntypedef unsigned long ino_t;\n#define __DEFINED_ino_t\n#endif\n" \
    "#ifndef __DEFINED_mode_t\ntypedef unsigned int mode_t;\n#define __DEFINED_mode_t\n#endif\n"

#define ZC_VIRTUAL_LP64_BLOCK_TYPES \
    "#if defined(__x86_64__)\n" \
    "#ifndef __DEFINED_blksize_t\ntypedef long blksize_t;\n#define __DEFINED_blksize_t\n#endif\n" \
    "#ifndef __DEFINED_nlink_t\ntypedef unsigned long nlink_t;\n#define __DEFINED_nlink_t\n#endif\n" \
    "#else\n" \
    "#ifndef __DEFINED_blksize_t\ntypedef int blksize_t;\n#define __DEFINED_blksize_t\n#endif\n" \
    "#ifndef __DEFINED_nlink_t\ntypedef unsigned int nlink_t;\n#define __DEFINED_nlink_t\n#endif\n" \
    "#endif\n" \
    "#ifndef __DEFINED_blkcnt_t\ntypedef long blkcnt_t;\n#define __DEFINED_blkcnt_t\n#endif\n"

#define ZC_VIRTUAL_LP64_TIMESPEC \
    "#ifndef __DEFINED_time_t\ntypedef long time_t;\n#define __DEFINED_time_t\n#endif\n" \
    "#ifndef __DEFINED_struct_timespec\n" \
    "struct timespec { time_t tv_sec; long tv_nsec; };\n" \
    "#define __DEFINED_struct_timespec\n#endif\n"

#endif
