/* Sprint 1320: __attribute__((aligned(N))) written between the record keyword
 * and its brace sets the record's alignment, as it does after the brace. */
#define A16 __attribute__((aligned(16)))

typedef struct A16 { double d; } Typed;
struct A16 Tagged { double d; };
typedef union A16 { double d; } Un;
struct __attribute__((aligned(32))) Wide { int i; };
typedef struct __attribute__((__aligned__)) { char c; } Max;
struct __attribute__((packed, aligned(4))) Packed { char c; int i; };
struct Holder { char c; Typed in; };
static struct Tagged table[2] = {{5}, {6}};

int main(void) {
    struct __attribute__((aligned(8))) Local { char c; } local = {1};

    if (sizeof(Typed) != 16 || _Alignof(Typed) != 16) return 1;
    if (sizeof(struct Tagged) != 16 || _Alignof(struct Tagged) != 16) return 2;
    if (sizeof(Un) != 16) return 3;
    if (sizeof(struct Wide) != 32 || _Alignof(struct Wide) != 32) return 4;
    if (sizeof(Max) != 16) return 5;
    if (sizeof(struct Packed) != 8) return 6;
    if (sizeof(struct Holder) != 32) return 7;
    if (table[1].d != 6 || sizeof table != 32) return 8;
    if (sizeof local != 8 || local.c != 1) return 9;
    return 0;
}
