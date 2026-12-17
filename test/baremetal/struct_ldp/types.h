#ifndef ZEROCC_STRUCT_LDP_TYPES_H
#define ZEROCC_STRUCT_LDP_TYPES_H
#include <stdint.h>
#if STRUCT_UNSIGNED
    typedef uint64_t Word;
#else
    typedef int64_t Word;
#endif
typedef struct { Word x, y; int id, flags; } P;
#endif
