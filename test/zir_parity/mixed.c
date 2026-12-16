static long long sum10(long long a, long long b, long long c, long long d,
                       long long e, long long f, long long g, long long h,
                       long long i, long long j) {
    return a + b + c + d + e + f + g + h + i + j;
}

static double fmix(double a, double b, double c, double d, double e,
                   double f, double g, double h, double i, double j) {
    return a + b + c + d + e + f + g + h + i + j;
}

static double mix(long long a, double b, long long c, float d, long long e,
                  double f, long long g, double h, long long i, double j,
                  long long k, double l) {
    return (double)a + b + (double)c + (double)d + (double)e + f +
           (double)g + h + (double)i + j + (double)k + l;
}

static long long seed = 100;
static const char hidden[] = "hidden";
double pi = 3.5;

int main(void) {
    if (sum10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) != 55) return 1;
    if (fmix(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0) != 55.0)
        return 2;
    if (mix(1, 2.0, 3, 0.5f, 5, 6.0, 7, 8.0, 9, 10.0, 2, 4.0) != 57.5)
        return 3;
    if (seed != 100) return 4;
    if (hidden[0] != 'h') return 5;
    return 0;
}
