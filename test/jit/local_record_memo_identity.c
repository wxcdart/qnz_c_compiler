/* Sprint 1056: same spelling and size do not identify a local record. */
static int first(void) {
    static struct Cache { int user; } store[1];
    struct Cache *p = store;
    union Value { long first; } a;
    p->user = 19;
    a.first = 3;
    return p->user + (int)a.first;
}

static int second(void) {
    static struct Cache { int group; } store[1];
    struct Cache *p = store;
    union Value { long second; } a;
    p->group = 23;
    a.second = 7;
    return p->group + (int)a.second;
}

int main(void) { return first() != 22 || second() != 30; }
