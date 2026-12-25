/* Sprint 1248: file-scope pointers into compound literals use the shared brace
 * walker and apply member, element and +/- offsets. */
typedef __WCHAR_TYPE__ wc;
struct s { int a, b; char t[4]; int v[3]; };
struct n { struct s in; double d; };
struct o { int (*h)(void); };
typedef int v4 __attribute__((vector_size(16)));
static int three(void) { return 3; }
static int four(void) { return 4; }
char *s1 = (char[]){"hi"}; char *s2 = (char[8]){"hey"}; char *s3 = (char[]){'a', 'b', 0}; wc *w = (wc[]){L"wi"};
char **sv = (char *[]){"x", "yz", 0};
struct s *sa = (struct s[]){{1, 2}, {3, 4, "ab", {5}}};
struct o *fp = (struct o[]){{three}, {four}};
int *dg = (int[]){[4] = 9, 1}; int *row = (int[2][2]){{1, 2}, {3, 4}}[1];
double *dp = (double[]){1.5, 2}; long double *ld = &(long double){3.5L}; v4 *vec = &(v4){1, 2, 3, 4};
int *m1 = &((struct s){15, 16}).b; int *m2 = &(struct s){17, 18}.b;
int *e1 = &((int[]){1, 2, 3})[1]; int *e2 = &(int[]){4, 5, 6}[2];
char *m3 = (struct s){1, 2, "cd"}.t; int *m4 = &((struct n){{1, 2, "e", {7, 8, 9}}, 2}).in.v[2];
int *o1 = (int[]){1, 2, 3} + 1; int *o2 = &((int[]){1, 2, 3})[2] - 1;
int *pa[2] = {(int[]){20}, &((struct s){21, 22}).b};
int *a1 = (int[]){30, 31}, *a2 = &(struct s){32, 33}.a, after = 5;
int k = 9; int **pk = (int *[]){&k, 0};

static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

int main(void) {
    if (!same(s1, "hi") || !same(s2, "hey") || !same(s3, "ab") || w[0] != L'w' || w[1] != L'i' || w[2]) return 1;
    if (!same(sv[0], "x") || !same(sv[1], "yz") || sv[2]) return 2;
    if (sa[1].a != 3 || !same(sa[1].t, "ab") || sa[1].v[0] != 5 || fp[0].h() + fp[1].h() != 7) return 3;
    if (dg[4] != 9 || dg[5] != 1 || row[1] != 4 || dp[1] != 2 || *ld != 3.5L || (*vec)[3] != 4) return 4;
    if (*m1 != 16 || *m2 != 18 || *e1 != 2 || *e2 != 6 || !same(m3, "cd") || *m4 != 9) return 5;
    if (*o1 != 2 || *o2 != 2 || *pa[0] != 20 || *pa[1] != 22 || a1[1] != 31 || *a2 != 32 || after != 5) return 6;
    if (*pk[0] != 9 || pk[1]) return 7;
    return 0;
}
