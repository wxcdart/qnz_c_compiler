typedef int Action(int);
typedef double (Measure)(float, double);
typedef int *(Lookup)(int *);
typedef int (*Explicit)(int);

static int plus_one(int value) { return value + 1; }
static double measure(float left, double right) { return left + right; }
static int *lookup(int *value) { return value; }

static int init_call(Action *action) {
    int result = action(41);
    return result;
}
static int return_call(Action *action) { return action(41); }
static int explicit_call(Explicit action) { int r = action(41); return r; }
static double fp_call(Measure *fn) {
    double result = fn(4, 1.25);
    return result;
}
static int ptr_result(Lookup *fn, int *input) {
    int *result = fn(input);
    return *result;
}
int main(void) {
    int value = 42;
    return init_call(plus_one) != 42 || return_call(plus_one) != 42 ||
           explicit_call(plus_one) != 42 || fp_call(measure) != 5.25 ||
           ptr_result(lookup, &value) != 42;
}
