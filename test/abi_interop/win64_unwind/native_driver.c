/* The foreign loader checks return values only. This harness uses the
 * platform unwinder while the tested ZeroCC frame is actually live. */
#include <windows.h>
#include <stdio.h>

DWORD64 expected_rip, expected_rsp;
typedef int (*visit_fn)(void *);
typedef int (*entry_fn)(visit_fn, void *);
extern int call_candidate(entry_fn, visit_fn, void *);

struct visit {
    DWORD64 base, entry;
    int called, error;
};

static void print_failure(const struct visit *v, int error, const CONTEXT *ctx) {
    fprintf(stderr, "unwind error %d, module=%llx entry=%llx PC=%llx SP=%llx expected PC=%llx SP=%llx\n",
            error, v->base, v->entry, ctx->Rip, ctx->Rsp, expected_rip, expected_rsp);
}

static int fail(struct visit *v, int error, const CONTEXT *ctx) {
    v->error = error;
    print_failure(v, error, ctx);
    return -100 - error;
}

__declspec(noinline) static int check_frame(void *state) {
    struct visit *v = state;
    CONTEXT ctx;
    v->called += 1;
    RtlCaptureContext(&ctx);
    for (int i = 0; i < 12; ++i) {
        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(ctx.Rip, &image_base, NULL);
        if (!rf) return fail(v, 1, &ctx);
        int generated = image_base == v->base;
        if (generated && image_base + rf->BeginAddress != v->entry)
            return fail(v, 2, &ctx);
        PVOID data = NULL;
        DWORD64 establisher = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, ctx.Rip, rf,
                         &ctx, &data, &establisher, NULL);
        if (!generated) continue;
        if (ctx.Rip != expected_rip || ctx.Rsp != expected_rsp)
            return fail(v, 3, &ctx);
        if (ctx.Rbx != 0x123456789abcdef0ULL || ctx.R12 != 0x24728394a5b6c7d8ULL)
            return fail(v, 4, &ctx);
        if (ctx.Xmm6.Low != 0x102a45016c5340b5ULL ||
            (DWORD64)ctx.Xmm6.High != 0x7f0faffb002251deULL ||
            ctx.Xmm15.Low != 0x5a506f3ff681c28eULL ||
            (DWORD64)ctx.Xmm15.High != 0x761d959833b937c2ULL)
            return fail(v, 5, &ctx);
        return 17;
    }
    return fail(v, 6, &ctx);
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    static const struct { const char *name; int want; } cases[] = {
        {"zc_unwind_fixed", 48}, {"zc_unwind_fp", 46}, {"zc_unwind_large", 80},
        {"zc_unwind_aligned", 82}, {"zc_unwind_dynamic", 85}, {"zc_unwind_frame_address", 89},
    };
    for (int arg = 1; arg < argc; ++arg) {
        HMODULE mod = LoadLibraryA(argv[arg]);
        if (!mod) {
            fprintf(stderr, "LoadLibrary(%s) failed: %lu\n", argv[arg], GetLastError());
            return 3;
        }
        for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            FARPROC symbol = GetProcAddress(mod, cases[i].name);
            if (!symbol) return 4;
            struct visit v = {(DWORD64)(ULONG_PTR)mod, (DWORD64)(ULONG_PTR)symbol, 0, 0};
            int got = call_candidate((entry_fn)symbol, check_frame, &v);
            if (v.called != 1 || v.error || got != cases[i].want) {
                fprintf(stderr, "%s %s called=%d error=%d returned=%d expected=%d\n",
                        argv[arg], cases[i].name, v.called, v.error, got, cases[i].want);
                return 5;
            }
            printf("%s %s: Win64 unwind and nonvolatile state OK\n", argv[arg], cases[i].name);
        }
        FreeLibrary(mod);
    }
    return 0;
}
