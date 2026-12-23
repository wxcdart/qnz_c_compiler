/* An unevaluated operand must still name a member of its record. */
struct Sample { int present; };
static struct Sample sample;
unsigned direct(void) { return sizeof sample.absent; }
unsigned parenthesized(void) { return sizeof((&sample)->absent); }
enum { missing_constant = sizeof sample.absent };
