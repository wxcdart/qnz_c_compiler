#ifndef ZC_RV32_SMALL_AGGREGATE_CASES_H
#define ZC_RV32_SMALL_AGGREGATE_CASES_H

struct word_pair { unsigned lo, hi; };
struct five_bytes { unsigned char bytes[5]; };
struct one_word { unsigned value; };

struct word_pair pass_pair(struct word_pair value);
struct five_bytes pass_five(struct five_bytes value);
struct one_word pass_one(struct one_word value);

#endif
