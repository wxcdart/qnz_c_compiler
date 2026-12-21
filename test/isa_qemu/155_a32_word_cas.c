/* Sprint 922: the standalone word CAS that overwrote the replacement.
 * isa-skip: x86_64 aarch64 riscv32 riscv64
 */
int lock, data;
int main(void) {
    int ex = 0;
    if (!__atomic_compare_exchange_n(&lock, &ex, 1, 0, 5, 5) || lock != 1 || ex != 0) return 1;
    __atomic_store_n(&lock, 0, 3);
    if (lock != 0) return 2;
    ex = 1;
    if (__atomic_compare_exchange_n(&lock, &ex, 3, 0, 5, 5) || lock != 0 || ex != 0) return 3;
    return 0;
}
