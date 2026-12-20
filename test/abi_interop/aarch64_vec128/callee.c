typedef float v4 __attribute__((vector_size(16)));
typedef unsigned u4 __attribute__((vector_size(16)));

v4 addv(v4 a, v4 b) { return a + b; }
v4 vec_echo(v4 a) { return a; }
u4 vec_bits(u4 a, u4 b) { return a ^ b; }

v4 overflow(v4 a, v4 b, v4 c, v4 d, v4 e, v4 f, v4 g, v4 h,
            double pad, v4 i, long gp) {
    return a + b + c + d + e + f + g + h + i + (v4){(float)gp, (float)pad, 0, 0};
}

v4 stack_pad(double a, double b, double c, double d, double e, double f,
             double g, double h, double i, v4 v, long gp) {
    return v + (v4){(float)(a+b+c+d+e+f+g+h), (float)i, (float)gp, 0};
}
