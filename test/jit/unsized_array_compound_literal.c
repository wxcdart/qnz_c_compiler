/* Regression: the element count of an unsized array initializer
 * (`int b[] = { (int){6}, 7, 9 }`) was measured by scanning tokens up to the
 * first top-level ',' or '}', so the '}' of a compound literal ended the list
 * early and the array was sized too short (1-2 elements). Also covers
 * 16-byte scalar elements, which were charged 8 bytes each. */
struct P { int x, y; };
int g[] = { (int){6}, 7, 9 };
static int sg[] = { 1, (int){2}, 3, 4 };

int main(void) {
    int b[] = { (int){6}, 7, 9 };
    int c[] = { 1, (int){2}, 3, 4 };
    int d[] = { (int){1}, (int){2}, (int){3} };
    struct P lp[] = { (struct P){1, 2}, (struct P){3, 4}, {5, 6} };
    long e[] = { (long){1}, ((long[]){4, 5})[1], 3 };
    __int128 w[] = { 1, 2, 3 };
    __int128 w2[] = { (__int128)1, 2, 3, 4 };

    if (sizeof b / sizeof b[0] != 3 || b[0] != 6 || b[2] != 9) return 1;
    if (sizeof c / sizeof c[0] != 4 || c[1] != 2 || c[3] != 4) return 2;
    if (sizeof d / sizeof d[0] != 3 || d[2] != 3) return 3;
    if (sizeof g / sizeof g[0] != 3 || g[2] != 9) return 4;
    if (sizeof sg / sizeof sg[0] != 4 || sg[3] != 4) return 5;
    if (sizeof lp / sizeof lp[0] != 3 || lp[1].x != 3 || lp[2].y != 6) return 6;
    if (sizeof e / sizeof e[0] != 3 || e[1] != 5 || e[2] != 3) return 8;
    if (sizeof w / sizeof w[0] != 3 || w[2] != 3) return 9;
    if (sizeof w2 / sizeof w2[0] != 4 || w2[3] != 4) return 10;
    return 0;
}
