/* Sprint 981: __real__ part assignment needs an lvalue complex operand;
 * a ternary operand was silently accepted and the store lost. */
int main(void) {
    double _Complex a = 1 + 1 * __extension__ 1i;
    double _Complex b = 2 + 2 * __extension__ 1i;
    __real__((1 ? a : b)) = 99;
    return 0;
}
