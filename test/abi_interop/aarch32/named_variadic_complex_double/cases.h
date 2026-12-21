#ifndef A32_PROBE_CASES_H
#define A32_PROBE_CASES_H
int cx_first(double _Complex value, int tag, ...);
int cx_split(int prefix, double _Complex value, int tag, ...);
int cx_spill(int a, int b, int c, double _Complex value, int tag, ...);
int fixed_ctrl(double _Complex value, int tag, int tail);
int real_ctrl(int prefix, double value, int tag, ...);
int cx_padded(int a, int b, int c, int d, int e, double _Complex value, int tag, ...);
int exercise(void);
#endif
