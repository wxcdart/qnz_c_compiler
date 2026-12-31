/* Sprint 1474 (Joint 5 slice 1): prioritized constructors run in
 * ascending priority order before unprioritized ones; destructors run
 * in the exact reverse.  Previously prioritized constructors and all
 * destructors were silently ignored in every mode. */
void _exit(int);

static int order;
static int dorder;
__attribute__((constructor(102))) static void c2(void) { order = order * 10 + 2; }
__attribute__((constructor(101))) static void c1(void) { order = order * 10 + 1; }
__attribute__((constructor)) static void c3(void) { order = order * 10 + 3; }
__attribute__((destructor)) static void d3(void) { dorder = dorder * 10 + 3; }
__attribute__((destructor(102))) static void d2(void) { dorder = dorder * 10 + 2; }
__attribute__((destructor(101))) static void d1(void) {
    if (order != 123 || dorder != 32) _exit(9);
}

int main(void) { return order != 123; }
