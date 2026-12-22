/* Sprint 981: C11 6.7.2.1p5 - a bit-field shall not have atomic type. */
struct S { _Atomic unsigned x:4; unsigned y:4; };
int main(void) { struct S s = {3, 5}; return (int)(s.x + s.y); }
