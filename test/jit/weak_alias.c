/* Sprint 1486: weak alias (function) in every mode; was a parse error. */
static int impl(void) { return 42; }
__attribute__((weak, alias("impl"))) int probe(void);
int main(void) { return probe() != 42; }
