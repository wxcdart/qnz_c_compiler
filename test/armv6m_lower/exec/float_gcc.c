double zc_many(float a, double b, int c, double d, float e, long long f);

double gcc_mix(int a, double b, float c, long long d, double e, float f) {
    return a * b + c - (double)d + e / 3.0 + f + zc_many(c, b, a, e, f, d);
}

float gcc_apply(float (*fn)(float, double, float), float x) {
    return fn(x, 1.5, 0.25f) + fn(-x, x, x);
}

struct point { float x; double y; };
struct point gcc_point(struct point p, float k) {
    struct point r = {p.x * k, p.y / k};
    return r;
}

/* Struct copies in either build may call it; there is no libc here. */
void *memcpy(void *to, const void *from, __SIZE_TYPE__ n) {
    char *d = to;
    const char *s = from;
    while (n--) *d++ = *s++;
    return to;
}
