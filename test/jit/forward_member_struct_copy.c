/* Compile with the same extension header order as the RV32 backend. */
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"

extern const ZeroCCISABackend self_host_backend;
static ZeroCCBackendSIMD128 copy;
static int calls;

static size_t patch_branch(ZeroCCCompiler *c, size_t off, size_t target) {
    (void)c;
    calls = (int)(target - off);
    return target;
}

static ZeroCCBackendSIMD128 source = {.patch_jmp = patch_branch};
const ZeroCCISABackend self_host_backend = {.simd128 = &source};

int main(void) {
    copy = *self_host_backend.simd128;
    return copy.patch_jmp(0, 2, 7) != 7 || calls != 5;
}
