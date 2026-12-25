/* Sprint 1267: unsized array lengths taken from the initializer. Returns 0. */
struct s { int a, b; };
typedef char row[10];
static int f(void) { return 3; }
static struct s g(void) { struct s v = {1, 2}; return v; }
int main(void) {
    if (sizeof((int[]){1, 2}) != 8 || sizeof((int *[]){0, 0, 0}) != 3 * sizeof(int *)) return 1;
    if (sizeof((int (*[])(void)){f, f}) != 2 * sizeof(void *)) return 2;
    if (sizeof((char[]){"abc"}) != 4 || sizeof((int[]){[5] = 1}) != 24) return 3;
    if (sizeof((int[][2]){1, 2, 3}) != 16 || sizeof((struct s[]){1, 2, 3, 4}) != 16) return 4;
    if (sizeof((struct s[]){{1, 2}, {3}}) != 16 || sizeof((struct s[]){(struct s){1, 2}, {3, 4}}) != 16) return 5;
    __typeof__((int[]){f(), f() + 1}) t;
    if (sizeof t != 8) return 6;
    int a[][2] = {1, 2, 3};
    int m[][2] = {{1}, 2, 3, {4}};
    struct s b[] = {1, {2}, 3};
    row r[] = {"ab", "cd"};
    struct s w[] = {g(), {3, 4}, 5, 6};
    if (sizeof a != 16 || sizeof m != 24 || sizeof b != 16 || sizeof r != 20 || sizeof w != 24) return 7;
    if (a[1][0] != 3 || m[2][0] != 4 || w[2].b != 6) return 8;
    return 0;
}
