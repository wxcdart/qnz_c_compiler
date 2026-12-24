/* Sprint 1166: a function-type redeclaration must keep its asm label.
 *
 * `__typeof__(f)` on a direct function designator has function type, so
 * the musl time64 redirect shape
 *     int clock_gettime(...);
 *     __typeof__(clock_gettime) clock_gettime __asm__("__clock_gettime64");
 * redeclares the function instead of declaring a pointer object that
 * shadows it.  The label binds through the symbol registry, whether it
 * first appears on the spelled prototype, on the typeof redeclaration,
 * on a function-typedef declaration, or on an extern redeclaration.
 * Pointer objects keep pointer type: `__typeof__(f) *p` and
 * `__typeof__(p) q` are function pointers, as is the comma operand. */
int zc1166_impl64(int x) { return x + 41; }

int zc1166_probe(int) __asm__("zc1166_impl64");
__typeof__(zc1166_probe) zc1166_probe __asm__("zc1166_impl64");

int zc1166_musl(int);
__typeof__(zc1166_musl) zc1166_musl __asm__("zc1166_impl64");

typedef int Zc1166Fn(int);
Zc1166Fn zc1166_typedef __asm__("zc1166_impl64");

extern __typeof__(zc1166_probe) zc1166_extern __asm__("zc1166_impl64");

/* Tags are a separate namespace: the struct tag must not shadow the
 * function designator (musl `__REDIR(stat, __stat_time64)`). */
struct zc1166_stat { int x; };
int zc1166_stat(int);
__typeof__(zc1166_stat) zc1166_stat __asm__("zc1166_impl64");

__typeof__(zc1166_probe) *zc1166_pp = zc1166_impl64;
__typeof__(zc1166_pp) zc1166_pp2 = zc1166_impl64;
__typeof__((void)0, zc1166_probe) zc1166_cp = zc1166_impl64;

int main(void) {
    __typeof__(zc1166_probe) *lp = zc1166_impl64;
    __typeof__(zc1166_pp) lp2 = zc1166_impl64;
    if (zc1166_probe(1) != 42) return 1;
    if (zc1166_musl(1) != 42) return 2;
    if (zc1166_typedef(1) != 42) return 3;
    if (zc1166_extern(1) != 42) return 4;
    if (zc1166_stat(1) != 42) return 9;
    if (zc1166_pp(1) != 42 || zc1166_pp2(1) != 42 || zc1166_cp(1) != 42) return 5;
    if (lp(1) != 42 || lp2(1) != 42) return 6;
    if (zc1166_pp != zc1166_impl64 || zc1166_cp != zc1166_impl64) return 7;
    return 0;
}
