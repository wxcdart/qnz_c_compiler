/* Inner data-pointer qualifiers and nested function-parameter qualifiers
 * must not qualify the assignable struct/union member itself. */
static const char * const messages[] = { "ok" };
struct Tables { const char * const *left, * const *right; };
union Choice { const char * const *pointer; int tag; };
struct Vfs {
    void (*(*lookup)(struct Vfs *, void *, const char *))(void);
};

static unsigned hit;
static void target(void) { hit++; }
static void (*lookup(struct Vfs *vfs, void *handle, const char *name))(void) {
    (void)vfs;
    (void)handle;
    return name[0] == 'o' ? target : 0;
}

int main(void) {
    struct Tables tables = {0};
    union Choice choice = {0};
    struct Vfs vfs = {0};
    tables.left = messages;
    tables.right = messages;
    choice.pointer = messages;
    vfs.lookup = lookup;
    void (*result)(void) = vfs.lookup(&vfs, 0, "ok");
    if (!result) return 1;
    result();
    return tables.left[0][0] != 'o' || tables.right[0][1] != 'k' ||
           choice.pointer[0][0] != 'o' || hit != 1;
}
