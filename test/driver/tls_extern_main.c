/* Sprint 975: extern _Thread_local must alias the defining TU's TLS
 * slot (TPOFF), not read/write the link-time template copy. */
#include <stdio.h>
extern _Thread_local int ti;
extern _Thread_local double td;
int tls_get_ti(void);
void tls_bump(void);
int *tls_addr_ti(void);
int main(void) {
    int ok = ti == 111 && td == -2.5 && tls_get_ti() == 111 && &ti == tls_addr_ti();
    tls_bump();
    ok = ok && ti == 112 && td == -5.0 && tls_get_ti() == 112;
    ti = 333;
    ok = ok && tls_get_ti() == 333;
    printf("tls-extern %s\n", ok ? "ok" : "BAD");
    return ok ? 0 : 1;
}
