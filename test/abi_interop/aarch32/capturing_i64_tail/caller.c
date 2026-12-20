typedef int (*RegPair)(int, long long, int);
typedef int (*StackPair)(int, int, int, unsigned long long, int);

extern int check_captures(int, long long, unsigned long long);

__attribute__((noinline)) int invoke_reg(RegPair f, long long wide)
{
    return f(42, wide, 23);
}

__attribute__((noinline)) int invoke_stack(StackPair f, unsigned long long wide)
{
    return f(42, 11, 19, wide, 23);
}

int main(void)
{
    volatile long long reg_value = -0x112233445566778LL;
    volatile unsigned long long stack_value = 0xf122334455667788ULL;
    return check_captures(17, reg_value, stack_value);
}
