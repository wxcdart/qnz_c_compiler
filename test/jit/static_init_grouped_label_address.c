static int jump(int n) {
    static void *plain = &&one;
    static void *group = ((&&two));
    static void *cast = (void *)(&&three);
    static struct { void *p; } brace = { ((void *)&&four) };
    if (n == 1) goto *plain;
    if (n == 2) goto *group;
    if (n == 3) goto *cast;
    goto *brace.p;
one:
    return 11;
two:
    return 13;
three:
    return 17;
four:
    return 19;
}
static int another(void) {
    static void *p = (&&one);
    goto *p;
one:
    return 23;
}
int main(void) {
    return jump(1) != 11 || jump(2) != 13 || jump(3) != 17 || jump(4) != 19 || another() != 23;
}
