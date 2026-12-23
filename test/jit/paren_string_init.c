#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Sprint 1043 (OpenSSL OSSL_PARAM_DEFN): a parenthesized string
 * literal in a static initializer must emit a rodata relocation, not
 * bake the compiler process's interned-string host address. */
typedef struct {
    const char *key;
    uint32_t data_type;
    void *data;
    size_t data_size;
    size_t return_size;
} Param;

#define PARAM_DEFN(key, type, addr, sz) { (key), (type), (addr), (sz), (size_t)-1 }
static const Param table[] = {
    PARAM_DEFN("blocksize", 2, NULL, sizeof(size_t)),
    PARAM_DEFN("size", 2, NULL, sizeof(size_t)),
    { NULL, 0, NULL, 0, 0 }
};
static const char *scalar = ("world");
static const char *arr[] = { ("one"), "two" };
static const char buf[] = ("buf");

int main(void) {
    int ok = strcmp(table[0].key, "blocksize") == 0 &&
             strcmp(table[1].key, "size") == 0 &&
             table[0].data_type == 2 && table[2].key == NULL &&
             strcmp(scalar, "world") == 0 &&
             strcmp(arr[0], "one") == 0 && strcmp(arr[1], "two") == 0 &&
             strcmp(buf, "buf") == 0;
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
