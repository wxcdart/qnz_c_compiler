#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_ALLTYPES_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_ALLTYPES_H

/* One guarded fragment per public type, as in musl's bits/alltypes.h
 * (Sprint 1461). A header lists the types musl declares in it; the guard
 * makes any include order safe. */
#include "zero_cc/core/virtual_headers_posix_stat_types.h"

#define ZC_TYPE(name, decl) \
    "#ifndef __DEFINED_" name "\n" decl "\n#define __DEFINED_" name "\n#endif\n"

#define ZC_TYPE_BY_TIME64(name, ilp32, other) \
    ZC_TYPE(name, "#if " ZC_VIRTUAL_LINUX_ILP32_TIME64 "\ntypedef " ilp32 " " name \
                  ";\n#else\ntypedef " other " " name ";\n#endif")

#define ZC_TYPE_TIME_T ZC_TYPE_BY_TIME64("time_t", "long long", "long")
#define ZC_TYPE_SUSECONDS_T ZC_TYPE_BY_TIME64("suseconds_t", "long long", "long")
#define ZC_TYPE_CLOCK_T ZC_TYPE("clock_t", "typedef long clock_t;")
#define ZC_TYPE_CLOCKID_T ZC_TYPE("clockid_t", "typedef int clockid_t;")
#define ZC_TYPE_TIMER_T ZC_TYPE("timer_t", "typedef void *timer_t;")
#define ZC_TYPE_USECONDS_T ZC_TYPE("useconds_t", "typedef unsigned int useconds_t;")
#define ZC_TYPE_ID_T ZC_TYPE("id_t", "typedef unsigned int id_t;")
#define ZC_TYPE_KEY_T ZC_TYPE("key_t", "typedef int key_t;")
#define ZC_TYPE_FSBLKCNT_T ZC_TYPE("fsblkcnt_t", "typedef __UINT64_TYPE__ fsblkcnt_t;")
#define ZC_TYPE_FSFILCNT_T ZC_TYPE("fsfilcnt_t", "typedef __UINT64_TYPE__ fsfilcnt_t;")

#endif
