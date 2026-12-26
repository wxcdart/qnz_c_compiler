/* A capturing nested function called through a pointer, with arguments that
 * System V places by class: large records, float records, 16-byte vectors. */
typedef struct { double a, b, c; } D3;
typedef struct { long a, b, c; } L3;
typedef struct { double a, b; } D2;
typedef struct { double a; long b; } DI;
typedef float __attribute__((vector_size(16))) V4;
typedef int (*cb_big)(D3, long, L3, int);
typedef int (*cb_fp)(double, double, double, double, double, double, double, D2, DI, V4, double);
void zc_call_gc(void);
void zc_call_zc(void);
void gc_call_zc(void);
void gc_drive(cb_big big, cb_fp fp);
void zc_drive(cb_big big, cb_fp fp);
