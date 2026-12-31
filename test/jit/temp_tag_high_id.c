/*
 * temp_tag_high_id.c - Sprint 1527 (Joint 6 ratchet): temp TypeRefs
 * past the old 65535 cap.
 *
 * D(a) doubles its argument, so D^16(x) churns ~131k temp ids during
 * lowering (see temp_renumber_churn.c) - double the old fixed
 * temp-tag table. Before Sprint 1527 every temp past id 65535 read as
 * untagged, so renumber pooling collapsed signed/unsigned/FP temps
 * into the unknown pool and codegen tag readers saw no frontend type
 * verdict for them. The table now grows with temp ids and the packed
 * tag is the named ZcTypeRef boundary type.
 *
 * The churned value feeds unsigned division/modulo (signedness is a
 * tag consumer) and a signed division, then a second small function
 * runs to exercise table reset with retained capacity.
 *
 * Expected output: "temp tag high id ok", exit 0.
 */
#include <stdio.h>

#define D(a) ((a) + (a))

static unsigned small_unsigned(unsigned v) {
    return v / 7u + v % 7u;
}

int main(void) {
    unsigned x = 3u;
    unsigned y = D(D(D(D(D(D(D(D(D(D(D(D(D(D(D(D(x))))))))))))))));
    if (y != x * 65536u) {
        printf("FAIL: y=%u expected %u\n", y, x * 65536u);
        return 1;
    }
    unsigned q = y / 1000u;
    unsigned r = y % 1000u;
    if (q != 196u || r != 608u) {
        printf("FAIL: q=%u r=%u expected 196/608\n", q, r);
        return 1;
    }
    int s = -((int)y) / 1000;
    if (s != -196) {
        printf("FAIL: s=%d expected -196\n", s);
        return 1;
    }
    if (small_unsigned(y) != 196608u / 7u + 196608u % 7u) {
        printf("FAIL: small_unsigned mismatch\n");
        return 1;
    }
    printf("temp tag high id ok\n");
    return 0;
}
