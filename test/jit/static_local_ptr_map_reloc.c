/* The target is not at the start of .data; the second element also
 * needs an addend within the target. Compare addresses before loading. */
int main(void) {
    static int first[1] = {3};
    static int target[2] = {7, 11};
    static int *base[1] = {target};
    static int *interior[1] = {&target[1]};
    if (base[0] != &target[0] || interior[0] != &target[1]) return 1;
    return *base[0] + *interior[0] + first[0] != 21;
}
