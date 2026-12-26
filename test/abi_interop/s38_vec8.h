/* 8-byte vectors travel in SSE registers, named or not. */
#include <stdarg.h>
typedef int __attribute__((vector_size(8))) v2si;
typedef float __attribute__((vector_size(8))) v2sf;
typedef short __attribute__((vector_size(8))) v4hi;
void zc_call_gc(void);
void gc_call_zc(void);
