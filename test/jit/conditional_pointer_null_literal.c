/* SQLite sqlite3_malloc: the conditional has pointer type even when
 * the first arm is a plain integer zero. Never dereference a bad value. */
static int *saved;
static int calls;
static int *identity(int n) { calls += n; return saved; }

int *direct(int n) { return n <= 0 ? 0 : identity(n); }

int *assigned(int n) {
    int *result;
    result = n <= 0 ? 0UL : identity(n);
    return result;
}

int *initialized(int n) {
    int *result = n <= 0 ? (0) : identity(n);
    return result;
}

int main(void) {
    int local = 42;
    int n = 1;
    saved = &local;
    if (sizeof(n <= 0 ? (0U) : identity(n)) != sizeof(int *) ||
        sizeof(n > 0 ? identity(n) : 0) != sizeof(int *) || calls) return 1;
    if (direct(1) != &local || assigned(2) != &local || initialized(3) != &local) return 2;
    if (direct(0) || assigned(0) || initialized(0) || calls != 6) return 3;
    return (n ? saved : 0) != &local;
}
