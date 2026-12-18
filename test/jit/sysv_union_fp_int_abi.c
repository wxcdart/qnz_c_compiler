#include <stdint.h>
#include <stdio.h>

typedef struct {
    union {
        int32_t int32;
        double float64;
        void *ptr;
    } u;
    int64_t tag;
} JsLikeVal;

typedef struct {
    int a;
    float b;
} IntFloatPair;

typedef struct {
    float a;
    int b;
} FloatIntPair;

static JsLikeVal make_ptr_val(void *p, int64_t tag) {
    JsLikeVal v;
    v.u.ptr = p;
    v.tag = tag;
    return v;
}

static JsLikeVal make_double_val(double d, int64_t tag) {
    JsLikeVal v;
    v.u.float64 = d;
    v.tag = tag;
    return v;
}

static JsLikeVal forward_val(int dummy, JsLikeVal v, int64_t add_tag) {
    (void)dummy;
    v.tag += add_tag;
    return v;
}

static IntFloatPair bounce_if(IntFloatPair x) {
    x.a += 3;
    x.b += 1.5f;
    return x;
}

static FloatIntPair bounce_fi(FloatIntPair x) {
    x.a += 2.5f;
    x.b += 7;
    return x;
}

int main(void) {
    int target = 42;
    JsLikeVal pv = make_ptr_val(&target, 1);
    JsLikeVal pv2 = forward_val(99, pv, 5);
    if (pv2.u.ptr != &target || pv2.tag != 6) {
        fprintf(stderr, "ptr mismatch: %p vs %p, tag=%lld\n",
                pv2.u.ptr, (void *)&target, (long long)pv2.tag);
        return 1;
    }

    JsLikeVal dv = make_double_val(3.25, 2);
    JsLikeVal dv2 = forward_val(77, dv, 4);
    if (dv2.u.float64 != 3.25 || dv2.tag != 6) {
        fprintf(stderr, "double mismatch: %f, tag=%lld\n",
                dv2.u.float64, (long long)dv2.tag);
        return 2;
    }

    IntFloatPair ifp = {10, 2.25f};
    IntFloatPair ifp2 = bounce_if(ifp);
    if (ifp2.a != 13 || ifp2.b != 3.75f) {
        fprintf(stderr, "IntFloatPair mismatch: %d, %f\n", ifp2.a, (double)ifp2.b);
        return 3;
    }

    FloatIntPair fip = {1.25f, 20};
    FloatIntPair fip2 = bounce_fi(fip);
    if (fip2.a != 3.75f || fip2.b != 27) {
        fprintf(stderr, "FloatIntPair mismatch: %f, %d\n", (double)fip2.a, fip2.b);
        return 4;
    }

    return 0;
}
