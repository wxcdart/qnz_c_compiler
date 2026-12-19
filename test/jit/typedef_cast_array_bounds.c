/* SQLite Bitvec: an integer typedef cast in a union array bound is
 * still an integer constant expression. Its runtime sibling is not. */
typedef unsigned int bound_t;
typedef struct Bitvec Bitvec;

struct Bitvec {
    union {
        unsigned char byte;
        Bitvec *slots[((bound_t)((512 - 3 * sizeof(bound_t)) / sizeof(Bitvec *)))];
    } u;
};

struct Additional {
    int first, second[(bound_t)3];
};

static unsigned long runtime_array_size(int n) {
    typedef char Runtime[(bound_t)n];
    return sizeof(Runtime);
}

int main(void) {
    Bitvec bits;
    struct Additional member;
    unsigned long capacity = (512 - 3 * sizeof(bound_t)) / sizeof(Bitvec *);
    return sizeof(bits.u.slots) != capacity * sizeof(Bitvec *) ||
           sizeof(member.second) != 3 * sizeof(int) ||
           runtime_array_size(3) != 3 || runtime_array_size(11) != 11;
}
