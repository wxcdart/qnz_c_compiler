/* A write through a baked pointer must reach subsequent direct reads. */
struct Ref { int *value; };
union Choice { int *ptr; int value; };

static int check(int delta) {
    static int scalar = 13, brace = 17, runtime = 19, untouched = 29;
    static int *alias = &scalar;
    static struct Ref member = { &brace };
    static union Choice choice = { .ptr = &untouched, .value = 31 };
    int *local = &runtime;
    *alias += delta;
    *member.value += delta;
    *local += delta;
    return scalar + brace + runtime + untouched + choice.value;
}

struct Pair { int low, high; };

/* Match the base slot, not the addended address or source identifier. */
static int check_members(int delta) {
    static struct Pair target = { 5, 7 };
    static int *saved = &target.high;
    {
        static struct Pair target = { 11, 13 };
        static struct Ref inner = { &target.high };
        *inner.value += delta;
        if (target.low != 11 || target.high != 13 + delta) return 1;
    }
    *saved += delta;
    return target.low != 5 || target.high != 7 + delta;
}

int main(void) {
    return check(2) != 115 || check(3) != 124 || check_members(4);
}
