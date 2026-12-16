#ifndef ZC_RV32_COMPOUND_LITERAL_CASES_H
#define ZC_RV32_COMPOUND_LITERAL_CASES_H

struct pair { unsigned low, high; };
struct bytes { unsigned char data[5]; };
unsigned check_pair(struct pair p);
unsigned check_bytes(struct bytes p);
unsigned check_split(int a, int b, int c, int d, int e, int f, int g,
                     struct pair p);
unsigned check_stack(int a, int b, int c, int d, int e, int f, int g, int h,
                     struct pair p);

#endif
