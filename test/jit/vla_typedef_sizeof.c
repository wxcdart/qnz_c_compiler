/* Sprint 1067: a variably modified array typedef saves every runtime bound
 * once, where it is declared (C99 6.7.8p5), and objects of that type are
 * VLAs.  Returns the number of the first failed check. */
#define CHECK(n, e) do { if (!(e)) return (n); } while (0)

static int fill(int n) {
    typedef char B[n];
    B x, y;
    for (int i = 0; i < n; i++) { x[i] = 1; y[i] = 2; }
    return sizeof x == (unsigned)n && sizeof(B) == (unsigned)n && x[n - 1] == 1 && y[0] == 2;
}

int main(void) {
    int n = 3, m = 4;
    typedef int A[n], C[m * 2];
    A a;
    C c;
    n = 100;
    m = 100;
    a[2] = 7;
    c[7] = 8;
    CHECK(1, sizeof a == 3 * sizeof(int) && sizeof(A) == sizeof a);
    CHECK(2, sizeof c == 8 * sizeof(int) && sizeof(C) == sizeof c && a[2] == 7 && c[7] == 8);

    for (int k = 1; k < 4; k++) {
        typedef long L[k];
        L l;
        for (int i = 0; i < k; i++) l[i] = i;
        CHECK(3, sizeof l == k * sizeof(long) && l[k - 1] == k - 1);
    }

    int q = 5;
    typedef char T[q++];
    T t;
    CHECK(4, q == 6 && sizeof t == 5 && sizeof(T) == 5);

    int r = 2;
    typedef int M[r][3];
    M mm;
    mm[1][2] = 9;
    CHECK(5, sizeof mm == 6 * sizeof(int) && sizeof(M) == sizeof mm &&
             sizeof mm[0] == 3 * sizeof(int) && mm[1][2] == 9);

    typedef int N[3][r + 1];
    N nn;
    nn[2][2] = 11;
    CHECK(6, sizeof nn == 9 * sizeof(int) && sizeof(N) == sizeof nn &&
             sizeof nn[0] == 3 * sizeof(int) && nn[2][2] == 11);

    M arr[2];
    arr[1][1][2] = 13;
    CHECK(7, sizeof arr == 12 * sizeof(int) && arr[1][1][2] == 13 && mm[1][2] == 9);

    int s = 4;
    typedef short V[s];
    typedef V W[3];
    W w;
    w[2][3] = 14;
    CHECK(8, sizeof w == 12 * sizeof(short) && sizeof(W) == sizeof w && sizeof(V) == 4 * sizeof(short) &&
             sizeof w[0] == sizeof(V) && w[2][3] == 14);

    V v[s];
    v[3][3] = 15;
    CHECK(9, sizeof v == 16 * sizeof(short) && v[3][3] == 15);

    CHECK(10, fill(6) && fill(9));
    return 0;
}
