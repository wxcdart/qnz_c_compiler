struct Row { int pad; int a[3]; };
struct Slot { int *p; };
struct Chain { struct Slot *slot; };
static struct Row rows[2] = {{101, {3, 5, 7}}, {102, {11, 13, 17}}};
static struct Slot named = { &(rows[0].a[1]) + 1 };
static int *scalar = &((rows + 1)->a[1]) + 1;
static struct Chain links[] = {{&(named)}};
static struct Chain *root = &(links[0]);
static int local(int add) {
    static struct Row own[2] = {{103, {19, 23, 29}}, {104, {31, 37, 41}}};
    static struct Slot sub = { &((own + 1)->a[0]) + 1 };
    static int *last = &(own[1].a[1]) + 1;
    static struct Chain *top;
    static struct Chain chain = { &(sub) };
    top = &chain;
    if (top->slot->p != &own[1].a[1] || last != &own[1].a[2]) return 0;
    *top->slot->p += add;
    own[1].a[2] += add;
    return own[1].a[1] + *last;
}
int main(void) {
    if (root->slot->p != &rows[0].a[2] || scalar != &rows[1].a[2]) return 1;
    *root->slot->p += 2;
    return rows[0].a[2] != 9 || *scalar != 17 || local(2) != 82 || local(3) != 88;
}
