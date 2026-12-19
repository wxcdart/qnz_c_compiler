typedef struct { double value; } D1;
typedef struct { int first, second; } Pair;
typedef struct { int lane[2]; } Lanes;

__attribute__((noinline)) static D1 ret_double(double x) {
    D1 v = {x};
    return v;
}

__attribute__((noinline)) static Pair ret_pair(int x, int y) {
    Pair v = {x, y};
    return v;
}

__attribute__((noinline)) static Lanes ret_lanes(int x, int y) {
    Lanes v = {{x, y}};
    return v;
}

int main(void) {
    return (ret_double(1.25).value != 1.25) |
           ((ret_pair(7, -23).second != -23) << 1) |
           ((ret_lanes(7, -23).lane[1] != -23) << 2);
}
