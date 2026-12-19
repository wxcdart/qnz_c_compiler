/* Named slots, numeric controls, width modifiers, escapes and asm goto. */
#if defined(__x86_64__)
static int mixed(int a, int b) {
    unsigned long long result;
    unsigned long long wide = (unsigned)a;
    __asm__("movl %k[src], %%eax; addl %2, %%eax; movl %%eax, %k[dst]"
            : [dst] "=r"(result) : [src] "r"(wide), "r"(b) : "eax", "cc");
    return result == (unsigned)(a + b);
}

static int plain(int value) {
    int out;
    __asm__("movl %[input], %[result]" : [result] "=r"(out) : [input] "r"(value));
    return out;
}

static int branch(int n) {
    __asm__ goto("testl %[input], %[input]; jz %l[zero]"
                 : : [input] "r"(n) : "cc" : zero);
    return 0;
zero:
    return 1;
}
#endif

int main(void) {
#if defined(__x86_64__)
    if (!mixed(17, 25)) return 1;
    if (plain(8) != 8) return 2;
    if (!branch(0) || branch(42)) return 3;
#endif
    return 0;
}
