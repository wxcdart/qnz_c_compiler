#include <stdio.h>
#include <string.h>

static double fscale(double x) { return x * 2.0; }
static unsigned long long scratch;
double fcell = 2.5;
float scell = 1.5f;

int main(void) {
    double a = 6.25;
    double b = a;
    double c = 2.5;
    double total = 0.0;
    total += b + c;
    total += b - c;
    total += b * c;
    total += b / c;
    total += (double)7;
    total += (double)(float)1.5;
    total += (double)(float)2.5;
    memcpy(&scratch, &a, sizeof(a));
    double loaded;
    memcpy(&loaded, &scratch, sizeof(loaded));
    total += loaded;
    float single = (float)c;
    memcpy(&scratch, &single, sizeof(single));
    memcpy(&single, &scratch, sizeof(single));
    total += (double)single;
    total += fcell;
    total += (double)scell;
    total += fscale(3.25);
    long long checksum = (long long)(total * 8.0) + (long long)9.75;
    printf("fp_ops checksum=%lld\n", checksum);
    return checksum == 496 ? 0 : 1;
}
