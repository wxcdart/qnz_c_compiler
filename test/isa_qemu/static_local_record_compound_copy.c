static int numbers[] = { 13, 19, 23 };
static int callback(void) { return 29; }

typedef struct {
    int values[4];
    int *ptr;
    int (*fn)(void);
    const char *text;
    unsigned long long wide;
} Record;

union Choice { int number; struct { int x, y; } pair; };

static int check(int calls) {
    static Record record = (((Record){ .values = { [2] = 17 },
        .ptr = &numbers[1], .fn = callback, .text = "hi",
        .wide = 0x1122334455667788ULL })), next = (Record){ .values = { 5 } };
    static union Choice choice = (union Choice){ .pair = { 31, 37 } };
    if (record.values[0] != calls || record.values[1] || record.values[2] != 17 ||
        record.values[3] || record.ptr != &numbers[1] || *record.ptr != 19 ||
        record.fn != callback || record.fn() != 29 || record.text[1] != 'i' ||
        record.wide != 0x1122334455667788ULL || next.values[0] != 5 ||
        next.fn || choice.pair.x != 31 || choice.pair.y != 37 + calls) return 1;
    record.values[0]++;
    choice.pair.y++;
    return 0;
}

int main(void) { return check(0) || check(1); }
