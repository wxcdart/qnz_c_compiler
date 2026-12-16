#include "cases.h"

/* Keep the bodies frameless candidates: a local copy would hide the bug. */
struct word_pair pass_pair(struct word_pair value) { return value; }
struct five_bytes pass_five(struct five_bytes value) { return value; }
struct one_word pass_one(struct one_word value) { return value; }
