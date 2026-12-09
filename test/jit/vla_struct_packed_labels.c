/* Sprint 454: a packed VLA struct in a function that follows another
 * function made the semantic label collector walk NODE_VLA_DIM_SLOT.left
 * (a TU-arena ref, not a node of the function arena). The walk looped
 * back on itself and branched up to the depth guard, so the -O0 compile
 * ran for minutes (CI "IR verifier scan" 60 s timeout on
 * vla_struct_members.c since Sprint 450). Expected exit code 0, and the
 * compile must finish at once. */
#include <stddef.h>

static int t4(int n) { return n; }

static int t3(int n)
{
    struct s3 { char b[n]; } __attribute__((packed));
    int at_def = n;
    n++;
    if (sizeof(struct s3) != (size_t)at_def) return 1;
    {
        struct s3 tt;
        if (sizeof(tt) != (size_t)at_def) return 2;
    }
    return 0;
}

int main(void)
{
    if (t4(3) != 3) return 10;
    if (t3(7) != 0) return 20;
    return 0;
}
