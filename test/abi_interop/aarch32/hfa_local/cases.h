#ifndef A32_HFA_LOCAL_CASES_H
#define A32_HFA_LOCAL_CASES_H

typedef struct { double x; } One;
typedef struct { double x, y; } Pair;
typedef struct { float x, y; } TwoFloats;

int check_one(int head, One s, double d, int tail);
int check_pair(int head, Pair s, double d, int tail);
int check_floats(TwoFloats s);
int check_stack(double d0, double d1, double d2, double d3,
                double d4, double d5, double d6, double d7,
                int head, Pair s, double d, int tail);

#endif
