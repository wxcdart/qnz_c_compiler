typedef struct { long a, b; } LL;
typedef struct { double a, b; } DD;
long split_named(long, long, long, long, long, long, long, LL, long);
long split_hfa(long, long, long, long, long, long, long, DD, long);
long split_va(long, long, long, long, long, long, long, LL, ...);
long split_i128(long, long, long, long, long, long, long, __int128, long);
long split_i128_va(long, long, long, long, long, long, long, __int128, ...);

int main(void)
{
    LL s = {3, 4}, t = {5, 6};
    DD d = {3, 4};
    if (split_named(1, 2, 3, 4, 5, 6, 7, s, 9) != 73430) return 1;
    if (split_hfa(1, 2, 3, 4, 5, 6, 7, d, 9) != 73430) return 2;
    if (split_va(1, 2, 3, 4, 5, 6, 7, s, 9L, t) != 73471) return 3;
    if (split_i128(1, 2, 3, 4, 5, 6, 7, 5, 9) != 70530) return 4;
    if (split_i128_va(1, 2, 3, 4, 5, 6, 7, 5, 9L) != 70530) return 5;
    return 0;
}
