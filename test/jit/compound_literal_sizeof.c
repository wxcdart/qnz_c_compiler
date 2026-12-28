/* Sprint 1073: `sizeof (T[]){...}` without outer parentheses takes the array
 * length from the initializer (C99 6.5.2.5), like `sizeof((T[]){...})`.
 * Returns the number of the first failed check. */
#define CHECK(n, ...) do { if (!(__VA_ARGS__)) return (n); } while (0)

struct S { int a; char b; };
static int n1 = sizeof (char[]){"hello"};
static int n2 = sizeof((int[]){1, 2, 3});

int main(void) {
    CHECK(1, n1 == 6 && n2 == 3 * sizeof(int));
    CHECK(2, sizeof (char[]){"hello"} == 6 && sizeof(char[]){"ab" "cd"} == 5);
    CHECK(3, sizeof (int[]){1, 2, 3} == 3 * sizeof(int) && sizeof (int[]){[5] = 1} == 6 * sizeof(int));
    CHECK(4, sizeof (struct S[]){{1, 2}, {3, 4}} == 2 * sizeof(struct S));
    CHECK(5, sizeof (int[][2]){1, 2, 3} == 4 * sizeof(int));
    CHECK(6, sizeof (int[]){1, 2, 3}[0] == sizeof(int));
    int a[sizeof (char[]){"four"}];
    enum { K = sizeof (char[]){"abcdef"} };
    _Static_assert(sizeof (short[]){1, 2, 3} == 6, "");
    CHECK(7, sizeof a == 5 * sizeof(int) && K == 7);
    switch (7) {
    case sizeof (char[]){"abcdef"}: return 0;
    }
    return 8;
}
