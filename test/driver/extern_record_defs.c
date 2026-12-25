/* Definitions for extern_record_main.c. */
typedef struct { int m[2]; } Pair;
typedef struct { short m[3]; } Odd;
typedef struct { int m[6]; } Wide;
typedef int V4 __attribute__((vector_size(16)));

Pair ga, ha = {{1, 2}};
Odd gs, hs = {{3, 4, 5}};
Wide gw, hw = {{1, 2, 3, 4, 5, 6}};
V4 v4 = {1, 2, 3, 4};
