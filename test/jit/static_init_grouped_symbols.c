#ifndef SYMBOL_DEFINITIONS_ONLY
extern int shared_value;
extern int adjust(int);
static int *scalar = &(shared_value);
static int (*call)(int) = &(adjust);
static struct Slot { int *p; int (*fn)(int); } brace = { (&shared_value), &(adjust) };
static int local(int add) {
    static int *p = (&shared_value);
    static int (*fn)(int) = (&(adjust));
    static struct Slot s = { &(shared_value), (&adjust) };
    if (p != scalar || s.p != p || fn != call || s.fn != fn) return 0;
    *s.p += add;
    return fn(*p);
}
int main(void) {
    if (scalar != &shared_value || brace.p != scalar || call != adjust || brace.fn != call) return 1;
    return *scalar != 17 || local(2) != 26 || local(3) != 29 || *brace.p != 22;
}
#endif
#ifndef SYMBOL_REFERENCES_ONLY
int shared_value = 17;
int adjust(int n) { return n + 7; }
#endif
