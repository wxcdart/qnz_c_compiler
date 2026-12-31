/* Sprint 1529: C11 6.5.3.4p1 - sizeof shall not be applied to an incomplete type. */
struct never;
int main(void) { return (int)sizeof(struct never); }
