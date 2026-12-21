#include "cases.h"

int exercise(void) {
    union Pair direct = return_pair(1, 2, 3, 4, 5);
    union Pair (*volatile indirect)(int, int, int, int, int) = return_pair;
    union Pair via_pointer = indirect(-1, 2, 3, 4, 5);
    union Word small = return_word(0x7bcd0123u);
    struct Record record = return_record(8);
    return (direct.wide != 0x1234567800000081LL ? 1 : 0) |
           (via_pointer.wide != 0x13579bdf0000007fLL ? 2 : 0) |
           (small.u != 0x843d0123u ? 4 : 0) |
           (record.first != 8 || record.second != 15 ? 8 : 0);
}
