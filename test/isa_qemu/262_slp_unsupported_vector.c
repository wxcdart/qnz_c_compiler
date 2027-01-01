/* Sprint 1570: at -O2 the SLP pass packed two-double results into vector ops
 * that AArch32 cannot emit (the add vanished) and that RISC-V without V traps on. */
struct pair { double x, y; };
static volatile double seed = 1.25;

#define EW(name, type, op) \
    static __attribute__((noinline)) type name(type a, type b) { return a op b; }
EW(cadd, double _Complex, +)
EW(csub, double _Complex, -)
EW(fadd, float _Complex, +)

static __attribute__((noinline)) struct pair twice(struct pair s) {
    s.x += s.x;
    s.y += s.y;
    return s;
}

static __attribute__((noinline)) struct pair prod(struct pair a, struct pair b) {
    struct pair r;
    r.x = a.x * b.x;
    r.y = a.y * b.y;
    return r;
}

int main(void) {
    double _Complex a, b, r;
    float _Complex f;
    __real__ a = seed;
    __imag__ a = 2;
    __real__ b = 3;
    __imag__ b = seed;
    r = cadd(a, b);
    if (__real__ r != 4.25 || __imag__ r != 3.25) return 1;
    r = csub(a, b);
    if (__real__ r != -1.75 || __imag__ r != 0.75) return 2;
    __real__ f = (float)seed;
    __imag__ f = 2;
    f = fadd(f, f);
    if (__real__ f != 2.5f || __imag__ f != 4) return 3;
    struct pair p = {seed, 2}, q = {4, seed};
    struct pair s = twice(p);
    if (s.x != 2.5 || s.y != 4) return 4;
    s = prod(p, q);
    if (s.x != 5 || s.y != 2.5) return 5;
    return 0;
}
