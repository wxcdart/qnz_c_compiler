/* Sprint 981: C11 6.5.3.4p1 - sizeof shall not be applied to a bit-field. */
struct S { unsigned a:4; unsigned b:4; };
int main(void) { struct S s = {3, 4}; return (int)sizeof(s.a); }
