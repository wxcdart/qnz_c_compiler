static const volatile short cv = 9;
static _Atomic int atom = 3;
static const int array[3] = {2, 4, 6};
static int plus_one(int n) { return n + 1; }

/* Both the type-name parser and the declaration-specific paths. */
typedef __typeof__((void)0, cv) Small;
struct Item { __typeof__((void)0, array) ptr; };
static int read_item(__typeof__((void)0, cv) index, struct Item item) {
    return item.ptr[index];
}

int main(void) {
    _Atomic int *p = &atom;
    int side = 0;
    __typeof__((void)0, *p) value = 4;
    __typeof__(++side, (void)0, cv) small = cv;
    __typeof__((++side, array)) ptr = array;
    __typeof__((void)0, plus_one) fn = plus_one;
    __typeof_unqual__((void)0, cv) unqual = 7;
    __typeof__(array) whole = {11, 13, 17};
    __typeof__(unsigned long long) type_operand = 0x100000000ULL;
    struct Item item = {ptr};
    small = 8;
    unqual = 10;
    if (side || value != 4 || sizeof(Small) != sizeof(short)) return 1;
    if (sizeof(small) != sizeof(short) || small != 8 || unqual != 10) return 2;
    if (!__builtin_types_compatible_p(__typeof__(&value), int *)) return 3;
    if (!__builtin_types_compatible_p(__typeof__(cv) *, const volatile short *)) return 4;
    if (!__builtin_types_compatible_p(__typeof__(ptr), const int *)) return 5;
    if (sizeof(whole) != 3 * sizeof(int) || whole[2] != 17) return 6;
    if (fn(8) != 9 || read_item(2, item) != 6) return 7;
    if (type_operand != 0x100000000ULL) return 8;
    return 0;
}
