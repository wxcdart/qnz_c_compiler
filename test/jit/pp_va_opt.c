#include <stdio.h>
#include <string.h>

#define EMPTY
#define LOG(buf, fmt, ...) snprintf(buf, sizeof(buf), fmt __VA_OPT__(,) __VA_ARGS__)
#define ADD(x, ...) ((x) __VA_OPT__(+ __VA_ARGS__))
#define CALL(f, ...) f(1 __VA_OPT__(, (__VA_ARGS__)))
#define PASTE(a, ...) a ## __VA_OPT__(_suffix)
#define STR_OPT(...) #__VA_OPT__(hello world)
#define LIT_OPT(...) "__VA_OPT__(x)"

static int pair_sum(int a, int b) {
    return a * 10 + b;
}

int main(void) {
    char b1[32], b2[32], b3[32];
    LOG(b1, "plain");
    LOG(b2, "%d,%d", 3, 4);
    LOG(b3, "empty", EMPTY);
    if (strcmp(b1, "plain") != 0) return 1;
    if (strcmp(b2, "3,4") != 0) return 2;
    if (strcmp(b3, "empty") != 0) return 3;

    if (ADD(5) != 5) return 4;
    if (ADD(5, 7) != 12) return 5;
    if (ADD(5, EMPTY) != 5) return 6;

    if (CALL(pair_sum, 2 + 3) != 15) return 7;

    int val = 42;
    int val_suffix = 99;
    if (PASTE(val) != 42) return 8;
    if (PASTE(val, 1) != 99) return 9;

    if (strcmp(STR_OPT(), "") != 0) return 10;
    if (strcmp(STR_OPT(1), "hello world") != 0) return 11;
    if (strcmp(LIT_OPT(1), "__VA_OPT__(x)") != 0) return 12;

    return 0;
}
