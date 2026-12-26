/* A 9-16 byte record with a misaligned member is MEMORY class: it travels on
 * the stack, takes no register, and returns through a hidden pointer. */
typedef struct { char a; double b; } __attribute__((packed)) P;
typedef struct { short h; long l; int i; } __attribute__((packed)) Q;
#define SIG P x, long y, double z, Q q, long t, P s, double u
long zc_mix(SIG);
long gc_mix(SIG);
P zc_ret(long n);
P gc_ret(long n);
long zc_var(int n, ...);
long gc_var(int n, ...);
void zc_call_gc(void);
void gc_call_zc(void);
