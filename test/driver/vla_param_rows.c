/* Sprint 1274: variable-length parameter rows are indexed by their run-time
 * size. Row uses that are not lowered yet must be errors (CASE builds). */
#ifdef CASE
void reject(int n, int m, int a[n][m]) {
#if CASE == 1
    int *p = *(a + 1); (void)p;
#elif CASE == 2
    a++;
#elif CASE == 3
    a += 1;
#elif CASE == 4
    int (*p)[m] = a; p[1][0] = 0;
#elif CASE == 5
    typedef int Row[m]; Row *r = 0; r[1][0] = 0;
#elif CASE == 6
    int b[n][n][n]; b[1][1][1] = 0;
#elif CASE == 7
    int b[n][n]; (void)((b + 1) - b);
#endif
}
void reject_pointer(int m, int (*a)[m]) {
#if CASE == 8
    a[1][0] = 0;
#endif
}
#else
#define PAREN (4)
int G = 4;
static int s[4][4];
static char cs[4][4];
static long ls[4][4];
static int t[4][4][2];

static int both(int n, int m, int a[n][m]) { return a[1][2] * 100 + a[2][3]; }
static int open_outer(int m, int a[][m]) { a[1][1] += 1; a[1][2]++; return a[1][1] * 100 + a[1][2]; }
static int fixed_outer(int m, int a[3][m]) { int *p = &a[2][1]; return *p + a[1][0]; }
static int global_bound(int a[2][G]) { return a[1][2]; }
static int constant_bound(int a[][PAREN]) { int *p = a[1]; a++; return p[2] + a[0][1] + (int)sizeof a[0]; }
static int chars(int m, char a[][m]) { return a[3][1]; }
static long repeated(int m, long a[m][m]) { return a[1][2] + a[3][3]; }
static int inner_fixed(int m, int a[][m][2]) { a[1][2][1] += 5; return a[1][2][1]; }
static int row_sizes(int m, int a[][m]) { return (int)(sizeof a[0] * 1000 + sizeof(*a) * 10 + sizeof a); }
static int short_sizes(int m, short a[m][m]) { return (int)(sizeof(a[0]) * 100 + sizeof a[0][0]); }

int main(void) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            s[i][j] = i * 10 + j;
            cs[i][j] = (char)(i * 10 + j);
            ls[i][j] = i * 10 + j;
            t[i][j][1] = i * 10 + j;
        }
    volatile int four = 4;
    if (both(4, 4, s) != 1223 || both(four, four, s) != 1223) return 1;
    if (fixed_outer(4, s) != 31) return 2;
    if (global_bound(s) != 12) return 3;
    /* a[1][2] + the second row's [1] + the row size */
    if (constant_bound(s) != 12 + 11 + 16) return 4;
    if (chars(4, cs) != 31) return 5;
    if (repeated(4, ls) != 45) return 6;
    if (inner_fixed(4, t) != 17) return 7;
    if (row_sizes(4, s) != 16000 + 160 + (int)sizeof(void *)) return 8;
    if (short_sizes(4, (void *)s) != 802) return 9;
    if (open_outer(4, s) != 1213) return 10;

    int n = 3, m = four;
    int a[n][m];
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            a[i][j] = i * 10 + j;
    if (sizeof a != 48 || sizeof a[0] != 16 || sizeof *a != 16 || sizeof a[0][0] != 4) return 11;
    if (both(n, m, a) != 1223 || a[2][1] != 21) return 12;
    return 0;
}
#endif
