typedef int (*SignedCallback)(int, long long, int);
typedef int (*UnsignedCallback)(int, unsigned long long, int);

typedef int (*SplitCallback)(int, int, int, int, int, int, int, long long, int);

extern int test_boundary(int);
extern int test_capturing_pair(int, long long, unsigned long long);

__attribute__((noinline)) int invoke_signed(SignedCallback callback, int head,
                                           long long value, int tail)
{
    return callback(head, value, tail);
}

__attribute__((noinline)) int invoke_unsigned(UnsignedCallback callback, int head,
                                             unsigned long long value, int tail)
{
    return callback(head, value, tail);
}

__attribute__((noinline)) int invoke_boundary(SplitCallback callback)
{
    return callback(1, 2, 3, 4, 5, 6, 7, 0x1122334455667788LL, 9);
}

int main(void)
{
    volatile long long signed_value = -0x112233445566778LL;
    volatile unsigned long long unsigned_value = 0xf122334455667788ULL;
    int result = test_capturing_pair(17, signed_value, unsigned_value);
    return result ? result : test_boundary(17);
}
