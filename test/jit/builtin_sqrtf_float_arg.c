/* Regression: __builtin_sqrtf(f) was lowered as a call to libm sqrtf with
 * no prototype, so the float argument was promoted to double and libm read
 * a double bit pattern as float (result 0.0). Known single-precision libm
 * builtins now pass real float arguments. Expected exit code 0. */
#if defined(__GNUC__) && !defined(__ZEROCC__)
#pragma GCC optimize("no-math-errno")
#endif
int main(void) {
    float f = 2.25f;
    float g = 16.0f;
    float h = __builtin_sqrtf(f);
    float k = __builtin_sqrtf(g);
    double w = (double)__builtin_sqrtf(f);
    if (h != 1.5f) return 1;
    if (k != 4.0f) return 2;
    if (w != 1.5) return 3;
    return 0;
}
