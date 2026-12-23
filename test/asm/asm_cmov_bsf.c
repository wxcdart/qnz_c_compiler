/* x86-64 AT&T register-only conditional moves and low-set-bit scans. */
#if defined(__x86_64__)
#define SELECT(name, ty, test, move)                                                  \
    static __attribute__((noinline)) ty name(ty cond, ty src, ty dst) {                \
        __asm__(test " %2,%2; " move " %1,%0" : "+r"(dst) : "r"(src), "r"(cond) : "cc"); \
        return dst;                                                                  \
    }
SELECT(pick_eq, short, "testw", "cmovew")
SELECT(pick_ne, short, "testw", "cmovnew")
SELECT(pick_gt, short, "testw", "cmovgw")
SELECT(pick_lt, int, "testl", "cmovl")
SELECT(pick_le, long, "testq", "cmovleq")
SELECT(pick_ne32, int, "testl", "cmovnel")
#define SCAN(name, ty, insn)                                      \
    static __attribute__((noinline)) ty name(ty src) {             \
        ty dst;                                                   \
        __asm__(insn " %1,%0" : "=r"(dst) : "r"(src) : "cc");       \
        return dst;                                               \
    }
SCAN(scan16, unsigned short, "bsfw")
SCAN(scan32, unsigned int, "bsf")
SCAN(scan64, unsigned long, "bsfq")
#endif

int main(void) {
#if defined(__x86_64__)
    if (pick_eq(0, 513, 19) != 513 || pick_eq(1, 513, 19) != 19) return 1;
    if (pick_ne(1, 513, 19) != 513 || pick_ne(0, 513, 19) != 19) return 2;
    if (pick_gt(1, 513, 19) != 513 || pick_gt(-1, 513, 19) != 19) return 3;
    if (pick_lt(-1, 70001, 19) != 70001 || pick_lt(1, 70001, 19) != 19) return 4;
    if (pick_le(0, 1L << 34, 19) != 1L << 34 || pick_le(1, 1L << 34, 19) != 19) return 5;
    if (pick_ne32(1, 70001, 19) != 70001 || pick_ne32(0, 70001, 19) != 19) return 6;
    if (scan16(32768) != 15 || scan32(1U << 31) != 31 || scan64(1UL << 61) != 61) return 7;
#endif
    return 0;
}
