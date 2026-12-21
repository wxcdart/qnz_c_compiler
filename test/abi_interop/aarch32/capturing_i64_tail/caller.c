typedef int (*RegPair)(int, long long, int);
typedef int (*StackPair)(int, int, int, unsigned long long, int);

typedef int (*PaddedPair)(int, int, int, int, int, unsigned long long, int);

extern int check_captures(int, long long, unsigned long long);

__attribute__((noinline)) int invoke_reg(RegPair f, long long wide)
{
    return f(42, wide, 23);
}

__attribute__((noinline)) int invoke_stack(StackPair f, unsigned long long wide)
{
    return f(42, 11, 19, wide, 23);
}

/* The fifth int occupies stack word 0. The pair must start at word 2. */
__attribute__((noinline)) int invoke_padded(PaddedPair f, unsigned long long wide)
{
    return f(42, 11, 19, 29, 37, wide, 23);
}

__attribute__((noinline)) int gcc_accept_padded(int a, int b, int c, int d, int e,
                                                 unsigned long long wide, int tail)
{
    return a == 42 && b == 11 && c == 19 && d == 29 && e == 37 &&
           wide == 0xf122334455667788ULL && tail == 23;
}

int main(void)
{
    volatile long long reg_value = -0x112233445566778LL;
    volatile unsigned long long stack_value = 0xf122334455667788ULL;
    return check_captures(17, reg_value, stack_value);
}
