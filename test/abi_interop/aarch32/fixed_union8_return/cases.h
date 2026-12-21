#ifndef A32_FIXED_UNION8_CASES_H
#define A32_FIXED_UNION8_CASES_H
union Pair { long long wide; int word; };
union Word { unsigned u; int s; };
struct Record { int first; int second; };
union Pair return_pair(int a, int b, int c, int d, int e);
union Word return_word(unsigned x);
struct Record return_record(int x);
int exercise(void);
#endif
