/* A name declared in a closed block or for-init must not hide the outer one,
 * including for sizeof, typeof, _Generic, &name and calls. */
#include <stdio.h>

static long long wide[3] = {1, 2, 3};
static double real = 2.5;
static int num = 5;
enum { COUNT = 7 };

static int second(int *a) { return a[1]; }

static int after_for(void) {
    for (int wide = 0; wide < 2; wide++) {}
    for (int real = 0; real < 2; real++) {}
    for (int num = 0; num < 2; num++) {}
    for (int second = 0; second < 2; second++) {}
    __typeof__(real) copy = real;
    int *p = &num;
    int arr[4] = {0, 9, 0, 0};
    return (int)sizeof wide == 24 && copy == 2.5 && *p == 5 && second(arr) == 9 &&
           _Generic(real, double: 1, default: 0);
}

static int after_block(void) {
    {
        int wide = 1;
        float real = 1;
        static int num = 100;
        int second = wide + (int)real + num;
        if (second != 102) return 0;
    }
    int *p = &num;
    int arr[4] = {0, 8, 0, 0};
    return (int)sizeof wide == 24 && (int)sizeof real == 8 && *p == 5 && second(arr) == 8;
}

static int nested(void) {
    int x = 1, total = 0;
    { double x = 2; total += (int)sizeof x; }
    for (char x = 0; x < 1; x++) total += (int)sizeof x;
    total += (int)sizeof x;
    for (int i = 0; i < 2; i++)
        for (long i = 0; i < 2; i++) total += (int)i;
    int g = ({ int num = 2; num + 1; });
    return total == 8 + 1 + 4 + 2 && g == 3 && num == 5;
}

static int in_branches(int k) {
    if (k) { int wide = 0; (void)wide; }
    switch (k) {
    case 1: { short wide = 1; (void)wide; break; }
    default: break;
    }
    while (k--) { char wide = 0; (void)wide; }
    int a[COUNT];
    for (int COUNT = 0; COUNT < 2; COUNT++) {}
    int b[COUNT];
    return (int)sizeof wide == 24 && sizeof a == sizeof b;
}

/* A nested function declared after a closed scope captures only live names. */
static int capture_after_scopes(void) {
    int base = 100;
    for (int i = 0; i < 2; i++) base += i;
    { int gone = 1; base += gone; }
    int add(int k) { return k + base; }
    int (*volatile p)(int) = add;
    return add(1) == 103 && p(2) == 104;
}

int main(void) {
    printf("%d\n", capture_after_scopes());
    printf("%d %d %d %d\n", after_for(), after_block(), nested(), in_branches(1));
    return 0;
}
