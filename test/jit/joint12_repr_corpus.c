/* Sprint 1523 Joint 12.1: aggregate representation differential corpus.
 *
 * Record/union values through every producer form in the Joint 12
 * inventory (assignment incl. chained, comma, statement expression,
 * ternary, compound literal, brace-initializer element, call
 * argument/result, return, member access, deref/index) across size
 * classes <=4B / 5-8B / 9-16B / >16B and integer / FP / mixed leaves.
 * Self-checking: each form's result is memcmp'd against the maker value.
 * tools/verify/joint12_repr_diff.py diffs this against GCC at O0-O3
 * AOT + JIT; make test / test-opt run it as a regression. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static volatile int seed_sink;
static int failures;
#define CHECK(cond, tag) do { \
    if (!(cond)) { printf("FAIL %s line %d\n", tag, __LINE__); failures++; } \
} while (0)

typedef struct S4 { int a;} S4;
struct HS4 { S4 inner; int tag; };
static S4 make_S4(int s) { S4 v = { (s) }; return v; }
static int take_S4(S4 v) { return memcmp(&v, &( S4){ seed_sink }, sizeof v) == 0; }
static S4 ret_comma_S4(int s) { return (seed_sink = s, make_S4(s)); }
static S4 ret_ternary_S4(int s) { return s ? make_S4(s) : make_S4(s + 100); }
static S4 ret_assign_S4(int s) { S4 d; return d = make_S4(s); }
static struct HS4 make_hS4(int s) { struct HS4 h; h.inner = make_S4(s); h.tag = s; return h; }

typedef struct S8 { int a; short b; short c;} S8;
struct HS8 { S8 inner; int tag; };
static S8 make_S8(int s) { S8 v = { (s), (short)((s)+1), (short)((s)+2) }; return v; }
static int take_S8(S8 v) { return memcmp(&v, &( S8){ seed_sink, (short)(seed_sink+1), (short)(seed_sink+2) }, sizeof v) == 0; }
static S8 ret_comma_S8(int s) { return (seed_sink = s, make_S8(s)); }
static S8 ret_ternary_S8(int s) { return s ? make_S8(s) : make_S8(s + 100); }
static S8 ret_assign_S8(int s) { S8 d; return d = make_S8(s); }
static struct HS8 make_hS8(int s) { struct HS8 h; h.inner = make_S8(s); h.tag = s; return h; }

typedef struct S12 { int a; int b; int c;} S12;
struct HS12 { S12 inner; int tag; };
static S12 make_S12(int s) { S12 v = { (s), (s)+1, (s)+2 }; return v; }
static int take_S12(S12 v) { return memcmp(&v, &( S12){ seed_sink, seed_sink+1, seed_sink+2 }, sizeof v) == 0; }
static S12 ret_comma_S12(int s) { return (seed_sink = s, make_S12(s)); }
static S12 ret_ternary_S12(int s) { return s ? make_S12(s) : make_S12(s + 100); }
static S12 ret_assign_S12(int s) { S12 d; return d = make_S12(s); }
static struct HS12 make_hS12(int s) { struct HS12 h; h.inner = make_S12(s); h.tag = s; return h; }

typedef struct S20 { int a; int b; int c; int d; int e;} S20;
struct HS20 { S20 inner; int tag; };
static S20 make_S20(int s) { S20 v = { (s), (s)+1, (s)+2, (s)+3, (s)+4 }; return v; }
static int take_S20(S20 v) { return memcmp(&v, &( S20){ seed_sink, seed_sink+1, seed_sink+2, seed_sink+3, seed_sink+4 }, sizeof v) == 0; }
static S20 ret_comma_S20(int s) { return (seed_sink = s, make_S20(s)); }
static S20 ret_ternary_S20(int s) { return s ? make_S20(s) : make_S20(s + 100); }
static S20 ret_assign_S20(int s) { S20 d; return d = make_S20(s); }
static struct HS20 make_hS20(int s) { struct HS20 h; h.inner = make_S20(s); h.tag = s; return h; }

typedef struct F8 { float x; float y;} F8;
struct HF8 { F8 inner; int tag; };
static F8 make_F8(int s) { F8 v = { (float)(s) + 0.5f, (float)(s) + 1.5f }; return v; }
static int take_F8(F8 v) { return memcmp(&v, &( F8){ (float)seed_sink + 0.5f, (float)seed_sink + 1.5f }, sizeof v) == 0; }
static F8 ret_comma_F8(int s) { return (seed_sink = s, make_F8(s)); }
static F8 ret_ternary_F8(int s) { return s ? make_F8(s) : make_F8(s + 100); }
static F8 ret_assign_F8(int s) { F8 d; return d = make_F8(s); }
static struct HF8 make_hF8(int s) { struct HF8 h; h.inner = make_F8(s); h.tag = s; return h; }

typedef struct F16 { double x; double y;} F16;
struct HF16 { F16 inner; int tag; };
static F16 make_F16(int s) { F16 v = { (double)(s) + 0.25, (double)(s) + 1.25 }; return v; }
static int take_F16(F16 v) { return memcmp(&v, &( F16){ (double)seed_sink + 0.25, (double)seed_sink + 1.25 }, sizeof v) == 0; }
static F16 ret_comma_F16(int s) { return (seed_sink = s, make_F16(s)); }
static F16 ret_ternary_F16(int s) { return s ? make_F16(s) : make_F16(s + 100); }
static F16 ret_assign_F16(int s) { F16 d; return d = make_F16(s); }
static struct HF16 make_hF16(int s) { struct HF16 h; h.inner = make_F16(s); h.tag = s; return h; }

typedef struct M12 { int a; float f; int b;} M12;
struct HM12 { M12 inner; int tag; };
static M12 make_M12(int s) { M12 v = { (s), (float)(s) + 0.5f, (s)+2 }; return v; }
static int take_M12(M12 v) { return memcmp(&v, &( M12){ seed_sink, (float)seed_sink + 0.5f, seed_sink+2 }, sizeof v) == 0; }
static M12 ret_comma_M12(int s) { return (seed_sink = s, make_M12(s)); }
static M12 ret_ternary_M12(int s) { return s ? make_M12(s) : make_M12(s + 100); }
static M12 ret_assign_M12(int s) { M12 d; return d = make_M12(s); }
static struct HM12 make_hM12(int s) { struct HM12 h; h.inner = make_M12(s); h.tag = s; return h; }

typedef struct M24 { double d; int a; float f; long l;} M24;
struct HM24 { M24 inner; int tag; };
static M24 make_M24(int s) { M24 v = { (double)(s) + 0.25, (s)+1, (float)(s) + 2.5f, (long)(s)+3 }; return v; }
static int take_M24(M24 v) { return memcmp(&v, &( M24){ (double)seed_sink + 0.25, seed_sink+1, (float)seed_sink + 2.5f, (long)seed_sink+3 }, sizeof v) == 0; }
static M24 ret_comma_M24(int s) { return (seed_sink = s, make_M24(s)); }
static M24 ret_ternary_M24(int s) { return s ? make_M24(s) : make_M24(s + 100); }
static M24 ret_assign_M24(int s) { M24 d; return d = make_M24(s); }
static struct HM24 make_hM24(int s) { struct HM24 h; h.inner = make_M24(s); h.tag = s; return h; }

typedef union U16 { long l[2]; double d[2]; int i[4];} U16;
struct HU16 { U16 inner; int tag; };
static U16 make_U16(int s) { U16 v = { .i = { (s), (s)+1, (s)+2, (s)+3 } }; return v; }
static int take_U16(U16 v) { return memcmp(&v, &( U16){ .i = { seed_sink, seed_sink+1, seed_sink+2, seed_sink+3 } }, sizeof v) == 0; }
static U16 ret_comma_U16(int s) { return (seed_sink = s, make_U16(s)); }
static U16 ret_ternary_U16(int s) { return s ? make_U16(s) : make_U16(s + 100); }
static U16 ret_assign_U16(int s) { U16 d; return d = make_U16(s); }
static struct HU16 make_hU16(int s) { struct HU16 h; h.inner = make_U16(s); h.tag = s; return h; }


/* Extra producer shapes: globals/externs, function-pointer results,
 * nested holders, va_arg, packed/bitfield/wide-leaf members, compound
 * literal deref/index, _Generic, nested-function capture. */
static S12 g12;
extern S12 ext12;
S12 ext12;
static S12 (*fp12)(int) = make_S12;
static int va_repr_sum(int n, ...) {
    va_list ap; va_start(ap, n); int t = 0;
    S12 a = va_arg(ap, S12); t += a.a + a.b + a.c;
    S20 b = va_arg(ap, S20); t += b.a + b.e;
    F16 f = va_arg(ap, F16); t += (int)f.x + (int)f.y;
    va_end(ap); return t;
}
typedef struct { int arr[3]; int tag; } ArrM;
typedef struct { unsigned a:5; unsigned b:11; int c; } BF;
typedef struct __attribute__((packed)) { char c; int a; short b; } Packed;
typedef struct { long double d; int a; } LD;
typedef struct { double _Complex z; int a; } Cx;
typedef struct { __int128 v; int a; } I128;

int main(void) {
    int s = 3;
    { /* S4 */
        S4 v = make_S4(s), e = v, d, d2, other = make_S4(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "S4 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 comma");
        d = (make_S4(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 comma-call-left");
        d = ({ S4 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 ternary");
        d = !s ? other : make_S4(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 ternary-call");
        d = s ? (S4){ s } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 ternary-compound");
        d = (S4){ s }; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 compound");
        { S4 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S4 brace-elem"); }
        { S4 arr[2] = { other, make_S4(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S4 brace-call"); }
        { S4 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S4 brace-ternary"); }
        { struct HS4 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "S4 brace-member"); }
        CHECK(take_S4(v), "S4 arg");
        CHECK(take_S4(make_S4(s)), "S4 arg-call");
        CHECK(take_S4(s ? v : other), "S4 arg-ternary");
        CHECK(take_S4((seed_sink = s, v)), "S4 arg-comma");
        CHECK(take_S4((S4){ s }), "S4 arg-compound");
        d = make_S4(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 result");
        CHECK(make_S4(s).a == e.a, "S4 result-member");
        d = ret_comma_S4(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 ret-comma");
        d = ret_ternary_S4(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 ret-ternary");
        d = ret_assign_S4(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S4 ret-assign");
        { struct HS4 h = make_hS4(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 member"); }
        d = make_hS4(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 result-inner");
        CHECK((s ? make_hS4(s) : make_hS4(s+100)).inner.a == e.a, "S4 ternary-inner-member");
        { struct HS4 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "S4 member-chained"); }
        { S4 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 deref"); }
        { S4 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "S4 index"); }
        CHECK((d = v).a == e.a, "S4 assign-member");
        CHECK((s ? v : other).a == e.a, "S4 ternary-member");
        CHECK(({ S4 t = v; t; }).a == e.a, "S4 stmt-member");
    }
    { /* S8 */
        S8 v = make_S8(s), e = v, d, d2, other = make_S8(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "S8 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 comma");
        d = (make_S8(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 comma-call-left");
        d = ({ S8 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 ternary");
        d = !s ? other : make_S8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 ternary-call");
        d = s ? (S8){ s, (short)(s+1), (short)(s+2) } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 ternary-compound");
        d = (S8){ s, (short)(s+1), (short)(s+2) }; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 compound");
        { S8 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S8 brace-elem"); }
        { S8 arr[2] = { other, make_S8(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S8 brace-call"); }
        { S8 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S8 brace-ternary"); }
        { struct HS8 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "S8 brace-member"); }
        CHECK(take_S8(v), "S8 arg");
        CHECK(take_S8(make_S8(s)), "S8 arg-call");
        CHECK(take_S8(s ? v : other), "S8 arg-ternary");
        CHECK(take_S8((seed_sink = s, v)), "S8 arg-comma");
        CHECK(take_S8((S8){ s, (short)(s+1), (short)(s+2) }), "S8 arg-compound");
        d = make_S8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 result");
        CHECK(make_S8(s).a == e.a, "S8 result-member");
        d = ret_comma_S8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 ret-comma");
        d = ret_ternary_S8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 ret-ternary");
        d = ret_assign_S8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S8 ret-assign");
        { struct HS8 h = make_hS8(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 member"); }
        d = make_hS8(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 result-inner");
        CHECK((s ? make_hS8(s) : make_hS8(s+100)).inner.a == e.a, "S8 ternary-inner-member");
        { struct HS8 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "S8 member-chained"); }
        { S8 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 deref"); }
        { S8 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "S8 index"); }
        CHECK((d = v).a == e.a, "S8 assign-member");
        CHECK((s ? v : other).a == e.a, "S8 ternary-member");
        CHECK(({ S8 t = v; t; }).a == e.a, "S8 stmt-member");
    }
    { /* S12 */
        S12 v = make_S12(s), e = v, d, d2, other = make_S12(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "S12 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 comma");
        d = (make_S12(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 comma-call-left");
        d = ({ S12 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 ternary");
        d = !s ? other : make_S12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 ternary-call");
        d = s ? (S12){ s, s+1, s+2 } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 ternary-compound");
        d = (S12){ s, s+1, s+2 }; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 compound");
        { S12 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S12 brace-elem"); }
        { S12 arr[2] = { other, make_S12(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S12 brace-call"); }
        { S12 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S12 brace-ternary"); }
        { struct HS12 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "S12 brace-member"); }
        CHECK(take_S12(v), "S12 arg");
        CHECK(take_S12(make_S12(s)), "S12 arg-call");
        CHECK(take_S12(s ? v : other), "S12 arg-ternary");
        CHECK(take_S12((seed_sink = s, v)), "S12 arg-comma");
        CHECK(take_S12((S12){ s, s+1, s+2 }), "S12 arg-compound");
        d = make_S12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 result");
        CHECK(make_S12(s).a == e.a, "S12 result-member");
        d = ret_comma_S12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 ret-comma");
        d = ret_ternary_S12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 ret-ternary");
        d = ret_assign_S12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S12 ret-assign");
        { struct HS12 h = make_hS12(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 member"); }
        d = make_hS12(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 result-inner");
        CHECK((s ? make_hS12(s) : make_hS12(s+100)).inner.a == e.a, "S12 ternary-inner-member");
        { struct HS12 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "S12 member-chained"); }
        { S12 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 deref"); }
        { S12 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "S12 index"); }
        CHECK((d = v).a == e.a, "S12 assign-member");
        CHECK((s ? v : other).a == e.a, "S12 ternary-member");
        CHECK(({ S12 t = v; t; }).a == e.a, "S12 stmt-member");
    }
    { /* S20 */
        S20 v = make_S20(s), e = v, d, d2, other = make_S20(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "S20 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 comma");
        d = (make_S20(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 comma-call-left");
        d = ({ S20 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 ternary");
        d = !s ? other : make_S20(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 ternary-call");
        d = s ? (S20){ s, s+1, s+2, s+3, s+4 } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 ternary-compound");
        d = (S20){ s, s+1, s+2, s+3, s+4 }; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 compound");
        { S20 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S20 brace-elem"); }
        { S20 arr[2] = { other, make_S20(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S20 brace-call"); }
        { S20 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "S20 brace-ternary"); }
        { struct HS20 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "S20 brace-member"); }
        CHECK(take_S20(v), "S20 arg");
        CHECK(take_S20(make_S20(s)), "S20 arg-call");
        CHECK(take_S20(s ? v : other), "S20 arg-ternary");
        CHECK(take_S20((seed_sink = s, v)), "S20 arg-comma");
        CHECK(take_S20((S20){ s, s+1, s+2, s+3, s+4 }), "S20 arg-compound");
        d = make_S20(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 result");
        CHECK(make_S20(s).a == e.a, "S20 result-member");
        d = ret_comma_S20(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 ret-comma");
        d = ret_ternary_S20(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 ret-ternary");
        d = ret_assign_S20(s); CHECK(memcmp(&d,&e,sizeof d)==0, "S20 ret-assign");
        { struct HS20 h = make_hS20(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 member"); }
        d = make_hS20(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 result-inner");
        CHECK((s ? make_hS20(s) : make_hS20(s+100)).inner.a == e.a, "S20 ternary-inner-member");
        { struct HS20 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "S20 member-chained"); }
        { S20 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 deref"); }
        { S20 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "S20 index"); }
        CHECK((d = v).a == e.a, "S20 assign-member");
        CHECK((s ? v : other).a == e.a, "S20 ternary-member");
        CHECK(({ S20 t = v; t; }).a == e.a, "S20 stmt-member");
    }
    { /* F8 */
        F8 v = make_F8(s), e = v, d, d2, other = make_F8(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "F8 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 comma");
        d = (make_F8(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 comma-call-left");
        d = ({ F8 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 ternary");
        d = !s ? other : make_F8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 ternary-call");
        d = s ? (F8){ (float)s + 0.5f, (float)s + 1.5f } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 ternary-compound");
        d = (F8){ (float)s + 0.5f, (float)s + 1.5f }; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 compound");
        { F8 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "F8 brace-elem"); }
        { F8 arr[2] = { other, make_F8(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "F8 brace-call"); }
        { F8 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "F8 brace-ternary"); }
        { struct HF8 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "F8 brace-member"); }
        CHECK(take_F8(v), "F8 arg");
        CHECK(take_F8(make_F8(s)), "F8 arg-call");
        CHECK(take_F8(s ? v : other), "F8 arg-ternary");
        CHECK(take_F8((seed_sink = s, v)), "F8 arg-comma");
        CHECK(take_F8((F8){ (float)s + 0.5f, (float)s + 1.5f }), "F8 arg-compound");
        d = make_F8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 result");
        CHECK(make_F8(s).x == e.x, "F8 result-member");
        d = ret_comma_F8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 ret-comma");
        d = ret_ternary_F8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 ret-ternary");
        d = ret_assign_F8(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F8 ret-assign");
        { struct HF8 h = make_hF8(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 member"); }
        d = make_hF8(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 result-inner");
        CHECK((s ? make_hF8(s) : make_hF8(s+100)).inner.x == e.x, "F8 ternary-inner-member");
        { struct HF8 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "F8 member-chained"); }
        { F8 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 deref"); }
        { F8 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "F8 index"); }
        CHECK((d = v).x == e.x, "F8 assign-member");
        CHECK((s ? v : other).x == e.x, "F8 ternary-member");
        CHECK(({ F8 t = v; t; }).x == e.x, "F8 stmt-member");
    }
    { /* F16 */
        F16 v = make_F16(s), e = v, d, d2, other = make_F16(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "F16 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 comma");
        d = (make_F16(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 comma-call-left");
        d = ({ F16 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 ternary");
        d = !s ? other : make_F16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 ternary-call");
        d = s ? (F16){ (double)s + 0.25, (double)s + 1.25 } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 ternary-compound");
        d = (F16){ (double)s + 0.25, (double)s + 1.25 }; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 compound");
        { F16 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "F16 brace-elem"); }
        { F16 arr[2] = { other, make_F16(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "F16 brace-call"); }
        { F16 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "F16 brace-ternary"); }
        { struct HF16 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "F16 brace-member"); }
        CHECK(take_F16(v), "F16 arg");
        CHECK(take_F16(make_F16(s)), "F16 arg-call");
        CHECK(take_F16(s ? v : other), "F16 arg-ternary");
        CHECK(take_F16((seed_sink = s, v)), "F16 arg-comma");
        CHECK(take_F16((F16){ (double)s + 0.25, (double)s + 1.25 }), "F16 arg-compound");
        d = make_F16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 result");
        CHECK(make_F16(s).x == e.x, "F16 result-member");
        d = ret_comma_F16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 ret-comma");
        d = ret_ternary_F16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 ret-ternary");
        d = ret_assign_F16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "F16 ret-assign");
        { struct HF16 h = make_hF16(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 member"); }
        d = make_hF16(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 result-inner");
        CHECK((s ? make_hF16(s) : make_hF16(s+100)).inner.x == e.x, "F16 ternary-inner-member");
        { struct HF16 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "F16 member-chained"); }
        { F16 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 deref"); }
        { F16 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "F16 index"); }
        CHECK((d = v).x == e.x, "F16 assign-member");
        CHECK((s ? v : other).x == e.x, "F16 ternary-member");
        CHECK(({ F16 t = v; t; }).x == e.x, "F16 stmt-member");
    }
    { /* M12 */
        M12 v = make_M12(s), e = v, d, d2, other = make_M12(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "M12 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 comma");
        d = (make_M12(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 comma-call-left");
        d = ({ M12 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 ternary");
        d = !s ? other : make_M12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 ternary-call");
        d = s ? (M12){ s, (float)s + 0.5f, s+2 } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 ternary-compound");
        d = (M12){ s, (float)s + 0.5f, s+2 }; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 compound");
        { M12 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "M12 brace-elem"); }
        { M12 arr[2] = { other, make_M12(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "M12 brace-call"); }
        { M12 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "M12 brace-ternary"); }
        { struct HM12 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "M12 brace-member"); }
        CHECK(take_M12(v), "M12 arg");
        CHECK(take_M12(make_M12(s)), "M12 arg-call");
        CHECK(take_M12(s ? v : other), "M12 arg-ternary");
        CHECK(take_M12((seed_sink = s, v)), "M12 arg-comma");
        CHECK(take_M12((M12){ s, (float)s + 0.5f, s+2 }), "M12 arg-compound");
        d = make_M12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 result");
        CHECK(make_M12(s).a == e.a, "M12 result-member");
        d = ret_comma_M12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 ret-comma");
        d = ret_ternary_M12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 ret-ternary");
        d = ret_assign_M12(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M12 ret-assign");
        { struct HM12 h = make_hM12(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 member"); }
        d = make_hM12(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 result-inner");
        CHECK((s ? make_hM12(s) : make_hM12(s+100)).inner.a == e.a, "M12 ternary-inner-member");
        { struct HM12 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "M12 member-chained"); }
        { M12 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 deref"); }
        { M12 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "M12 index"); }
        CHECK((d = v).a == e.a, "M12 assign-member");
        CHECK((s ? v : other).a == e.a, "M12 ternary-member");
        CHECK(({ M12 t = v; t; }).a == e.a, "M12 stmt-member");
    }
    { /* M24 */
        M24 v = make_M24(s), e = v, d, d2, other = make_M24(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "M24 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 comma");
        d = (make_M24(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 comma-call-left");
        d = ({ M24 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 ternary");
        d = !s ? other : make_M24(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 ternary-call");
        d = s ? (M24){ (double)s + 0.25, s+1, (float)s + 2.5f, (long)s+3 } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 ternary-compound");
        d = (M24){ (double)s + 0.25, s+1, (float)s + 2.5f, (long)s+3 }; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 compound");
        { M24 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "M24 brace-elem"); }
        { M24 arr[2] = { other, make_M24(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "M24 brace-call"); }
        { M24 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "M24 brace-ternary"); }
        { struct HM24 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "M24 brace-member"); }
        CHECK(take_M24(v), "M24 arg");
        CHECK(take_M24(make_M24(s)), "M24 arg-call");
        CHECK(take_M24(s ? v : other), "M24 arg-ternary");
        CHECK(take_M24((seed_sink = s, v)), "M24 arg-comma");
        CHECK(take_M24((M24){ (double)s + 0.25, s+1, (float)s + 2.5f, (long)s+3 }), "M24 arg-compound");
        d = make_M24(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 result");
        CHECK(make_M24(s).a == e.a, "M24 result-member");
        d = ret_comma_M24(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 ret-comma");
        d = ret_ternary_M24(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 ret-ternary");
        d = ret_assign_M24(s); CHECK(memcmp(&d,&e,sizeof d)==0, "M24 ret-assign");
        { struct HM24 h = make_hM24(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 member"); }
        d = make_hM24(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 result-inner");
        CHECK((s ? make_hM24(s) : make_hM24(s+100)).inner.a == e.a, "M24 ternary-inner-member");
        { struct HM24 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "M24 member-chained"); }
        { M24 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 deref"); }
        { M24 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "M24 index"); }
        CHECK((d = v).a == e.a, "M24 assign-member");
        CHECK((s ? v : other).a == e.a, "M24 ternary-member");
        CHECK(({ M24 t = v; t; }).a == e.a, "M24 stmt-member");
    }
    { /* U16 */
        U16 v = make_U16(s), e = v, d, d2, other = make_U16(s + 100);
        seed_sink = s;
        d = v; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 assign");
        d2 = d = v; CHECK(memcmp(&d2,&e,sizeof d)==0 && memcmp(&d,&e,sizeof d)==0, "U16 chained");
        d = (seed_sink = s, v); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 comma");
        d = (make_U16(s + 100), v); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 comma-call-left");
        d = ({ U16 t = v; t; }); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 stmt-expr");
        d = s ? v : other; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 ternary");
        d = !s ? other : make_U16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 ternary-call");
        d = s ? (U16){ .i = { s, s+1, s+2, s+3 } } : other; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 ternary-compound");
        d = (U16){ .i = { s, s+1, s+2, s+3 } }; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 compound");
        { U16 arr[2] = { other, v }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "U16 brace-elem"); }
        { U16 arr[2] = { other, make_U16(s) }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "U16 brace-call"); }
        { U16 arr[2] = { other, s ? v : other }; CHECK(memcmp(&arr[1],&e,sizeof d)==0, "U16 brace-ternary"); }
        { struct HU16 h = { v, 7 }; CHECK(memcmp(&h.inner,&e,sizeof d)==0 && h.tag==7, "U16 brace-member"); }
        CHECK(take_U16(v), "U16 arg");
        CHECK(take_U16(make_U16(s)), "U16 arg-call");
        CHECK(take_U16(s ? v : other), "U16 arg-ternary");
        CHECK(take_U16((seed_sink = s, v)), "U16 arg-comma");
        CHECK(take_U16((U16){ .i = { s, s+1, s+2, s+3 } }), "U16 arg-compound");
        d = make_U16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 result");
        CHECK(make_U16(s).i[0] == e.i[0], "U16 result-member");
        d = ret_comma_U16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 ret-comma");
        d = ret_ternary_U16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 ret-ternary");
        d = ret_assign_U16(s); CHECK(memcmp(&d,&e,sizeof d)==0, "U16 ret-assign");
        { struct HU16 h = make_hU16(s); d = h.inner; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 member"); }
        d = make_hU16(s).inner; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 result-inner");
        CHECK((s ? make_hU16(s) : make_hU16(s+100)).inner.i[0] == e.i[0], "U16 ternary-inner-member");
        { struct HU16 h, h2; h2.inner = h.inner = v; CHECK(memcmp(&h2.inner,&e,sizeof d)==0, "U16 member-chained"); }
        { U16 *p = &v; d = *p; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 deref"); }
        { U16 arr[2]; arr[0]=other; arr[1]=v; d = arr[s-2]; CHECK(memcmp(&d,&e,sizeof d)==0, "U16 index"); }
        CHECK((d = v).i[0] == e.i[0], "U16 assign-member");
        CHECK((s ? v : other).i[0] == e.i[0], "U16 ternary-member");
        CHECK(({ U16 t = v; t; }).i[0] == e.i[0], "U16 stmt-member");
    }

    { /* extra shapes */
        int s2 = s;
        S12 e = make_S12(s2), d, other = make_S12(s2 + 100);
        g12 = e; ext12 = e; seed_sink = s2;
        d = g12; CHECK(memcmp(&d,&e,sizeof d)==0, "global");
        d = ext12; CHECK(memcmp(&d,&e,sizeof d)==0, "extern");
        CHECK(take_S12(g12), "global-arg");
        d = s2 ? g12 : other; CHECK(memcmp(&d,&e,sizeof d)==0, "ternary-global");
        d = fp12(s2); CHECK(memcmp(&d,&e,sizeof d)==0, "fp-result");
        CHECK(fp12(s2).b == e.b, "fp-member");
        CHECK(take_S12(d = e), "assign-arg");
        { S12 arr[2] = { other, d = e };
          CHECK(memcmp(&arr[1],&e,sizeof e)==0, "assign-brace"); }
        d = (d = other, e); CHECK(memcmp(&d,&e,sizeof d)==0, "comma-assign");
        { static S12 sl; sl = e; d = sl;
          CHECK(memcmp(&d,&e,sizeof d)==0, "static-local"); }
        { struct HS20 holder; holder.inner = make_S20(s2); holder.tag = 9;
          struct HS20 h2 = holder;
          CHECK(h2.inner.e == s2 + 4 && h2.tag == 9, "nested-holder"); }
        { int want = (s2+s2+1+s2+2) + (s2+s2+4) + (s2+s2+1);
          CHECK(va_repr_sum(3, e, make_S20(s2), make_F16(s2)) == want,
                "va-arg"); }
        { ArrM am = {{s2,s2+1,s2+2},7}, am2 = s2 ? am : (ArrM){{0,0,0},0};
          CHECK(am2.arr[2]==s2+2 && am2.tag==7, "array-member-ternary"); }
        { BF bf = {3,17,s2}, bf2 = s2 ? bf : (BF){0,0,0};
          CHECK(bf2.a==3 && bf2.b==17 && bf2.c==s2, "bitfield-ternary"); }
        { Packed pk = {'x',s2+10,4}, pk2 = s2 ? pk : (Packed){0,0,0};
          CHECK(pk2.c=='x' && pk2.a==s2+10 && pk2.b==4, "packed-ternary"); }
        { LD ld = {s2+0.5L,s2}, ld2 = s2 ? ld : (LD){0,0};
          CHECK(ld2.d==s2+0.5L && ld2.a==s2, "long-double-ternary"); }
        { Cx cx = {s2+1.0i,s2}, cx2 = s2 ? cx : (Cx){0,0};
          CHECK(__real__ cx2.z==s2 && __imag__ cx2.z==1.0 && cx2.a==s2,
                "complex-ternary"); }
        { I128 i1 = {(__int128)s2*1000000,s2}, i2 = s2 ? i1 : (I128){0,0};
          CHECK(i2.v==(__int128)s2*1000000 && i2.a==s2, "int128-ternary"); }
        d = *(S12[]){e}; CHECK(memcmp(&d,&e,sizeof d)==0, "clit-deref");
        d = ((S12[]){other,e})[s2-2];
        CHECK(memcmp(&d,&e,sizeof d)==0, "clit-index");
        d = _Generic(e, S12: e, default: other);
        CHECK(memcmp(&d,&e,sizeof d)==0, "generic");
        { S12 cap = e;
          S12 nested(void) { return cap; }
          d = nested(); CHECK(memcmp(&d,&e,sizeof d)==0, "nested-capture");
          CHECK(nested().b == e.b, "nested-member"); }
    }
    if (failures) { printf("joint12_repr_corpus: %d failures\n", failures); return 1; }
    printf("joint12_repr_corpus: PASS\n");
    return 0;
}
