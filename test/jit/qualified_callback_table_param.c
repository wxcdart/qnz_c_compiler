/* FFmpeg av_expr_parse: a table of const function pointers is conveyed
 * as a pointer parameter. The const belongs to the entries, not the table. */
int call_table(double (* const *)(void *, double), int, void *, double);

int call_table(double (* const *table)(void *, double), int slot,
               void *data, double operand) {
    return table[slot](data, operand) == 5.25;
}

static double add(void *data, double operand) {
    return *(const double *)data + operand;
}

static double subtract(void *data, double operand) {
    return *(const double *)data - operand;
}

int main(void) {
    double start = 3.0;
    double (* const first[])(void *, double) = { subtract, add };
    return !call_table(first, 1, &start, 2.25) || call_table(first, 0, &start, 2.25);
}
