/* Direct math builtins use the fixed libc float ABI, not variadic promotion. */
static volatile float inputs[] = {-1.75f, 1.75f, 9.0f, 0.25f};

int main(void) {
    if (__builtin_floorf(inputs[0]) != -2.0f) return 1;
    if (__builtin_ceilf(inputs[1]) != 2.0f) return 2;
    if (__builtin_sqrtf(inputs[2]) != 3.0f) return 3;
    if (__builtin_sqrtf(inputs[3]) != 0.5f) return 4;
    return 0;
}
