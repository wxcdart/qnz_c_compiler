#include "cases.h"

int check_one(int head, One s, double d, int tail) {
    return head == 11 && s.x == -775.0 && d == 2.5 && tail == 13;
}

int check_pair(int head, Pair s, double d, int tail) {
    return head == 11 && s.x == 100.125 && s.y == -3.25 && d == 2.5 && tail == 13;
}

int check_floats(TwoFloats s) {
    return s.x == 1.25f && s.y == -4.5f;
}

int check_stack(double d0, double d1, double d2, double d3,
                double d4, double d5, double d6, double d7,
                int head, Pair s, double d, int tail) {
    return d0 == 0 && d1 == 1 && d2 == 2 && d3 == 3 &&
           d4 == 4 && d5 == 5 && d6 == 6 && d7 == 7 &&
           check_pair(head, s, d, tail);
}
