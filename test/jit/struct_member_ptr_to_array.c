struct S {
    int x;
};

struct Inv {
    struct S (*prep)[4];
    struct S *events;
};

int main(void) {
    struct S events[8];
    struct S prep[4];
    struct Inv inv;
    prep[2].x = 42;
    events[0].x = 7;
    inv.events = events;
    inv.prep = &prep;
    if ((*inv.prep)[2].x != 42) return 1;
    if (inv.events[0].x != 7) return 2;
    return 0;
}
