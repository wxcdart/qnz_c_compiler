typedef float v4 __attribute__((vector_size(16)));
typedef unsigned u4 __attribute__((vector_size(16)));

v4 addv(v4, v4);
v4 vec_echo(v4);
u4 vec_bits(u4, u4);
v4 overflow(v4, v4, v4, v4, v4, v4, v4, v4, double, v4, long);
v4 stack_pad(double, double, double, double, double, double, double, double, double, v4, long);

int main(void) {
    v4 a = {1, 2, 3, 4}, b = {10, 20, 30, 40};
    v4 c = addv(a, b);
    if (c[0] != 11 || c[1] != 22 || c[2] != 33 || c[3] != 44) return 1;
    c = vec_echo(a);
    if (c[0] != 1 || c[1] != 2 || c[2] != 3 || c[3] != 4) return 2;
    u4 x = {0xffffffffU, 9, 22, 80}, y = {3, 5, 22, 69};
    u4 t = vec_bits(x, y);
    if (t[0] != 0xfffffffcU || t[1] != 12 || t[2] != 0 || t[3] != 21) return 3;
    c = overflow(a, a, a, a, a, a, a, a, 3, b, 13);
    if (c[0] != 31 || c[1] != 39 || c[2] != 54 || c[3] != 72) return 4;
    c = stack_pad(1, 2, 3, 4, 5, 6, 7, 8, 35, b, 15);
    if (c[0] != 46 || c[1] != 55 || c[2] != 45 || c[3] != 40) return 5;
    v4 (*volatile indirect)(v4) = vec_echo;
    c = indirect(b);
    return c[0] != 10 || c[1] != 20 || c[2] != 30 || c[3] != 40;
}
