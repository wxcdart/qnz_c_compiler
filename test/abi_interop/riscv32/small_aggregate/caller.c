#include "cases.h"

int main(void) {
    struct word_pair pair = {7, 100};
    pair = pass_pair(pair);
    if (pair.lo != 7 || pair.hi != 100) return 1;

    struct five_bytes five = {{3, 17, 29, 43, 61}};
    five = pass_five(five);
    if (five.bytes[0] != 3 || five.bytes[1] != 17 || five.bytes[2] != 29 ||
        five.bytes[3] != 43 || five.bytes[4] != 61) return 2;

    struct one_word one = {123};
    one = pass_one(one);
    return one.value != 123 ? 3 : 0;
}
