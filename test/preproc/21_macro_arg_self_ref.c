/* Sprint 781 (nginx ngx_process.c): musl signal.h defines
 * si_pid as __si_fields...si_pid. Passed through a function-like
 * macro argument (ngx_log_error_core), the self-referential residue
 * was re-expanded by the substituted-body rescan, producing
 * __si_fields...__si_fields...si_pid. The residue must stay blue. */
struct S { struct { struct { int si_pid; } __c; } __f; };
#define si_pid __f.__c.si_pid
#define LOG(x) g(x)
int g(int v) { return v; }
int main(void) {
    struct S s;
    s.si_pid = 42;
    if (LOG(s.si_pid) != 42) return 1;
    if (LOG(LOG(s.si_pid)) != 42) return 2;
    return 0;
}
