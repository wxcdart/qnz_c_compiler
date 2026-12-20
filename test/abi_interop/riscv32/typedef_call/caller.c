typedef int (*FixedCall)(int, long long, int);
typedef int (*SplitCall)(int, int, int, int, int, int, int, long long, int);
typedef int (*VariadicCall)(int, ...);

extern int fixed_check(int, long long, int);
extern int split_check(int, int, int, int, int, int, int, long long, int);
extern int variadic_check(int, ...);

__attribute__((noinline)) int through_typedef(FixedCall fn, long long wide)
{
    return fn(42, wide, 23);
}

__attribute__((noinline)) int through_inline(int (*fn)(int, long long, int),
                                             long long wide)
{
    return fn(42, wide, 23);
}

__attribute__((noinline)) int through_split(SplitCall fn, long long wide)
{
    return fn(1, 2, 3, 4, 5, 6, 7, wide, 23);
}

__attribute__((noinline)) int through_variadic(VariadicCall fn, long long wide)
{
    return fn(42, wide, 23);
}

int main(void)
{
    volatile long long wide = 0x1122334455667788LL;
    if (!through_inline(fixed_check, wide)) return 1;
    if (!through_variadic(variadic_check, wide)) return 2;
    if (!through_typedef(fixed_check, wide)) return 3;
    if (!through_split(split_check, wide)) return 4;
    return 0;
}
