/* Sprint 1599: op= and = with a floating right side into lvalues that live in
 * memory. `d[i] += f` and `*p += f` kept the old value, and float results were
 * not rounded to single precision. */

typedef struct { double d; double da[3]; float f; } R;

static float gff = 1.0f;
static float gfa[3];

__attribute__((noinline)) static int double_targets(R par, float f, int i) {
    double a[3] = {1.0, 1.0, 1.0};
    double grid[2][3] = {{1.0, 1.0, 1.0}, {1.0, 1.0, 1.0}};
    double x = 1.0;
    double *p = &x;
    R loc = {1.0, {1.0, 1.0, 1.0}, 1.0f};
    R *r = &loc;
    a[i] += f;
    if (a[i] != 3.5) return 1;
    a[i] -= f * 2;
    if (a[i] != -1.5) return 2;
    *p += f;
    if (x != 3.5) return 3;
    p[0] *= f;
    if (x != 8.75) return 4;
    grid[i][2] += f;
    if (grid[i][2] != 3.5) return 5;
    par.da[i] += f;
    if (par.da[i] != 3.5) return 6;
    par.d += f;
    if (par.d != 3.5) return 7;
    loc.da[i] += (float)f;
    r->da[i] /= f;
    if (loc.da[i] != 1.4) return 8;
    return 0;
}

__attribute__((noinline)) static int float_targets(double d, int i) {
    const float sum = (float)(1.0 + 0.1);
    float x = 1.0f, a[3] = {1.0f, 1.0f, 1.0f}, z = 1.0f;
    float *p = &z;
    R s = {0.0, {0.0, 0.0, 0.0}, 1.0f};
    double r;
    r = (x += d);
    if (r != sum || x != sum) return 11;
    r = (a[i] += d);
    if (r != sum || a[i] != sum) return 12;
    r = (*p += d);
    if (r != sum || z != sum) return 13;
    r = (s.f += d);
    if (r != sum || s.f != sum) return 14;
    r = (gff += d);
    if (r != sum || gff != sum) return 15;
    r = (gfa[i] = d);
    if (r != (float)d || gfa[i] != (float)d) return 16;
    r = (s.f = d);
    if (r != (float)d || s.f != (float)d) return 17;
    r = (x = d);
    if (r != (float)d) return 18;
    r = (*p = d);
    if (r != (float)d) return 19;
    a[i] = 16777216.0f;
    r = (a[i] += i);
    if (r != 16777216.0) return 20;
    return 0;
}

int main(void) {
    volatile float f = 2.5f;
    volatile double d = 0.1;
    volatile int i = 1;
    R par = {1.0, {1.0, 1.0, 1.0}, 1.0f};
    int rc = double_targets(par, f, i);
    if (rc) return rc;
    return float_targets(d, i);
}
