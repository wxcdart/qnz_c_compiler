/* Compile-only: an integer cannot be the left operand of pointer subtraction. */
struct Row { int value[3]; };
static struct Row rows[2];
static int *literal = &((1 - rows)->value[2]);
static int *grouped = &(((1 + 0) - rows)->value[2]), *valid = &rows[0].value[0];
