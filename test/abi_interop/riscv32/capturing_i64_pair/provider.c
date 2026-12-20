typedef int (*SignedCallback)(int, long long, int);
typedef int (*UnsignedCallback)(int, unsigned long long, int);

extern int invoke_signed(SignedCallback, int, long long, int);
extern int invoke_unsigned(UnsignedCallback, int, unsigned long long, int);

static int plain_signed(int head, long long value, int tail)
{
    return head == 42 && value == -0x112233445566778LL && tail == 23;
}

static int plain_unsigned(int head, unsigned long long value, int tail)
{
    return head == 42 && value == 0xf122334455667788ULL && tail == 23;
}

__attribute__((noinline)) int test_capturing_pair(int guard, long long signed_value,
                                                unsigned long long unsigned_value)
{
    int signed_capture(int head, long long value, int tail)
    {
        return guard == 17 && plain_signed(head, value, tail);
    }
    int unsigned_capture(int head, unsigned long long value, int tail)
    {
        return guard == 17 && plain_unsigned(head, value, tail);
    }
    if (!invoke_signed(plain_signed, 42, signed_value, 23)) return 1;
    if (!invoke_unsigned(plain_unsigned, 42, unsigned_value, 23)) return 2;
    if (!invoke_signed(signed_capture, 42, signed_value, 23)) return 3;
    if (!invoke_unsigned(unsigned_capture, 42, unsigned_value, 23)) return 4;
    return 0;
}

typedef int (*SplitCallback)(int, int, int, int, int, int, int, long long, int);
extern int invoke_boundary(SplitCallback);

__attribute__((noinline)) int test_boundary(int guard)
{
    int closure(int a, int b, int c, int d, int e, int f, int g, long long w, int tail)
    {
        if (guard != 17 || a != 1 || b != 2 || c != 3 || d != 4 || e != 5 || f != 6 || g != 7)
            return 5;
        if (w != 0x1122334455667788LL) return 6;
        return tail != 9 ? 7 : 0;
    }
    return invoke_boundary(closure);
}
