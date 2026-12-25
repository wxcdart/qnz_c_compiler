/* Sprint 1242: configured musl may fill the entire Linux calendar record. */
#if defined(__linux__)
#include <stddef.h>
#include <time.h>

_Static_assert(offsetof(struct tm, tm_isdst) == 32, "standard tm fields");
#if __SIZEOF_POINTER__ == 8
_Static_assert(sizeof(struct tm) == 56 && _Alignof(struct tm) == 8, "Linux LP64 tm");
_Static_assert(offsetof(struct tm, __tm_gmtoff) == 40 && offsetof(struct tm, __tm_zone) == 48,
               "LP64 calendar extension slots");
#else
_Static_assert(sizeof(struct tm) == 44 && _Alignof(struct tm) == 4, "Linux ILP32 tm");
_Static_assert(offsetof(struct tm, __tm_gmtoff) == 36 && offsetof(struct tm, __tm_zone) == 40,
               "ILP32 calendar extension slots");
#endif
_Static_assert(_Generic(((struct tm *)0)->__tm_gmtoff, long: 1, default: 0), "tm offset type");
/* Not _Generic: ZeroCC does not yet match plain-char member types there. */
_Static_assert(sizeof(((struct tm *)0)->__tm_zone) == sizeof(char *) &&
               sizeof(*((struct tm *)0)->__tm_zone) == 1, "tm zone width");
#ifdef ZEROCC_TM_PUBLIC
_Static_assert(offsetof(struct tm, tm_gmtoff) == offsetof(struct tm, __tm_gmtoff) &&
               offsetof(struct tm, tm_zone) == offsetof(struct tm, __tm_zone), "visible members");
#endif
#endif

#if defined(__linux__) && defined(ZEROCC_TM_RUNTIME)
struct guarded_tm {
    unsigned char before[16];
    struct tm value;
    unsigned char after[16];
};
_Static_assert(offsetof(struct guarded_tm, after) == 16 + sizeof(struct tm), "adjacent guard");

static int run(int local) {
    struct guarded_tm out;
    const time_t sample = 2210000000LL; /* 2040-01-12 16:53:20 UTC */
    for (unsigned i = 0; i < sizeof(out.before); i++) {
        out.before[i] = 0xa5;
        out.after[i] = 0x5a;
    }
    struct tm *result = local ? localtime_r(&sample, &out.value) : gmtime_r(&sample, &out.value);
    if (result != &out.value) return 1;
    for (unsigned i = 0; i < sizeof(out.before); i++) {
        if (out.before[i] != 0xa5 || out.after[i] != 0x5a) return 2;
    }
    if (result->tm_year != 140 || result->tm_mon != 0 || result->tm_mday != 12 ||
        result->tm_hour != 16 || result->tm_min != 53 || result->tm_sec != 20) return 3;
    if (result->__tm_gmtoff || !result->__tm_zone) return 4;
    const char *zone = result->__tm_zone;
    if (zone[0] != 'U' || zone[1] != 'T' || zone[2] != 'C' || zone[3]) return 5;
    return 0;
}

int main(void) {
    int utc = run(0), local = run(1);
    if (utc) return 10 + utc;
    return local ? 20 + local : 0;
}
#else
int main(void) { return 0; }
#endif
