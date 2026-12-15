int arg_float(float); float ret_float(void); int arg_double(double); double ret_double(void); float round_float(float);
int main(void) {
    volatile float f = 1.25f;
    volatile double d = 3.25;
    int errors = 0;
    if (!arg_float(f)) errors |= 1;
    if (ret_float() != f) errors |= 2;
    if (!arg_double(d)) errors |= 4;
    if (ret_double() != d) errors |= 8;
    if (round_float(f) != 2.5f) errors |= 16;
    return errors;
}
