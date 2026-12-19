/* Regression test: a function returning a forward-declared struct prototyped
 * before the struct definition and called after another function body is
 * compiled must complete its return TypeInfo at the call site. */
typedef struct BigState BigState;
static BigState make_state(void);

int helper_between(int x) {
    return x + 1;
}

struct BigState {
    unsigned int tag;
    unsigned char payload[228];
};

static BigState make_state(void) {
    BigState v = { 42u, { 7, 8, 9 } };
    return v;
}

int main(void) {
    BigState st;
    st = make_state();
    if (st.tag != 42u) return 1;
    if (st.payload[0] != 7 || st.payload[2] != 9) return 2;
    if (helper_between(41) != 42) return 3;
    return 0;
}
