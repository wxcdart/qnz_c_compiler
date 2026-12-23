struct Elem { int items[3]; };
struct Ref { int *p; };
static struct Elem cells[2] = { { { 3, 5, 7 } }, { { 11, 13, 17 } } };
static int *file = &cells[1].items[2];
static struct Ref brace = { &cells[0].items[2] };
static struct Ref closed = { &(cells[0]).items[1] };
static int *minus_one = &cells[1].items[2] - 1;
static int local(int delta) {
    static struct Elem slot = { { 19, 23, 29 } };
    static int *plain = &slot.items[1];
    static struct Ref mixed = { &slot.items[2] };
    *plain += delta;
    *mixed.p += delta;
    return slot.items[0] + slot.items[1] + slot.items[2];
}
int main(void) {
    return *file != 17 || *brace.p != 7 || *closed.p != 5 ||
           *minus_one != 13 || local(2) != 75 || local(3) != 81;
}
