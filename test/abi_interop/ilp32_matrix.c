/* Sprint 995: Joint 1 ILP32 differential placement matrix (main TU).
 * Split-TU GCC differential zg/gz/zz/gg, AArch32 + RISC-V32, O0-O3,
 * raw + text. Rows: scalar, 64-bit pair boundary, float/double,
 * HFA 2-4 + double HFA, vector 8/16B, struct 4/8/12/16/24B (sret),
 * union 8B, _Complex float/double, variadic tail, indirect call,
 * stack-overflow tail. __int128 rows are NOT here: GCC rejects
 * __int128 on ILP32, so those use expected-value oracles in
 * test/isa_qemu (167/168), not a faked GCC differential.
 * expect: pair=8589934598 pairret=12884901893 mix=7 retf=5 retd=6
 * expect: hfa2=2,2 hfa3=3,2,1 hfa4=4,3,2,1 hfad2=2,1
 * expect: rv32_f1_arg=7,7 rv32_f1_ret=1,1 rv32_f1_exhaust=7
 * expect: rv32_named_f2=31,31 rv32_named_f2_one_free=63
 * expect: vec8=2,2 vec16=4,3,2,1 s4=2 s8=2,1 s12=3,2,1
 * expect: s16=4,3,2,1 s24=6,5,4,3,2,1 u8=8589934594
 * expect: cfloat=3,4 cdouble=3,4 variadic=8589934618
 * expect: base_named=1 base_named_int=1 base_tail=1 base_r3=1
 * expect: stack=8589934650 indirect=3
 * expect: indirect_fixed_sret=17,1,1,1,1,1 indirect_var_sret=73,1,1,1,1,1
 * expect: fixed_capture_scalar=1 fixed_capture_direct=1 fixed_capture_sret=73,1,1,1,1,1
 * expect: fixed_capture_composite=1 fixed_capture_named_pair=1 fixed_double_overflow=1
 * expect: va_aligned_record=1,1,1 va_aligned_vector=1,1,1
 * expect: va_start_named_aligned=3,3,3
 * expect: var_double_overflow=1
 * expect: float_overflow_fixed=1 float_overflow_var=1 float_overflow_cap=1
 * expect: unnamed_pair_reg=1 unnamed_pair_stack=1
 * expect: var_capture_scalar=1 var_capture_direct=1 var_capture_sret=73,1,1,1,1,1 var_capture_sret_direct=73,1,1,1,1,1
 */
int printf(const char *, ...);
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
long long mx_pair_boundary(int, int, int, long long);
long long mx_pair_ret(int, long long);
double mx_mix_fd(float, double);
float mx_ret_f(double);
double mx_ret_d(float);
struct H2 mx_hfa2(struct H2);
struct H3 mx_hfa3(struct H3);
struct H4 mx_hfa4(struct H4);
struct HD2 mx_hfad2(struct HD2);
v2f mx_vec8(v2f);
v4f mx_vec16(v4f);
struct S4 mx_s4(struct S4);
struct S8 mx_s8(struct S8);
struct S12 mx_s12(struct S12);
struct S16 mx_s16(struct S16);
struct S24 mx_s24(struct S24);
union U8 mx_u8(union U8);
float _Complex mx_cfloat(float _Complex);
double _Complex mx_cdouble(double _Complex);
long long mx_variadic(int, ...);
int mx_base_named(int, double, int, ...);
int mx_base_named_int(int, long long, int, ...);
int mx_base_tail(int, ...);
int mx_base_r3(int, int, int, ...);
long long mx_stack(int,int,int,int,int,int,int,int,int,int,long long,double);
int mx_indirect_target(int, long long);

/* Tagged aggregate-result typedefs must carry the fixed/variadic suffix.
 * The fixed call backfills s1 and then exhausts AArch32 VFP lanes. Both
 * signatures have a hidden result pointer and stack arguments. */
typedef struct S24 (*MxFixedSret)(int, float, double, float, double,
                                  double, double, double, double, double,
                                  double, float, int, int, int, int);
typedef struct S24 (*MxVarSret)(int, int, int, int, int, int, int, double, ...);
struct S24 mx_indirect_fixed_result(int, float, double, float, double, double,
                                    double, double, double, double, double, float,
                                    int, int, int, int);
struct S24 mx_indirect_var_result(int, int, int, int, int, int, int, double, ...);

__attribute__((noinline)) struct S24 mx_call_fixed_sret(MxFixedSret f)
{
    return f(11, 1.25f, 2.5, 3.75f, 4.125, 5.25, 6.5, 7.125,
             8.25, 9.5, 10.75, 11.125f, 22, 33, 44, 55);
}

__attribute__((noinline)) struct S24 mx_call_var_sret(MxVarSret f)
{
    return f(11, 22, 33, 44, 55, 66, 77, 8.125,
             0x1122334455667788LL, 9.625, 91);
}

/* Nine named doubles exhaust the RV32 fa window. With seven named ints,
 * the last double straddles a7 and the stack on entry; the trampoline's
 * hidden capture pushes both words to the stack for the private body. */
typedef int (*MxCaptureScalar)(int, int, int, int, int, int, int,
                              double, double, double, double, double,
                              double, double, double, double, float);
int mx_fixed_capture_scalar(int, int);
struct S24 mx_fixed_capture_sret(int);

__attribute__((noinline)) int mx_call_capture_scalar(MxCaptureScalar f)
{
    return f(11, 22, 33, 44, 55, 66, 77, 1.125, 2.25, 3.5, 4.125,
             5.25, 6.5, 7.125, 8.25, 9.5, 10.75f);
}

#if defined(__arm__)
struct MxComposite { double d; int i; };
typedef int (*MxCompositeCallback)(int, int, struct MxComposite, int,
                                   struct MxComposite, float, int);
int mx_capture_composite(int);

/* The first composite splits at r2/r3 on public entry. One core-word
 * capture closes the aligned core window in the private body. The middle
 * int leaves an odd stack word before the second composite in both views. */
__attribute__((noinline)) int mx_call_capture_composite(MxCompositeCallback f)
{
    return f(11, 22, (struct MxComposite){1.25, 33}, 44,
             (struct MxComposite){2.5, 55}, 3.75f, 66);
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
typedef int (*MxNamedPairCallback)(int, int, int, int, int, int, int,
                                   long long, int, long long, int);
int mx_capture_named_pair(int);

/* Public entry splits the first pair at a7. The hidden capture pushes
 * it entirely to the private stack; the middle word then leaves an
 * odd stack cursor there before the second pair. */
__attribute__((noinline)) int mx_call_capture_named_pair(MxNamedPairCallback f)
{
    return f(11, 22, 33, 44, 55, 66, 77, 0x1122334455667788LL, 88,
             -0x102030405060708LL, 99);
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
int mx_fixed_double_overflow(int, int, int, int, int, int, int,
                             double, double, double, double,
                             double, double, double, double,
                             double, int, int, double, int);
#endif

#if defined(__riscv) && __riscv_xlen == 32
int mx_unnamed_pair_reg(int, ...);
int mx_unnamed_pair_stack(int, int, int, int, int, int, int, ...);
#endif

#if defined(__riscv) && __riscv_xlen == 32
int mx_float_overflow_fixed(int, int, int, int, int, int, int,
    float, float, float, float, float, float, float, float, float, float, int);
int mx_float_overflow_var(int, int, int, int, int, int, int,
    float, float, float, float, float, float, float, float, float, float, int, ...);
typedef int (*MxFloatOverflow)(int, int, int, int, int, int, int,
    float, float, float, float, float, float, float, float, float, float, int);
int mx_float_overflow_cap(int);

__attribute__((noinline)) int mx_call_float_overflow_cap(MxFloatOverflow fn)
{
    return fn(11, 22, 33, 44, 55, 66, 77,
        1.125f, 2.25f, 3.5f, 4.125f, 5.25f, 6.5f, 7.125f, 8.25f, -9.625f, 10.375f, 88);
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
int mx_var_double_overflow(int, int, int, int, int, int, int,
                           double, double, double, double,
                           double, double, double, double,
                           double, int, int, double, int, ...);
#endif

#if defined(__arm__)
union MxAlignedRecord { long long alignment; int words[2]; };
typedef int MxAlignedVector __attribute__((vector_size(8)));
int mx_va_aligned_record(int, ...);
int mx_va_start_named_r1(int, union MxAlignedRecord, ...);
int mx_va_start_named_r3(int, int, int, union MxAlignedRecord, ...);
int mx_va_start_named_stack(int, int, int, int, int, union MxAlignedRecord, ...);
int mx_va_aligned_vec(int, ...);
#endif

typedef int (*MxVarScalar)(int, ...);
int mx_var_capture_scalar(int, int);
struct S24 mx_var_capture_sret(int, int);

__attribute__((noinline)) int mx_call_var_scalar(MxVarScalar f)
{
    return f(11, 23, 0x1122334455667788LL, 9.625, 91);
}

#if defined(__riscv) && __riscv_xlen == 32
struct MxRv32F1 { float x; };
typedef int (*MxRv32F1Arg)(int, struct MxRv32F1, float, int);
typedef struct MxRv32F1 (*MxRv32F1Ret)(int);
int mx_rv32_f1_arg(int, struct MxRv32F1, float, int);
struct MxRv32F1 mx_rv32_f1_ret(int);
int mx_rv32_f1_exhaust(float, float, float, float, float, float, float, float,
                      int, struct MxRv32F1, int);

__attribute__((noinline)) static int mx_rv32_f1_indirect_arg(MxRv32F1Arg f)
{
    MxRv32F1Arg volatile target = f;
    return target(37, (struct MxRv32F1){-6.25f}, 9.5f, 83);
}

__attribute__((noinline)) static int mx_rv32_f1_indirect_ret(MxRv32F1Ret f)
{
    MxRv32F1Ret volatile target = f;
    struct MxRv32F1 got = target(39);
    return got.x == 5.875f;
}
#endif

#if defined(__riscv) && __riscv_xlen == 32
int mx_rv32_named_f2(int, struct H2, float, int, ...);
int mx_rv32_named_f2_one_free(float, float, float, float, float, float,
                               float, int, struct H2, float, int, ...);
static int (*volatile mx_named_f2_indirect)(int, struct H2, float, int, ...) = mx_rv32_named_f2;
#endif

int main(void) {
    long long pair = mx_pair_boundary(1, 2, 3, 0x200000000LL);
    long long pairret = mx_pair_ret(5, 0x100000000LL);
    printf("pair=%lld pairret=%lld mix=%d retf=%d retd=%d\n", pair, pairret,
           (int)mx_mix_fd(2.0f, 5.0), (int)mx_ret_f(2.5),
           (int)mx_ret_d(2.0f));
    struct H2 h2 = mx_hfa2((struct H2){1, 2});
    struct H3 h3 = mx_hfa3((struct H3){1, 2, 3});
    struct H4 h4 = mx_hfa4((struct H4){1, 2, 3, 4});
    struct HD2 hd = mx_hfad2((struct HD2){1, 2});
    printf("hfa2=%d,%d hfa3=%d,%d,%d hfa4=%d,%d,%d,%d hfad2=%d,%d\n",
           (int)h2.a, (int)h2.b, (int)h3.a, (int)h3.b, (int)h3.c,
           (int)h4.a, (int)h4.b, (int)h4.c, (int)h4.d,
           (int)hd.a, (int)hd.b);
    /* Separate the two ABI edges: record argument with scalar result,
     * then record result with scalar input. AArch32 is a control. */
    int f1_arg = 7, f1_iarg = 7, f1_ret = 1, f1_iret = 1, f1_exhaust = 7;
#if defined(__riscv) && __riscv_xlen == 32
    struct MxRv32F1 value = {-6.25f};
    f1_arg = mx_rv32_f1_arg(37, value, 9.5f, 83);
    f1_iarg = mx_rv32_f1_indirect_arg(mx_rv32_f1_arg);
    struct MxRv32F1 returned = mx_rv32_f1_ret(27);
    f1_ret = returned.x == -13.75f;
    f1_iret = mx_rv32_f1_indirect_ret(mx_rv32_f1_ret);
    f1_exhaust = mx_rv32_f1_exhaust(1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f,
                                    37, value, 83);
#endif
    printf("rv32_f1_arg=%d,%d rv32_f1_ret=%d,%d rv32_f1_exhaust=%d\n",
           f1_arg, f1_iarg, f1_ret, f1_iret, f1_exhaust);
    v2f v8 = mx_vec8((v2f){1, 2});
    v4f v16 = mx_vec16((v4f){1, 2, 3, 4});
    struct S4 s4 = mx_s4((struct S4){1});
    struct S8 s8 = mx_s8((struct S8){1, 2});
    struct S12 s12 = mx_s12((struct S12){1, 2, 3});
    struct S16 s16 = mx_s16((struct S16){1, 2, 3, 4});
    struct S24 s24 = mx_s24((struct S24){1, 2, 3, 4, 5, 6});
    printf("vec8=%d,%d vec16=%d,%d,%d,%d s4=%d s8=%d,%d s12=%d,%d,%d\n",
           (int)v8[0], (int)v8[1], (int)v16[0], (int)v16[1], (int)v16[2],
           (int)v16[3], s4.a, s8.a, s8.b, s12.a, s12.b, s12.c);
    union U8 u; u.ll = 0x100000001LL;
    union U8 uo = mx_u8(u);
    float _Complex cf = mx_cfloat(1.0f + 2.0fi);
    double _Complex cd = mx_cdouble(1.0 + 2.0i);
    printf("s16=%d,%d,%d,%d s24=%d,%d,%d,%d,%d,%d u8=%lld\n",
           s16.a, s16.b, s16.c, s16.d, s24.a, s24.b, s24.c, s24.d,
           s24.e, s24.f, uo.ll);
    printf("cfloat=%d,%d cdouble=%d,%d variadic=%lld\n",
           (int)__real__ cf, (int)__imag__ cf,
           (int)__real__ cd, (int)__imag__ cd,
           mx_variadic(4, 10, 0x200000000LL, 5.0, 7));
    printf("base_named=%d base_named_int=%d base_tail=%d base_r3=%d\n",
           mx_base_named(11, 2.25, 17, 0x1234567802030405ULL, 89),
           mx_base_named_int(31, -0x102030405LL, 49, 8.125, 71),
           mx_base_tail(23, 3.75, -5, -0x102030405LL, 55),
           mx_base_r3(3, 7, 11, 6.5, 73));
    int (*fp)(int, long long) = mx_indirect_target;
    printf("stack=%lld indirect=%d\n",
           mx_stack(1,2,3,4,5,6,7,8,9,10, 0x200000000LL, 3.0),
           fp(1, 0x200000000LL));
    struct S24 fixed = mx_call_fixed_sret(mx_indirect_fixed_result);
    struct S24 var = mx_call_var_sret(mx_indirect_var_result);
    printf("indirect_fixed_sret=%d,%d,%d,%d,%d,%d indirect_var_sret=%d,%d,%d,%d,%d,%d\n",
           fixed.a, fixed.b, fixed.c, fixed.d, fixed.e, fixed.f,
           var.a, var.b, var.c, var.d, var.e, var.f);
    int cap_scalar = mx_fixed_capture_scalar(73, 0);
    int cap_direct = mx_fixed_capture_scalar(73, 1);
    struct S24 cap_sret = mx_fixed_capture_sret(73);
    printf("fixed_capture_scalar=%d fixed_capture_direct=%d fixed_capture_sret=%d,%d,%d,%d,%d,%d\n",
           cap_scalar, cap_direct, cap_sret.a, cap_sret.b, cap_sret.c,
           cap_sret.d, cap_sret.e, cap_sret.f);
    /* The row applies only to AArch32; RV32 has a different record ABI. */
    int cap_composite = 1;
#if defined(__arm__)
    cap_composite = mx_capture_composite(73);
#endif
    printf("fixed_capture_composite=%d\n", cap_composite);
    /* This row tests the RV32 named-pair boundary, not AArch32's. */
    int cap_pair = 1;
#if defined(__riscv) && __riscv_xlen == 32
    cap_pair = mx_capture_named_pair(73);
#endif
    printf("fixed_capture_named_pair=%d\n", cap_pair);
    /* This row tests the RV32 fa0-fa7 boundary, not AArch32's. */
    int double_overflow = 1;
#if defined(__riscv) && __riscv_xlen == 32
    double_overflow = mx_fixed_double_overflow(11, 22, 33, 44, 55, 66, 77,
                                               1.125, 2.25, 3.5, 4.125,
                                               5.25, 6.5, 7.125, 8.25,
                                               -9.625, 88, 99, 10.375, 111);
#endif
    printf("fixed_double_overflow=%d\n", double_overflow);
    int h2_direct = 31, h2_indirect = 31, h2_one_free = 63;
#if defined(__riscv) && __riscv_xlen == 32
    struct H2 h2_named = {2.25f, -3.5f};
    h2_direct = mx_rv32_named_f2(17, h2_named, 4.125f, 37, 83, 101);
    h2_indirect = mx_named_f2_indirect(17, h2_named, 4.125f, 37, 83, 101);
    h2_one_free = mx_rv32_named_f2_one_free(1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f,
                                         17, h2_named, 4.125f, 37, 83, 101);
#endif
    printf("rv32_named_f2=%d,%d rv32_named_f2_one_free=%d\n", h2_direct, h2_indirect, h2_one_free);
    /* The register-exhaustion cases below use RV32's eight GP slots. */
    int unnamed_pair_reg = 1, unnamed_pair_stack = 1;
#if defined(__riscv) && __riscv_xlen == 32
    unnamed_pair_reg = mx_unnamed_pair_reg(11, 0x1122334455667788LL, 22,
                                            0x1.23456789abcdep+3, 33);
    unnamed_pair_stack = mx_unnamed_pair_stack(11, 22, 33, 44, 55, 66, 77,
                                                -0x1.987654321abcdp+3, 88,
                                                -0x102030405060708LL, 99);
#endif
    printf("unnamed_pair_reg=%d unnamed_pair_stack=%d\n", unnamed_pair_reg, unnamed_pair_stack);
    int float_fixed = 1, float_var = 1, float_cap = 1;
#if defined(__riscv) && __riscv_xlen == 32
    float_fixed = mx_float_overflow_fixed(11, 22, 33, 44, 55, 66, 77,
        1.125f, 2.25f, 3.5f, 4.125f, 5.25f, 6.5f, 7.125f, 8.25f, -9.625f, 10.375f, 88);
    float_var = mx_float_overflow_var(11, 22, 33, 44, 55, 66, 77,
        1.125f, 2.25f, 3.5f, 4.125f, 5.25f, 6.5f, 7.125f, 8.25f, -9.625f, 10.375f, 88, -11.75, 99);
    float_cap = mx_float_overflow_cap(73);
#endif
    printf("float_overflow_fixed=%d float_overflow_var=%d float_overflow_cap=%d\n",
           float_fixed, float_var, float_cap);
    int var_double_overflow = 1;
#if defined(__riscv) && __riscv_xlen == 32
    var_double_overflow = mx_var_double_overflow(11, 22, 33, 44, 55, 66, 77,
        1.125, 2.25, 3.5, 4.125, 5.25, 6.5, 7.125, 8.25,
        -0x1.23456789abcdep+3, 88, 99, 0x1.987654321abcdp+3, 111,
        122, -0x1.13579bdf02468p+4, 133);
#endif
    printf("var_double_overflow=%d\n", var_double_overflow);
    int record[3] = {1, 1, 1}, vec[3] = {1, 1, 1};
#if defined(__arm__)
    union MxAlignedRecord aligned;
    aligned.words[0] = 17;
    aligned.words[1] = -291;
    MxAlignedVector aligned_vec = {23, -557};
    record[0] = mx_va_aligned_record(0, aligned, 63);
    record[1] = mx_va_aligned_record(2, 1, 2, aligned, 63);
    record[2] = mx_va_aligned_record(4, 1, 2, 3, 4, aligned, 63);
    vec[0] = mx_va_aligned_vec(0, aligned_vec, 91);
    vec[1] = mx_va_aligned_vec(2, 1, 2, aligned_vec, 91);
    vec[2] = mx_va_aligned_vec(4, 1, 2, 3, 4, aligned_vec, 91);
#endif
    printf("va_aligned_record=%d,%d,%d va_aligned_vector=%d,%d,%d\n",
           record[0], record[1], record[2], vec[0], vec[1], vec[2]);
    /* 1047: isolate the named record payload (bit 0) and the first
     * unnamed int (bit 1) at three distinct AArch32 cursor boundaries. */
    int named[3] = {3, 3, 3};
#if defined(__arm__)
    named[0] = mx_va_start_named_r1(7, aligned, 83);
    named[1] = mx_va_start_named_r3(7, 11, 13, aligned, 83);
    named[2] = mx_va_start_named_stack(7, 11, 13, 17, 19, aligned, 83);
#endif
    printf("va_start_named_aligned=%d,%d,%d\n", named[0], named[1], named[2]);
    int vc = mx_var_capture_scalar(73, 0);
    int vd = mx_var_capture_scalar(73, 1);
    struct S24 vs = mx_var_capture_sret(73, 0);
    struct S24 vsd = mx_var_capture_sret(73, 1);
    printf("var_capture_scalar=%d var_capture_direct=%d var_capture_sret=%d,%d,%d,%d,%d,%d "
           "var_capture_sret_direct=%d,%d,%d,%d,%d,%d\n", vc, vd,
           vs.a, vs.b, vs.c, vs.d, vs.e, vs.f, vsd.a, vsd.b, vsd.c, vsd.d, vsd.e, vsd.f);
    return 0;
}
