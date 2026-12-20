#include <stdio.h>
typedef __int128 i128;
typedef unsigned __int128 u128;
typedef i128 sv __attribute__((vector_size(32)));
int main(void) {
    volatile i128 a = ((i128)1 << 100) + 5;
    /* This otherwise unused initialization creates the pair pressure. */
    volatile i128 b = ((i128)1 << 68) + 7;
    volatile sv sx = {-a, 100};
    volatile long long s = -7;
    sv bq = sx / s;
    sv br = sx % s;
    printf("%llx:%llx %llx:%llx\n", (unsigned long long)((u128)bq[1] >> 64),
           (unsigned long long)bq[1], (unsigned long long)((u128)br[1] >> 64),
           (unsigned long long)br[1]);
    return bq[1] != -14 || br[1] != 2;
}
