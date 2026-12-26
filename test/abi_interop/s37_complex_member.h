/* A record with a _Complex member is SSE class when the member is floating. */
typedef struct { _Complex float z; } CF;
typedef struct { _Complex double z; } CD;
typedef struct { _Complex float z; float f; } CFF;
typedef struct { _Complex int z; } CI;
void zc_call_gc(void);
void gc_call_zc(void);
