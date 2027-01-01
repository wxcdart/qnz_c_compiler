/* -D with parameter lists, as driver_tests.py passes them (Sprint 1605). */
static int same(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

int main(void) {
    int x = 0 EMPTY;
    int ab = 7;
    if (ID(41) + x != 41) return 1;
    if (!same(STR(a + b), "a + b") || !same(XSTR(VALUE), "42")) return 2;
    if (CAT(a, b) != 7 || ADD(2, 3) != 5) return 3;
    if (COUNT(1, 2, 3) != 3 || ZERO() != 0) return 4;
    if (AGAIN(5) != 10 || TO_OBJECT != 6 || TO_FUNCTION(9) != 10) return 5;
    if (EQUALS != 1 || NO_BODY_VALUE != 1) return 6;
    return 0;
}
