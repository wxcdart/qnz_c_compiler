/* Soft float and double, checked bit for bit against the GCC build. */
typedef unsigned int u32;
typedef unsigned long long u64;

double gcc_mix(int a, double b, float c, long long d, double e, float f);
float gcc_apply(float (*fn)(float, double, float), float x);
struct point { float x; double y; };
struct point gcc_point(struct point p, float k);

static u32 hash = 2166136261u;
static void add32(u32 v) { hash = (hash ^ v) * 16777619u; }
static void addf(float f) {
    union { float f; u32 u; } b;
    b.f = f;
    add32(f != f ? 0x7fc00000u : b.u);
}
static void addd(double d) {
    union { double d; u64 u; } b;
    b.d = d;
    u64 v = d != d ? 0x7ff8000000000000ull : b.u;
    add32((u32)v);
    add32((u32)(v >> 32));
}

float zc_back(float a, double b, float c) { return (float)(a * b - c); }
double zc_many(float a, double b, int c, double d, float e, long long f) {
    return a - b * c + d / e + (double)f;
}

volatile float vf[] = {0.0f, -0.0f, 1.0f, -2.5f, 3.75f, 1e30f, 1e-40f, 16777216.0f,
                       __builtin_inff(), -__builtin_inff(), __builtin_nanf("")};
volatile double vd[] = {0.0, -0.0, 1.0, -7.25, 0.1, 1e300, 5e-320, 4294967296.5,
                        __builtin_inf(), __builtin_nan("")};

int main(void) {
    for (int i = 0; i < 11; ++i) {
        for (int j = 0; j < 11; ++j) {
            float a = vf[i], b = vf[j];
            addf(a + b);
            addf(a - b);
            addf(a * b);
            addf(a / b);
            add32((a < b) | (a <= b) << 1 | (a > b) << 2 | (a >= b) << 3 |
                  (a == b) << 4 | (a != b) << 5 | !a << 6);
        }
        addf(-vf[i]);
        addd(vf[i]);
    }
    for (int i = 0; i < 10; ++i) {
        for (int j = 0; j < 10; ++j) {
            double a = vd[i], b = vd[j];
            addd(a + b);
            addd(a - b);
            addd(a * b);
            addd(a / b);
            add32((a < b) | (a <= b) << 1 | (a > b) << 2 | (a >= b) << 3 |
                  (a == b) << 4 | (a != b) << 5 | !a << 6);
        }
        addd(-vd[i]);
        addf((float)vd[i]);
    }
    for (int i = -40; i < 40; i += 3) {
        int n = i * 104729;
        long long w = (long long)n * 1000003 * 977;
        addf((float)n);
        addf((float)(u32)n);
        addd((double)n);
        addd((double)(u32)n);
        addf((float)w);
        addd((double)(u64)w);
        float f = (float)i * 12345.75f;
        double d = (double)i * 9876543.5;
        add32((u32)(int)f);
        add32((u32)(long long)d);
        add32((u32)((long long)f >> 7));
        if (i >= 0) {
            add32((u32)f);
            add32((u32)((u64)d >> 3));
        }
        f += 1.5f;
        d *= f;
        f++;
        d--;
        addf(f);
        addd(d);
    }
    addd(gcc_mix(3, 2.5, 1.25f, -99LL, 1e10, -0.5f));
    addd(zc_many(1.5f, 2.25, -3, 10.0, 4.0f, 123456789012LL));
    addf(gcc_apply(zc_back, 6.5f));
    struct point p = {2.5f, -3.5};
    p = gcc_point(p, 4.0f);
    addf(p.x);
    addd(p.y);
    return (int)((hash ^ hash >> 8 ^ hash >> 16 ^ hash >> 24) & 255u);
}
