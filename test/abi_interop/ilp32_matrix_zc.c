/* Sprint 995 ILP32 placement matrix provider (shared by _gc/_zc TUs). */
#include <stdarg.h>
typedef float v2f __attribute__((vector_size(8)));
typedef float v4f __attribute__((vector_size(16)));
struct H2 { float a, b; };
struct H3 { float a, b, c; };
struct H4 { float a, b, c, d; };
struct HD2 { double a, b; };
struct S4 { int a; };
struct S8 { int a, b; };
struct S12 { int a, b, c; };
struct S16 { int a, b, c, d; };
struct S24 { int a, b, c, d, e, f; };
union U8 { long long ll; struct { int lo, hi; } w; };

long long mx_pair_boundary(int a, int b, int c, long long v) {
    return v + a + b + c;
}
long long mx_pair_ret(int a, long long v) { return v * 3 + a; }
double mx_mix_fd(float f, double d) { return d + f; }
float mx_ret_f(double d) { return (float)(d * 2.0); }
double mx_ret_d(float f) { return f * 3.0; }
struct H2 mx_hfa2(struct H2 h) { struct H2 r = {h.b, h.a + 1.0f}; return r; }
struct H3 mx_hfa3(struct H3 h) { struct H3 r = {h.c, h.b, h.a}; return r; }
struct H4 mx_hfa4(struct H4 h) {
    struct H4 r = {h.d, h.c, h.b, h.a}; return r;
}
struct HD2 mx_hfad2(struct HD2 h) { struct HD2 r = {h.b, h.a}; return r; }
v2f mx_vec8(v2f v) { v2f r = {v[1], v[0] + 1.0f}; return r; }
v4f mx_vec16(v4f v) { v4f r = {v[3], v[2], v[1], v[0]}; return r; }
struct S4 mx_s4(struct S4 s) { struct S4 r = {s.a + 1}; return r; }
struct S8 mx_s8(struct S8 s) { struct S8 r = {s.b, s.a}; return r; }
struct S12 mx_s12(struct S12 s) { struct S12 r = {s.c, s.b, s.a}; return r; }
struct S16 mx_s16(struct S16 s) {
    struct S16 r = {s.d, s.c, s.b, s.a}; return r;
}
struct S24 mx_s24(struct S24 s) {
    struct S24 r = {s.f, s.e, s.d, s.c, s.b, s.a}; return r;
}
union U8 mx_u8(union U8 u) { union U8 r; r.ll = u.ll + 0x100000001LL; return r; }
float _Complex mx_cfloat(float _Complex z) { return z * 2.0f + 1.0f; }
double _Complex mx_cdouble(double _Complex z) { return z * 2.0 + 1.0; }
long long mx_variadic(int n, ...) {
    va_list ap; va_start(ap, n);
    long long acc = n;
    acc += va_arg(ap, int);
    acc += va_arg(ap, long long);
    acc += (long long)va_arg(ap, double);
    acc += va_arg(ap, int);
    va_end(ap);
    return acc;
}
/* AArch32: the named double uses r2:r3; tag uses the first stack word,
 * so the anonymous pair must skip the next (odd) stack word. */
int mx_base_named(int lead, double value, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    unsigned long long wide = va_arg(ap, unsigned long long);
    int end = va_arg(ap, int);
    va_end(ap);
    return lead == 11 && value == 2.25 && tag == 17 &&
           wide == 0x1234567802030405ULL && end == 89;
}
int mx_base_named_int(int lead, long long wide, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    double value = va_arg(ap, double);
    int end = va_arg(ap, int);
    va_end(ap);
    return lead == 31 && wide == -0x102030405LL && tag == 49 &&
           value == 8.125 && end == 71;
}
/* AArch32: r1 is skipped for the first anonymous pair. The next pair
 * starts at the even overflow position after a trailing int word. */
int mx_base_tail(int lead, ...) {
    va_list ap;
    va_start(ap, lead);
    double first = va_arg(ap, double);
    int odd = va_arg(ap, int);
    long long second = va_arg(ap, long long);
    int end = va_arg(ap, int);
    va_end(ap);
    return lead == 23 && first == 3.75 && odd == -5 &&
           second == -0x102030405LL && end == 55;
}
/* AArch32: r3 alone is not enough to take the pair. */
int mx_base_r3(int a, int b, int c, ...) {
#ifdef __ZEROCC__
    __builtin_va_list ap;
#else
    va_list ap;
#endif
    va_start(ap, c);
    double value = va_arg(ap, double);
    int end = va_arg(ap, int);
    va_end(ap);
    return a == 3 && b == 7 && c == 11 && value == 6.5 && end == 73;
}
long long mx_stack(int a,int b,int c,int d,int e,int f,int g,int h,
                   int i,int j, long long v, double x) {
    return v + a+b+c+d+e+f+g+h+i+j + (long long)x;
}
int mx_indirect_target(int a, long long v) { return a + (int)(v >> 32); }

struct S24 mx_indirect_fixed_result(int a, float s0, double d1, float s1,
                                    double d2, double d3, double d4, double d5,
                                    double d6, double d7, double spill,
                                    float tail, int b, int c, int d, int e)
{
    struct S24 r = {17, a == 11 && b == 22 && c == 33 && d == 44 && e == 55,
                    s0 == 1.25f && d1 == 2.5 && s1 == 3.75f,
                    d2 == 4.125 && d3 == 5.25 && d4 == 6.5 && d5 == 7.125 &&
                    d6 == 8.25 && d7 == 9.5,
                    spill == 10.75, tail == 11.125f};
    return r;
}

struct S24 mx_indirect_var_result(int a, int b, int c, int d, int e, int f,
                                  int g, double named, ...)
{
    va_list ap;
    va_start(ap, named);
    long long wide = va_arg(ap, long long);
    double other = va_arg(ap, double);
    int tail = va_arg(ap, int);
    va_end(ap);
    struct S24 r = {73, a == 11 && b == 22 && c == 33 && d == 44 && e == 55 &&
                    f == 66 && g == 77, named == 8.125,
                    wide == 0x1122334455667788LL, other == 9.625, tail == 91};
    return r;
}

/* Fixed callbacks cross back into the main TU while the capture lives.
 * The scalar case checks a by-reference write and the RV32 overflow
 * boundary. The result case also backfills/exhausts AArch32 VFP lanes. */
typedef int (*MxCaptureScalar)(int, int, int, int, int, int, int,
                              double, double, double, double, double,
                              double, double, double, double, float);
typedef struct S24 (*MxFixedSret)(int, float, double, float, double,
                                  double, double, double, double, double,
                                  double, float, int, int, int, int);
int mx_call_capture_scalar(MxCaptureScalar);
struct S24 mx_call_fixed_sret(MxFixedSret);

int mx_fixed_capture_scalar(int guard, int direct)
{
    int scalar_cb(int a, int b, int c, int d, int e, int f, int g,
                  double f0, double f1, double f2, double f3, double f4,
                  double f5, double f6, double f7, double spill, float tail)
    {
        guard += 2;
        return guard == 75 && a == 11 && b == 22 && c == 33 && d == 44 &&
               e == 55 && f == 66 && g == 77 && f0 == 1.125 && f1 == 2.25 &&
               f2 == 3.5 && f3 == 4.125 && f4 == 5.25 && f5 == 6.5 &&
               f6 == 7.125 && f7 == 8.25 && spill == 9.5 && tail == 10.75f;
    }
    int ok;
    if (direct)
        ok = scalar_cb(11, 22, 33, 44, 55, 66, 77, 1.125, 2.25,
                       3.5, 4.125, 5.25, 6.5, 7.125, 8.25, 9.5, 10.75f);
    else
        ok = mx_call_capture_scalar(scalar_cb);
    return ok && guard == 75;
}

struct S24 mx_fixed_capture_sret(int guard)
{
    struct S24 sret_cb(int a, float s0, double d1, float s1,
                       double d2, double d3, double d4, double d5,
                       double d6, double d7, double spill,
                       float tail, int b, int c, int d, int e)
    {
        struct S24 r = {guard, a == 11 && b == 22 && c == 33 && d == 44 && e == 55,
                        s0 == 1.25f && d1 == 2.5 && s1 == 3.75f,
                        d2 == 4.125 && d3 == 5.25 && d4 == 6.5 && d5 == 7.125 &&
                        d6 == 8.25 && d7 == 9.5,
                        spill == 10.75, tail == 11.125f};
        return r;
    }
    return mx_call_fixed_sret(sret_cb);
}

#if defined(__arm__)
struct MxComposite { double d; int i; };
typedef int (*MxCompositeCallback)(int, int, struct MxComposite, int,
                                   struct MxComposite, float, int);
int mx_call_capture_composite(MxCompositeCallback);

int mx_capture_composite(int guard)
{
    int callback(int a, int b, struct MxComposite first, int middle,
                 struct MxComposite second, float lane, int tail)
    {
        guard += 3;
        return guard == 76 && a == 11 && b == 22 && first.d == 1.25 &&
               first.i == 33 && middle == 44 && second.d == 2.5 &&
               second.i == 55 && lane == 3.75f && tail == 66;
    }
    return mx_call_capture_composite(callback) && guard == 76;
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
typedef int (*MxNamedPairCallback)(int, int, int, int, int, int, int,
                                   long long, int, long long, int);
int mx_call_capture_named_pair(MxNamedPairCallback);

int mx_capture_named_pair(int guard)
{
    int callback(int a, int b, int c, int d, int e, int f, int g,
                 long long split, int middle, long long full, int tail)
    {
        guard += 3;
        return guard == 76 && a == 11 && b == 22 && c == 33 && d == 44 &&
               e == 55 && f == 66 && g == 77 && split == 0x1122334455667788LL &&
               middle == 88 && full == -0x102030405060708LL && tail == 99;
    }
    return mx_call_capture_named_pair(callback) && guard == 76;
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
/* fa0-fa7 fill first. The next double splits across a7 and stack
 * word 0; two intervening words force word 3 to be skipped before
 * the fully stacked double. */
int mx_fixed_double_overflow(int a, int b, int c, int d, int e, int f, int g,
                             double f0, double f1, double f2, double f3,
                             double f4, double f5, double f6, double f7,
                             double split, int t0, int t1, double full, int tail)
{
    return a == 11 && b == 22 && c == 33 && d == 44 && e == 55 && f == 66 &&
           g == 77 && f0 == 1.125 && f1 == 2.25 && f2 == 3.5 && f3 == 4.125 &&
           f4 == 5.25 && f5 == 6.5 && f6 == 7.125 && f7 == 8.25 &&
           split == -9.625 && t0 == 88 && t1 == 99 && full == 10.375 && tail == 111;
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
/* The first pair skips odd a1; the int uses a4 and the double
 * skips odd a5. The final int then uses the stack. */
int mx_unnamed_pair_reg(int tag, ...)
{
#ifdef __ZEROCC__
    __builtin_va_list ap;
#else
    va_list ap;
#endif
    va_start(ap, tag);
    long long first = va_arg(ap, long long);
    int middle = va_arg(ap, int);
    double last = va_arg(ap, double);
    int tail = va_arg(ap, int);
    va_end(ap);
    return tag == 11 && first == 0x1122334455667788LL && middle == 22 &&
           last == 0x1.23456789abcdep+3 && tail == 33;
}

/* With only a7 free the first pair cannot split. The middle word
 * goes to the stack and leaves an odd stack cursor for the next pair. */
int mx_unnamed_pair_stack(int a, int b, int c, int d, int e, int f, int g, ...)
{
#ifdef __ZEROCC__
    __builtin_va_list ap;
#else
    va_list ap;
#endif
    va_start(ap, g);
    double first = va_arg(ap, double);
    int middle = va_arg(ap, int);
    long long last = va_arg(ap, long long);
    int tail = va_arg(ap, int);
    va_end(ap);
    return a == 11 && b == 22 && c == 33 && d == 44 && e == 55 &&
           f == 66 && g == 77 && first == -0x1.987654321abcdp+3 &&
           middle == 88 && last == -0x102030405060708LL && tail == 99;
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
/* The first overflow float uses a7; the second uses stack word 0. */
int mx_float_overflow_fixed(int a, int b, int c, int d, int e, int f, int g,
    float f0, float f1, float f2, float f3, float f4, float f5, float f6, float f7,
    float reg, float stack, int tag)
{
    return a == 11 && b == 22 && c == 33 && d == 44 && e == 55 && f == 66 && g == 77 &&
           f0 == 1.125f && f1 == 2.25f && f2 == 3.5f && f3 == 4.125f &&
           f4 == 5.25f && f5 == 6.5f && f6 == 7.125f && f7 == 8.25f &&
           reg == -9.625f && stack == 10.375f && tag == 88;
}

/* tag is the last named argument, in stack word 1. */
int mx_float_overflow_var(int a, int b, int c, int d, int e, int f, int g,
    float f0, float f1, float f2, float f3, float f4, float f5, float f6, float f7,
    float reg, float stack, int tag, ...)
{
    __builtin_va_list ap;
    va_start(ap, tag);
    double extra = va_arg(ap, double);
    int tail = va_arg(ap, int);
    va_end(ap);
    return a == 11 && b == 22 && c == 33 && d == 44 && e == 55 && f == 66 && g == 77 &&
           f0 == 1.125f && f1 == 2.25f && f2 == 3.5f && f3 == 4.125f &&
           f4 == 5.25f && f5 == 6.5f && f6 == 7.125f && f7 == 8.25f &&
           reg == -9.625f && stack == 10.375f && tag == 88 && extra == -11.75 && tail == 99;
}

typedef int (*MxFloatOverflow)(int, int, int, int, int, int, int,
    float, float, float, float, float, float, float, float, float, float, int);
int mx_call_float_overflow_cap(MxFloatOverflow);

/* The hidden capture makes both overflow floats use the private stack. */
int mx_float_overflow_cap(int guard)
{
    int cb(int a, int b, int c, int d, int e, int f, int g,
    float f0, float f1, float f2, float f3, float f4, float f5, float f6, float f7,
    float reg, float stack, int tag)
    {
        guard += 3;
        return guard == 76 && a == 11 && b == 22 && c == 33 && d == 44 && e == 55 && f == 66 && g == 77 &&
           f0 == 1.125f && f1 == 2.25f && f2 == 3.5f && f3 == 4.125f &&
           f4 == 5.25f && f5 == 6.5f && f6 == 7.125f && f7 == 8.25f &&
           reg == -9.625f && stack == 10.375f && tag == 88;
    }
    return mx_call_float_overflow_cap(cb) && guard == 76;
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
/* The first named overflow double splits at a7. Two intervening
 * ints make the fully stacked double skip word 3. The final named
 * tag occupies word 6, before the anonymous int/double/int tail. */
int mx_var_double_overflow(int a, int b, int c, int d, int e, int f, int g,
                           double f0, double f1, double f2, double f3,
                           double f4, double f5, double f6, double f7,
                           double split, int t0, int t1, double full, int tag, ...)
{
    __builtin_va_list ap;
    va_start(ap, tag);
    int first = va_arg(ap, int);
    double mid = va_arg(ap, double);
    int last = va_arg(ap, int);
    va_end(ap);
    return a == 11 && b == 22 && c == 33 && d == 44 && e == 55 && f == 66 &&
           g == 77 && f0 == 1.125 && f1 == 2.25 && f2 == 3.5 && f3 == 4.125 &&
           f4 == 5.25 && f5 == 6.5 && f6 == 7.125 && f7 == 8.25 &&
           split == -0x1.23456789abcdep+3 && t0 == 88 && t1 == 99 &&
           full == 0x1.987654321abcdp+3 && tag == 111 && first == 122 &&
           mid == -0x1.13579bdf02468p+4 && last == 133;
}
#endif

#if defined(__arm__)
union MxAlignedRecord { long long alignment; int words[2]; };
typedef int MxAlignedVector __attribute__((vector_size(8)));
/* n=0 skips r1, n=2 spills rather than splitting at r3,
 * and n=4 leaves the outgoing stack cursor on an odd word. */
int mx_va_aligned_record(int n, ...)
{
    __builtin_va_list ap;
    va_start(ap, n);
    int ok = 1;
    for (int i = 0; i < n; ++i) ok &= va_arg(ap, int) == i + 1;
    union MxAlignedRecord v = va_arg(ap, union MxAlignedRecord);
    int tail = va_arg(ap, int);
    va_end(ap);
    return ok && v.words[0] == 17 && v.words[1] == -291 && tail == 63;
}

int mx_va_aligned_vec(int n, ...)
{
    __builtin_va_list ap;
    va_start(ap, n);
    int ok = 1;
    for (int i = 0; i < n; ++i) ok &= va_arg(ap, int) == i + 1;
    MxAlignedVector v = va_arg(ap, MxAlignedVector);
    int tail = va_arg(ap, int);
    va_end(ap);
    return ok && v[0] == 23 && v[1] == -557 && tail == 91;
}

/* 1047: the named value is intact even when va_start miscounts it. */
static int mx_named_aligned_bits(union MxAlignedRecord p, int tail)
{
    return (p.words[0] == 17 && p.words[1] == -291) | ((tail == 83) << 1);
}

int mx_va_start_named_r1(int a, union MxAlignedRecord p, ...)
{
    __builtin_va_list ap;
    va_start(ap, p);
    int tail = va_arg(ap, int);
    va_end(ap);
    return mx_named_aligned_bits(p, tail);
}

int mx_va_start_named_r3(int a, int b, int c, union MxAlignedRecord p, ...)
{
    __builtin_va_list ap;
    va_start(ap, p);
    int tail = va_arg(ap, int);
    va_end(ap);
    return mx_named_aligned_bits(p, tail);
}

int mx_va_start_named_stack(int a, int b, int c, int d, int e,
                            union MxAlignedRecord p, ...)
{
    __builtin_va_list ap;
    va_start(ap, p);
    int tail = va_arg(ap, int);
    va_end(ap);
    return mx_named_aligned_bits(p, tail);
}

#endif

/* The static-chain thunk must not touch either unnamed argument stream. */
typedef int (*MxVarScalar)(int, ...);
typedef struct S24 (*MxVarSret)(int, int, int, int, int, int, int, double, ...);
int mx_call_var_scalar(MxVarScalar);
struct S24 mx_call_var_sret(MxVarSret);

int mx_var_capture_scalar(int guard, int direct)
{
    int scalar(int lead, ...)
    {
        /* Large entry frames must not use the incoming chain as scratch. */
        volatile char frame[4181];
        frame[4180] = 37;
        va_list ap, copy;
        va_start(ap, lead);
        va_copy(copy, ap);
        int first = va_arg(ap, int);
        long long wide = va_arg(ap, long long);
        double floating = va_arg(ap, double);
        int last = va_arg(ap, int);
        int again = va_arg(copy, int);
        va_end(copy);
        va_end(ap);
        guard += 2;
        return guard == 75 && frame[4180] == 37 && lead == 11 && first == 23 && again == 23 &&
               wide == 0x1122334455667788LL && floating == 9.625 && last == 91;
    }
    int ok = direct ? scalar(11, 23, 0x1122334455667788LL, 9.625, 91)
                    : mx_call_var_scalar(scalar);
    return ok && guard == 75;
}

struct S24 mx_var_capture_sret(int guard, int direct)
{
    struct S24 sret(int a, int b, int c, int d, int e, int f, int g, double named, ...)
    {
        va_list ap, copy;
        va_start(ap, named);
        va_copy(copy, ap);
        long long wide = va_arg(ap, long long);
        double other = va_arg(ap, double);
        int tail = va_arg(ap, int);
        long long again = va_arg(copy, long long);
        va_end(copy);
        va_end(ap);
        struct S24 r = {guard, a == 11 && b == 22 && c == 33 && d == 44 && e == 55 && f == 66 && g == 77,
                        named == 8.125, wide == 0x1122334455667788LL && wide == again,
                        other == 9.625, tail == 91};
        return r;
    }
    if (direct)
        return sret(11, 22, 33, 44, 55, 66, 77, 8.125, 0x1122334455667788LL, 9.625, 91);
    return mx_call_var_sret(sret);
}

#if defined(__riscv) && __riscv_xlen == 32
struct MxRv32F1 { float x; };

int mx_rv32_f1_arg(int before, struct MxRv32F1 h, float marker, int after)
{
    return (h.x == -6.25f) | ((marker == 9.5f) << 1) |
           ((before == 37 && after == 83) << 2);
}

struct MxRv32F1 mx_rv32_f1_ret(int selector)
{
    if (selector == 39) return (struct MxRv32F1){5.875f};
    struct MxRv32F1 result = {selector == 27 ? -13.75f : 4.5f};
    return result;
}

int mx_rv32_f1_exhaust(float f0, float f1, float f2, float f3,
                      float f4, float f5, float f6, float f7,
                      int before, struct MxRv32F1 h, int after)
{
    return (h.x == -6.25f) |
           ((f0 == 1.f && f1 == 2.f && f2 == 3.f && f3 == 4.f &&
             f4 == 5.f && f5 == 6.f && f6 == 7.f && f7 == 8.f) << 1) |
           ((before == 37 && after == 83) << 2);
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
/* Name the payload bits independently from the surrounding fixed arguments
 * and first two unnamed reads, so a shared placement bug cannot self-cancel. */
int mx_rv32_named_f2(int before, struct H2 h, float marker, int tag, ...)
{
    va_list ap;
    va_start(ap, tag);
    int first = va_arg(ap, int), next = va_arg(ap, int);
    va_end(ap);
    return (h.a == 2.25f) | ((h.b == -3.5f) << 1) | ((marker == 4.125f) << 2) |
           ((before == 17 && tag == 37) << 3) | ((first == 83 && next == 101) << 4);
}

int mx_rv32_named_f2_one_free(float f0, float f1, float f2, float f3,
                              float f4, float f5, float f6, int before,
                              struct H2 h, float marker, int tag, ...)
{
    va_list ap;
    va_start(ap, tag);
    int first = va_arg(ap, int), next = va_arg(ap, int);
    va_end(ap);
    return (h.a == 2.25f) | ((h.b == -3.5f) << 1) | ((marker == 4.125f) << 2) |
           ((before == 17 && tag == 37) << 3) | ((first == 83 && next == 101) << 4) |
           ((f0 == 1.f && f1 == 2.f && f2 == 3.f && f3 == 4.f && f4 == 5.f && f5 == 6.f && f6 == 7.f) << 5);
}
#endif
