struct Entry {
    const int *value;
    int marker;
};

static int values[4] = {11, 22, 33, 44};
static struct Entry plus = {((&values[0]) + 1), 7};
static struct Entry minus = { .value = (((&values[3]) - 2)), .marker = 9 };
static struct Entry unwrapped = {(&values[0]) + 2, 13};
static int *scalar = ((&values[0]) + 1);

struct Bytes {
    const char *data;
    int marker;
};
static struct Bytes cast = {(((const char *)(&values[0])) + 1), 17};
static struct Bytes text = {((&"abcd"[0]) + 2), 19};

int main(void) {
    if (plus.value != &values[1] || *plus.value != 22 || plus.marker != 7) return 1;
    if (minus.value != &values[1] || minus.marker != 9) return 2;
    if (unwrapped.value != &values[2] || unwrapped.marker != 13 || scalar != plus.value) return 3;
    if (cast.data != (const char *)values + 1 || cast.marker != 17) return 4;
    if (*text.data != 'c' || text.marker != 19) return 5;
    return 0;
}
