typedef int (*RegPair)(int, long long, int);
typedef int (*StackPair)(int, int, int, unsigned long long, int);

typedef int (*PaddedPair)(int, int, int, int, int, unsigned long long, int);

extern int invoke_padded(PaddedPair, unsigned long long);
extern int gcc_accept_padded(int, int, int, int, int, unsigned long long, int);
extern int invoke_reg(RegPair, long long);
extern int invoke_stack(StackPair, unsigned long long);

static int plain_reg(int head, long long wide, int tail)
{
    return head == 42 && wide == -0x112233445566778LL && tail == 23;
}

static int plain_stack(int head, int b, int c, unsigned long long wide, int tail)
{
    return head == 42 && b == 11 && c == 19 &&
           wide == 0xf122334455667788ULL && tail == 23;
}

static int plain_padded(int a, int b, int c, int d, int e, unsigned long long wide, int tail)
{
    return a == 42 && b == 11 && c == 19 && d == 29 && e == 37 &&
           wide == 0xf122334455667788ULL && tail == 23;
}

__attribute__((noinline)) int check_captures(int guard, long long reg_value,
                                            unsigned long long stack_value)
{
    int reg_capture(int head, long long wide, int tail)
    {
        return guard == 17 && plain_reg(head, wide, tail);
    }
    int stack_capture(int head, int b, int c, unsigned long long wide, int tail)
    {
        return guard == 17 && plain_stack(head, b, c, wide, tail);
    }
    int padded_capture(int a, int b, int c, int d, int e, unsigned long long wide, int tail)
    {
        return guard == 17 && plain_padded(a, b, c, d, e, wide, tail);
    }
    if (!invoke_reg(plain_reg, reg_value)) return 1;
    if (!invoke_stack(plain_stack, stack_value)) return 2;
    if (!invoke_reg(reg_capture, reg_value)) return 3;
    if (!invoke_stack(stack_capture, stack_value)) return 4;
    if (!invoke_padded(plain_padded, stack_value)) return 5;
    if (!invoke_padded(padded_capture, stack_value)) return 6;
    if (!gcc_accept_padded(42, 11, 19, 29, 37, stack_value, 23)) return 7;
    return 0;
}
