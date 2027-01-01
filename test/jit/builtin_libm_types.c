/* Sprint 1544: math __builtin_ calls with no <math.h> in scope. Names missing
 * from the hand-kept lists were typed `int` (wrong values) and stayed
 * `__builtin_*` symbols in -S output; integer arguments were not converted.
 * Each row runs in its own function so no value is constant-folded away. */
#include <stdio.h>

static int failures;

static void check(int row, double got, double want) {
    double d = got - want, m = want < 0 ? -want : want;
    if (d < 0) d = -d;
    if (d > (m > 1 ? m : 1) * 1e-6) { printf("FAIL row %d: %.9g != %.9g\n", row, got, want); failures++; }
}

static void r0(void) { volatile double v = __builtin_acos((double)0.5); check(0, (double)v, 1.04719755); }
static void r1(void) { volatile float v = __builtin_acosf((float)0.5); check(1, (double)v, 1.04719758); }
static void r2(void) { volatile long double v = __builtin_acosl((long double)0.5); check(2, (double)v, 1.04719755); }
static void r3(void) { volatile double v = __builtin_asin((double)0.5); check(3, (double)v, 0.523598776); }
static void r4(void) { volatile float v = __builtin_asinf((float)0.5); check(4, (double)v, 0.52359879); }
static void r5(void) { volatile long double v = __builtin_asinl((long double)0.5); check(5, (double)v, 0.523598776); }
static void r6(void) { volatile double v = __builtin_atan((double)2.5); check(6, (double)v, 1.19028995); }
static void r7(void) { volatile float v = __builtin_atanf((float)2.5); check(7, (double)v, 1.19028997); }
static void r8(void) { volatile long double v = __builtin_atanl((long double)2.5); check(8, (double)v, 1.19028995); }
static void r9(void) { volatile double v = __builtin_cos((double)2.5); check(9, (double)v, -0.801143616); }
static void r10(void) { volatile float v = __builtin_cosf((float)2.5); check(10, (double)v, -0.801143587); }
static void r11(void) { volatile long double v = __builtin_cosl((long double)2.5); check(11, (double)v, -0.801143616); }
static void r12(void) { volatile double v = __builtin_sin((double)2.5); check(12, (double)v, 0.598472144); }
static void r13(void) { volatile float v = __builtin_sinf((float)2.5); check(13, (double)v, 0.598472118); }
static void r14(void) { volatile long double v = __builtin_sinl((long double)2.5); check(14, (double)v, 0.598472144); }
static void r15(void) { volatile double v = __builtin_tan((double)2.5); check(15, (double)v, -0.747022297); }
static void r16(void) { volatile float v = __builtin_tanf((float)2.5); check(16, (double)v, -0.747022271); }
static void r17(void) { volatile long double v = __builtin_tanl((long double)2.5); check(17, (double)v, -0.747022297); }
static void r18(void) { volatile double v = __builtin_acosh((double)2.5); check(18, (double)v, 1.56679924); }
static void r19(void) { volatile float v = __builtin_acoshf((float)2.5); check(19, (double)v, 1.56679928); }
static void r20(void) { volatile long double v = __builtin_acoshl((long double)2.5); check(20, (double)v, 1.56679924); }
static void r21(void) { volatile double v = __builtin_asinh((double)2.5); check(21, (double)v, 1.64723115); }
static void r22(void) { volatile float v = __builtin_asinhf((float)2.5); check(22, (double)v, 1.6472311); }
static void r23(void) { volatile long double v = __builtin_asinhl((long double)2.5); check(23, (double)v, 1.64723115); }
static void r24(void) { volatile double v = __builtin_atanh((double)0.5); check(24, (double)v, 0.549306144); }
static void r25(void) { volatile float v = __builtin_atanhf((float)0.5); check(25, (double)v, 0.549306154); }
static void r26(void) { volatile long double v = __builtin_atanhl((long double)0.5); check(26, (double)v, 0.549306144); }
static void r27(void) { volatile double v = __builtin_cosh((double)2.5); check(27, (double)v, 6.13228948); }
static void r28(void) { volatile float v = __builtin_coshf((float)2.5); check(28, (double)v, 6.13228941); }
static void r29(void) { volatile long double v = __builtin_coshl((long double)2.5); check(29, (double)v, 6.13228948); }
static void r30(void) { volatile double v = __builtin_sinh((double)2.5); check(30, (double)v, 6.05020448); }
static void r31(void) { volatile float v = __builtin_sinhf((float)2.5); check(31, (double)v, 6.05020428); }
static void r32(void) { volatile long double v = __builtin_sinhl((long double)2.5); check(32, (double)v, 6.05020448); }
static void r33(void) { volatile double v = __builtin_tanh((double)2.5); check(33, (double)v, 0.986614298); }
static void r34(void) { volatile float v = __builtin_tanhf((float)2.5); check(34, (double)v, 0.986614287); }
static void r35(void) { volatile long double v = __builtin_tanhl((long double)2.5); check(35, (double)v, 0.986614298); }
static void r36(void) { volatile double v = __builtin_exp((double)2.5); check(36, (double)v, 12.182494); }
static void r37(void) { volatile float v = __builtin_expf((float)2.5); check(37, (double)v, 12.1824942); }
static void r38(void) { volatile long double v = __builtin_expl((long double)2.5); check(38, (double)v, 12.182494); }
static void r39(void) { volatile double v = __builtin_exp2((double)2.5); check(39, (double)v, 5.65685425); }
static void r40(void) { volatile float v = __builtin_exp2f((float)2.5); check(40, (double)v, 5.65685415); }
static void r41(void) { volatile long double v = __builtin_exp2l((long double)2.5); check(41, (double)v, 5.65685425); }
static void r42(void) { volatile double v = __builtin_expm1((double)2.5); check(42, (double)v, 11.182494); }
static void r43(void) { volatile float v = __builtin_expm1f((float)2.5); check(43, (double)v, 11.1824942); }
static void r44(void) { volatile long double v = __builtin_expm1l((long double)2.5); check(44, (double)v, 11.182494); }
static void r45(void) { volatile double v = __builtin_log((double)2.5); check(45, (double)v, 0.916290732); }
static void r46(void) { volatile float v = __builtin_logf((float)2.5); check(46, (double)v, 0.91629076); }
static void r47(void) { volatile long double v = __builtin_logl((long double)2.5); check(47, (double)v, 0.916290732); }
static void r48(void) { volatile double v = __builtin_log10((double)2.5); check(48, (double)v, 0.397940009); }
static void r49(void) { volatile float v = __builtin_log10f((float)2.5); check(49, (double)v, 0.39794001); }
static void r50(void) { volatile long double v = __builtin_log10l((long double)2.5); check(50, (double)v, 0.397940009); }
static void r51(void) { volatile double v = __builtin_log1p((double)2.5); check(51, (double)v, 1.25276297); }
static void r52(void) { volatile float v = __builtin_log1pf((float)2.5); check(52, (double)v, 1.25276291); }
static void r53(void) { volatile long double v = __builtin_log1pl((long double)2.5); check(53, (double)v, 1.25276297); }
static void r54(void) { volatile double v = __builtin_log2((double)2.5); check(54, (double)v, 1.32192809); }
static void r55(void) { volatile float v = __builtin_log2f((float)2.5); check(55, (double)v, 1.32192814); }
static void r56(void) { volatile long double v = __builtin_log2l((long double)2.5); check(56, (double)v, 1.32192809); }
static void r57(void) { volatile double v = __builtin_logb((double)2.5); check(57, (double)v, 1); }
static void r58(void) { volatile float v = __builtin_logbf((float)2.5); check(58, (double)v, 1); }
static void r59(void) { volatile long double v = __builtin_logbl((long double)2.5); check(59, (double)v, 1); }
static void r60(void) { volatile double v = __builtin_cbrt((double)2.5); check(60, (double)v, 1.35720881); }
static void r61(void) { volatile float v = __builtin_cbrtf((float)2.5); check(61, (double)v, 1.35720885); }
static void r62(void) { volatile long double v = __builtin_cbrtl((long double)2.5); check(62, (double)v, 1.35720881); }
static void r63(void) { volatile double v = __builtin_fabs((double)2.5); check(63, (double)v, 2.5); }
static void r64(void) { volatile float v = __builtin_fabsf((float)2.5); check(64, (double)v, 2.5); }
static void r65(void) { volatile long double v = __builtin_fabsl((long double)2.5); check(65, (double)v, 2.5); }
static void r66(void) { volatile double v = __builtin_sqrt((double)2.5); check(66, (double)v, 1.58113883); }
static void r67(void) { volatile float v = __builtin_sqrtf((float)2.5); check(67, (double)v, 1.58113885); }
static void r68(void) { volatile long double v = __builtin_sqrtl((long double)2.5); check(68, (double)v, 1.58113883); }
static void r69(void) { volatile double v = __builtin_erf((double)2.5); check(69, (double)v, 0.999593048); }
static void r70(void) { volatile float v = __builtin_erff((float)2.5); check(70, (double)v, 0.999593019); }
static void r71(void) { volatile long double v = __builtin_erfl((long double)2.5); check(71, (double)v, 0.999593048); }
static void r72(void) { volatile double v = __builtin_erfc((double)2.5); check(72, (double)v, 0.000406952017); }
static void r73(void) { volatile float v = __builtin_erfcf((float)2.5); check(73, (double)v, 0.000406952022); }
static void r74(void) { volatile long double v = __builtin_erfcl((long double)2.5); check(74, (double)v, 0.000406952017); }
static void r75(void) { volatile double v = __builtin_lgamma((double)2.5); check(75, (double)v, 0.28468287); }
static void r76(void) { volatile float v = __builtin_lgammaf((float)2.5); check(76, (double)v, 0.28468287); }
static void r77(void) { volatile long double v = __builtin_lgammal((long double)2.5); check(77, (double)v, 0.28468287); }
static void r78(void) { volatile double v = __builtin_tgamma((double)2.5); check(78, (double)v, 1.32934039); }
static void r79(void) { volatile float v = __builtin_tgammaf((float)2.5); check(79, (double)v, 1.32934034); }
static void r80(void) { volatile long double v = __builtin_tgammal((long double)2.5); check(80, (double)v, 1.32934039); }
static void r81(void) { volatile double v = __builtin_ceil((double)2.5); check(81, (double)v, 3); }
static void r82(void) { volatile float v = __builtin_ceilf((float)2.5); check(82, (double)v, 3); }
static void r83(void) { volatile long double v = __builtin_ceill((long double)2.5); check(83, (double)v, 3); }
static void r84(void) { volatile double v = __builtin_floor((double)2.5); check(84, (double)v, 2); }
static void r85(void) { volatile float v = __builtin_floorf((float)2.5); check(85, (double)v, 2); }
static void r86(void) { volatile long double v = __builtin_floorl((long double)2.5); check(86, (double)v, 2); }
static void r87(void) { volatile double v = __builtin_nearbyint((double)2.5); check(87, (double)v, 2); }
static void r88(void) { volatile float v = __builtin_nearbyintf((float)2.5); check(88, (double)v, 2); }
static void r89(void) { volatile long double v = __builtin_nearbyintl((long double)2.5); check(89, (double)v, 2); }
static void r90(void) { volatile double v = __builtin_rint((double)2.5); check(90, (double)v, 2); }
static void r91(void) { volatile float v = __builtin_rintf((float)2.5); check(91, (double)v, 2); }
static void r92(void) { volatile long double v = __builtin_rintl((long double)2.5); check(92, (double)v, 2); }
static void r93(void) { volatile double v = __builtin_round((double)2.5); check(93, (double)v, 3); }
static void r94(void) { volatile float v = __builtin_roundf((float)2.5); check(94, (double)v, 3); }
static void r95(void) { volatile long double v = __builtin_roundl((long double)2.5); check(95, (double)v, 3); }
static void r96(void) { volatile double v = __builtin_trunc((double)2.5); check(96, (double)v, 2); }
static void r97(void) { volatile float v = __builtin_truncf((float)2.5); check(97, (double)v, 2); }
static void r98(void) { volatile long double v = __builtin_truncl((long double)2.5); check(98, (double)v, 2); }
static void r99(void) { volatile double v = __builtin_atan2((double)2.5,(double)3); check(99, (double)v, 0.694738276); }
static void r100(void) { volatile float v = __builtin_atan2f((float)2.5,(float)3); check(100, (double)v, 0.694738269); }
static void r101(void) { volatile long double v = __builtin_atan2l((long double)2.5,(long double)3); check(101, (double)v, 0.694738276); }
static void r102(void) { volatile double v = __builtin_hypot((double)2.5,(double)3); check(102, (double)v, 3.90512484); }
static void r103(void) { volatile float v = __builtin_hypotf((float)2.5,(float)3); check(103, (double)v, 3.9051249); }
static void r104(void) { volatile long double v = __builtin_hypotl((long double)2.5,(long double)3); check(104, (double)v, 3.90512484); }
static void r105(void) { volatile double v = __builtin_pow((double)2.5,(double)3); check(105, (double)v, 15.625); }
static void r106(void) { volatile float v = __builtin_powf((float)2.5,(float)3); check(106, (double)v, 15.625); }
static void r107(void) { volatile long double v = __builtin_powl((long double)2.5,(long double)3); check(107, (double)v, 15.625); }
static void r108(void) { volatile double v = __builtin_fmod((double)2.5,(double)3); check(108, (double)v, 2.5); }
static void r109(void) { volatile float v = __builtin_fmodf((float)2.5,(float)3); check(109, (double)v, 2.5); }
static void r110(void) { volatile long double v = __builtin_fmodl((long double)2.5,(long double)3); check(110, (double)v, 2.5); }
static void r111(void) { volatile double v = __builtin_remainder((double)2.5,(double)3); check(111, (double)v, -0.5); }
static void r112(void) { volatile float v = __builtin_remainderf((float)2.5,(float)3); check(112, (double)v, -0.5); }
static void r113(void) { volatile long double v = __builtin_remainderl((long double)2.5,(long double)3); check(113, (double)v, -0.5); }
static void r114(void) { volatile double v = __builtin_copysign((double)2.5,(double)3); check(114, (double)v, 2.5); }
static void r115(void) { volatile float v = __builtin_copysignf((float)2.5,(float)3); check(115, (double)v, 2.5); }
static void r116(void) { volatile long double v = __builtin_copysignl((long double)2.5,(long double)3); check(116, (double)v, 2.5); }
static void r117(void) { volatile double v = __builtin_nextafter((double)2.5,(double)3); check(117, (double)v, 2.5); }
static void r118(void) { volatile float v = __builtin_nextafterf((float)2.5,(float)3); check(118, (double)v, 2.50000024); }
static void r119(void) { volatile long double v = __builtin_nextafterl((long double)2.5,(long double)3); check(119, (double)v, 2.5); }
static void r120(void) { volatile double v = __builtin_fdim((double)2.5,(double)3); check(120, (double)v, 0); }
static void r121(void) { volatile float v = __builtin_fdimf((float)2.5,(float)3); check(121, (double)v, 0); }
static void r122(void) { volatile long double v = __builtin_fdiml((long double)2.5,(long double)3); check(122, (double)v, 0); }
static void r123(void) { volatile double v = __builtin_fmax((double)2.5,(double)3); check(123, (double)v, 3); }
static void r124(void) { volatile float v = __builtin_fmaxf((float)2.5,(float)3); check(124, (double)v, 3); }
static void r125(void) { volatile long double v = __builtin_fmaxl((long double)2.5,(long double)3); check(125, (double)v, 3); }
static void r126(void) { volatile double v = __builtin_fmin((double)2.5,(double)3); check(126, (double)v, 2.5); }
static void r127(void) { volatile float v = __builtin_fminf((float)2.5,(float)3); check(127, (double)v, 2.5); }
static void r128(void) { volatile long double v = __builtin_fminl((long double)2.5,(long double)3); check(128, (double)v, 2.5); }
static void r129(void) { volatile double v = __builtin_fma((double)2.5,(double)3,(double)4); check(129, (double)v, 11.5); }
static void r130(void) { volatile double v = __builtin_ldexp((double)2.5,3); check(130, (double)v, 20); }
static void r131(void) { volatile double v = __builtin_scalbn((double)2.5,3); check(131, (double)v, 20); }
static void r132(void) { volatile double v = __builtin_scalbln((double)2.5,3L); check(132, (double)v, 20); }
static void r133(void) { volatile double v = __builtin_nexttoward((double)2.5,3.0L); check(133, (double)v, 2.5); }
static void r134(void) { volatile int v = __builtin_ilogb((double)40); check(134, (double)v, 5); }
static void r135(void) { volatile long v = __builtin_lround((double)-2.5); check(135, (double)v, -3); }
static void r136(void) { volatile long v = __builtin_lrint((double)7.25); check(136, (double)v, 7); }
static void r137(void) { volatile long long v = __builtin_llround((double)5e9); check(137, (double)v, 5e+09); }
static void r138(void) { volatile long long v = __builtin_llrint((double)5e9); check(138, (double)v, 5e+09); }
static void r139(void) { volatile float v = __builtin_fmaf((float)2.5,(float)3,(float)4); check(139, (double)v, 11.5); }
static void r140(void) { volatile float v = __builtin_ldexpf((float)2.5,3); check(140, (double)v, 20); }
static void r141(void) { volatile float v = __builtin_scalbnf((float)2.5,3); check(141, (double)v, 20); }
static void r142(void) { volatile float v = __builtin_scalblnf((float)2.5,3L); check(142, (double)v, 20); }
static void r143(void) { volatile float v = __builtin_nexttowardf((float)2.5,3.0L); check(143, (double)v, 2.50000024); }
static void r144(void) { volatile int v = __builtin_ilogbf((float)40); check(144, (double)v, 5); }
static void r145(void) { volatile long v = __builtin_lroundf((float)-2.5); check(145, (double)v, -3); }
static void r146(void) { volatile long v = __builtin_lrintf((float)7.25); check(146, (double)v, 7); }
static void r147(void) { volatile long long v = __builtin_llroundf((float)5e9); check(147, (double)v, 5e+09); }
static void r148(void) { volatile long long v = __builtin_llrintf((float)5e9); check(148, (double)v, 5e+09); }
static void r149(void) { volatile long double v = __builtin_fmal((long double)2.5,(long double)3,(long double)4); check(149, (double)v, 11.5); }
static void r150(void) { volatile long double v = __builtin_ldexpl((long double)2.5,3); check(150, (double)v, 20); }
static void r151(void) { volatile long double v = __builtin_scalbnl((long double)2.5,3); check(151, (double)v, 20); }
static void r152(void) { volatile long double v = __builtin_scalblnl((long double)2.5,3L); check(152, (double)v, 20); }
static void r153(void) { volatile long double v = __builtin_nexttowardl((long double)2.5,3.0L); check(153, (double)v, 2.5); }
static void r154(void) { volatile int v = __builtin_ilogbl((long double)40); check(154, (double)v, 5); }
static void r155(void) { volatile long v = __builtin_lroundl((long double)-2.5); check(155, (double)v, -3); }
static void r156(void) { volatile long v = __builtin_lrintl((long double)7.25); check(156, (double)v, 7); }
static void r157(void) { volatile long long v = __builtin_llroundl((long double)5e9); check(157, (double)v, 5e+09); }
static void r158(void) { volatile long long v = __builtin_llrintl((long double)5e9); check(158, (double)v, 5e+09); }
static void r159(void) { volatile double v = __builtin_sin(1); check(159, (double)v, 0.841470985); }
static void r160(void) { volatile float v = __builtin_fmaf(2,3,4); check(160, (double)v, 10); }
static void r161(void) { volatile double v = __builtin_fma(2,3,4); check(161, (double)v, 10); }
static void r162(void) { volatile double v = __builtin_pow(2,10); check(162, (double)v, 1024); }
static void r163(void) { volatile long v = __builtin_lround(3); check(163, (double)v, 3); }
static void r164(void) { volatile double v = __builtin_ldexp(3,2); check(164, (double)v, 12); }

static void sign_rows(void) {
    volatile double pos = __builtin_inf(), neg = -__builtin_inf(), nan = __builtin_nan("");
    volatile double zero = 0, big = 1e308;
    volatile float fneg = -__builtin_inff();
    check(-1, __builtin_isinf_sign(pos), 1);
    check(-2, __builtin_isinf_sign(neg), -1);
    check(-3, __builtin_isinf_sign(nan), 0);
    check(-4, __builtin_isinf_sign(zero), 0);
    check(-5, __builtin_isinf_sign(big), 0);
    check(-6, __builtin_isinf_sign(fneg), -1);
}

static void pointer_rows(void) {
    int e = 0, q = 0;
    double ip = 0;
    volatile double m = __builtin_frexp(40, &e);
    check(-7, m, 0.625);
    check(-8, e, 6);
    m = __builtin_modf(2.25, &ip);
    check(-9, m, 0.25);
    check(-10, ip, 2);
    m = __builtin_remquo(10, 3, &q);
    check(-11, m, 1);
    check(-12, q & 7, 3);
}

int main(void) {
    r0();
    r1();
    r2();
    r3();
    r4();
    r5();
    r6();
    r7();
    r8();
    r9();
    r10();
    r11();
    r12();
    r13();
    r14();
    r15();
    r16();
    r17();
    r18();
    r19();
    r20();
    r21();
    r22();
    r23();
    r24();
    r25();
    r26();
    r27();
    r28();
    r29();
    r30();
    r31();
    r32();
    r33();
    r34();
    r35();
    r36();
    r37();
    r38();
    r39();
    r40();
    r41();
    r42();
    r43();
    r44();
    r45();
    r46();
    r47();
    r48();
    r49();
    r50();
    r51();
    r52();
    r53();
    r54();
    r55();
    r56();
    r57();
    r58();
    r59();
    r60();
    r61();
    r62();
    r63();
    r64();
    r65();
    r66();
    r67();
    r68();
    r69();
    r70();
    r71();
    r72();
    r73();
    r74();
    r75();
    r76();
    r77();
    r78();
    r79();
    r80();
    r81();
    r82();
    r83();
    r84();
    r85();
    r86();
    r87();
    r88();
    r89();
    r90();
    r91();
    r92();
    r93();
    r94();
    r95();
    r96();
    r97();
    r98();
    r99();
    r100();
    r101();
    r102();
    r103();
    r104();
    r105();
    r106();
    r107();
    r108();
    r109();
    r110();
    r111();
    r112();
    r113();
    r114();
    r115();
    r116();
    r117();
    r118();
    r119();
    r120();
    r121();
    r122();
    r123();
    r124();
    r125();
    r126();
    r127();
    r128();
    r129();
    r130();
    r131();
    r132();
    r133();
    r134();
    r135();
    r136();
    r137();
    r138();
    r139();
    r140();
    r141();
    r142();
    r143();
    r144();
    r145();
    r146();
    r147();
    r148();
    r149();
    r150();
    r151();
    r152();
    r153();
    r154();
    r155();
    r156();
    r157();
    r158();
    r159();
    r160();
    r161();
    r162();
    r163();
    r164();
    sign_rows();
    pointer_rows();
    if (failures) return 1;
    printf("ok\n");
    return 0;
}
