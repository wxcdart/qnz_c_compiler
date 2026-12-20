static int observed;
static void via_prototype(void) __attribute__((constructor));
static void via_prototype(void) { observed += 19; }
static __attribute__((__constructor__(), unused)) void direct(void) { observed += 23; }
static void plain(void) { observed += 80; }

int main(void) {
    int first = observed;
    plain();
    return first != 42 || observed != 122;
}
