typedef __int128 i128x1 __attribute__((vector_size(16)));
typedef unsigned __int128 u128x1 __attribute__((vector_size(16)));

int main(void) {
    i128x1 a = {((__int128)1 << 70) + 5}, b = {3};
    i128x1 q = a / b, r = a % b;
    if ((unsigned long long)(a[0] >> 64) != 64 || (unsigned long long)a[0] != 5) return 1;
    if ((unsigned long long)(q[0] >> 64) != 21 ||
        (unsigned long long)q[0] != 6148914691236517207ULL || r[0] != 0) return 2;

    i128x1 neg = {-(((__int128)1 << 70) + 5)}, four = {4};
    i128x1 nq = neg / four, nr = neg % four;
    if (nq[0] != -((__int128)1 << 68) - 1 || nr[0] != -1) return 3;

    u128x1 ua = {((unsigned __int128)1 << 127) + 15}, ub = {((unsigned __int128)1 << 64)};
    u128x1 uq = ua / ub, ur = ua % ub;
    if (uq[0] != ((unsigned __int128)1 << 63) || ur[0] != 15) return 4;
    return 0;
}
