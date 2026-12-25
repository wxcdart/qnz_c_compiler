typedef struct { long a, b; } LL;
typedef struct { double a, b; } DD;
typedef struct { __attribute__((aligned(16))) long a; long b; } A16;
typedef struct { long a, b; } __attribute__((aligned(16))) TA;
long split_named(long, long, long, long, long, long, long, LL, long);
long split_hfa(long, long, long, long, long, long, long, DD, long);
long split_va(long, long, long, long, long, long, long, LL, ...);
long split_i128(long, long, long, long, long, long, long, __int128, long);
long split_i128_va(long, long, long, long, long, long, long, __int128, ...);
long even_reg(long, A16, long);
long even_i128(long, __int128, long);
long even_stack(long, long, long, long, long, long, long, long, long, A16, long);
long plain_reg(long, TA, long);
long even_va(long, ...);
long even_after_named(long, A16, ...);

int main(void)
{
    LL s = {3, 4}, t = {5, 6};
    DD d = {3, 4};
    if (split_named(1, 2, 3, 4, 5, 6, 7, s, 9) != 73430) return 1;
    if (split_hfa(1, 2, 3, 4, 5, 6, 7, d, 9) != 73430) return 2;
    if (split_va(1, 2, 3, 4, 5, 6, 7, s, 9L, t) != 73471) return 3;
    if (split_i128(1, 2, 3, 4, 5, 6, 7, 5, 9) != 70530) return 4;
    if (split_i128_va(1, 2, 3, 4, 5, 6, 7, 5, 9L) != 70530) return 5;
    A16 a = {3, 4};
    TA u = {5, 6};
    if (even_reg(1, a, 9) != 13409) return 6;
    if (even_i128(1, 5, 9) != 10509) return 7;
    if (even_stack(1, 2, 3, 4, 5, 6, 7, 8, 9, a, 9) != 93445) return 8;
    if (plain_reg(1, u, 9) != 15609) return 9;
    if (even_va(1, a, 2L, u, 9L) != 13591) return 10;
    if (even_after_named(1, a, 9L) != 13409) return 11;
    return 0;
}
