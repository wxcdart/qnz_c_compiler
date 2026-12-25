/* Keep the fork caller separate from the explicit RTABI register probe. */
#ifdef ZC_TEST_FORK_ONLY
#include <sys/wait.h>
#include <unistd.h>

int main(void) {
    int fd[2];
    if (pipe(fd) != 0) return 1;
    pid_t child = fork();
    if (child < 0) return 2;
    if (child == 0) {
        close(fd[0]);
        _exit(write(fd[1], "F", 1) == 1 ? 37 : 3);
    }
    close(fd[1]);
    char marker = 0;
    ssize_t count = read(fd[0], &marker, 1);
    close(fd[0]);
    int status = 0;
    if (waitpid(child, &status, 0) != child) return 4;
    if (count != 1 || marker != 'F') return 5;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 37) return 6;
    return 0;
}
#else
#include <stddef.h>
#include <stdint.h>

struct operands {
    uint64_t numerator, denominator;
    uint32_t expected[4];
};

static const struct operands vectors[] = {
#include "div_vectors.h"
};

/* Use raw bits so neither test nor oracle invokes C signed-overflow UB. */
extern void call_ldivmod(uint64_t n, uint64_t d, uint32_t result[4]);

#ifdef ZC_TEST_DIV0_OVERRIDE
static uint64_t hook_arg;
static unsigned hook_calls;

int64_t __aeabi_ldiv0(int64_t value) {
    hook_arg = (uint64_t)value;
    ++hook_calls;
    return 0x1020304050607080LL;
}
#endif

static int check_pair(const struct operands *p) {
    uint32_t result[4];
    call_ldivmod(p->numerator, p->denominator, result);
    for (size_t i = 0; i < 4; ++i) {
        if (result[i] != p->expected[i]) return 0;
    }
    return 1;
}

int main(void) {
    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); ++i) {
        if (!check_pair(&vectors[i])) return 7;
    }
#ifndef ZC_TEST_FALLBACK
    static const struct operands overflow = {
        0x8000000000000000ULL, 0xffffffffffffffffULL, {0, 0x80000000U, 0, 0}
    };
    if (!check_pair(&overflow)) return 8;
#ifdef ZC_TEST_DIV0_OVERRIDE
    static const uint64_t limits[] = {0, 0x7fffffffffffffffULL, 0x8000000000000000ULL};
    static const struct operands zeros[] = {
        {0, 0, {0x50607080U, 0x10203040U, 0, 0}},
        {0x100000000ULL, 0, {0x50607080U, 0x10203040U, 0, 1}},
        {0x8000000000000001ULL, 0, {0x50607080U, 0x10203040U, 1, 0x80000000U}},
    };
#else
    static const struct operands zeros[] = {
        {0, 0, {0, 0, 0, 0}},
        {0x100000000ULL, 0, {0xffffffffU, 0x7fffffffU, 0, 1}},
        {0x8000000000000001ULL, 0, {0, 0x80000000U, 1, 0x80000000U}},
    };
#endif
    for (size_t i = 0; i < sizeof(zeros) / sizeof(zeros[0]); ++i) {
        if (!check_pair(&zeros[i])) return 9;
#ifdef ZC_TEST_DIV0_OVERRIDE
        if (hook_arg != limits[i] || hook_calls != i + 1) return 10;
#endif
    }
#endif
    return 0;
}
#endif
