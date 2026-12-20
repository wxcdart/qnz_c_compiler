/* No imports or CRT. Called from the Windows SDK test harness. */
typedef int (*visit_fn)(void *);

__declspec(dllexport) int zc_unwind_fixed(visit_fn inspect, void *ctx) {
    volatile int value = 31;
    return value + inspect(ctx);
}

__declspec(dllexport) int zc_unwind_fp(visit_fn inspect, void *ctx) {
    volatile double data[4] = {1.25, 2.5, 3.75, 4.0};
    double result = (data[0] + data[1]) * (data[2] + data[3]);
    return (int)result + inspect(ctx);
}

__declspec(dllexport) int zc_unwind_large(visit_fn inspect, void *ctx) {
    volatile unsigned char slots[100000];
    slots[99999] = 57;
    slots[0] = 6;
    int seen = inspect(ctx);
    return seen + slots[0] + slots[99999];
}

__declspec(dllexport) int zc_unwind_aligned(visit_fn inspect, void *ctx) {
    _Alignas(256) volatile unsigned char data[256];
    if ((unsigned long long)&data[0] & 255) return -4;
    data[0] = 33;
    data[255] = 32;
    int seen = inspect(ctx);
    return seen + data[0] + data[255];
}

__declspec(dllexport) int zc_unwind_dynamic(visit_fn inspect, void *ctx) {
    volatile int count = 50000;
    volatile unsigned char data[count];
    data[0] = 41;
    data[count - 1] = 27;
    int seen = inspect(ctx);
    return seen + data[0] + data[count - 1];
}

__declspec(dllexport) int zc_unwind_frame_address(visit_fn inspect, void *ctx) {
    volatile unsigned char slots[640];
    slots[0] = 33;
    slots[639] = 39;
    if (!__builtin_frame_address(0) || !__builtin_return_address(0)) return -8;
    int seen = inspect(ctx);
    return seen + slots[0] + slots[639];
}
