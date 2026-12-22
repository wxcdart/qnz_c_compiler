/* Sprint 976: TLS initializer widths - _Complex float parts,
 * _Float16/__bf16 bit patterns (incl. negative zero). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

_Thread_local float _Complex tc = 1.5f + 2.5f * 1.0fi;
_Thread_local int _Complex tci = 3 + 4i;
_Thread_local _Float16 th = 1.5;
_Thread_local _Float16 thn = -0.0;
_Thread_local __bf16 tb = 1.5f;
_Thread_local __bf16 tbn = -0.0f;

int main(void) {
    uint16_t a, b, d, e;
    memcpy(&a, &th, 2);
    memcpy(&b, &thn, 2);
    memcpy(&d, &tb, 2);
    memcpy(&e, &tbn, 2);
    int ok = __real__ tc == 1.5f && __imag__ tc == 2.5f &&
             __real__ tci == 3 && __imag__ tci == 4 &&
             a == 0x3e00 && b == 0x8000 && d == 0x3fc0 && e == 0x8000;
    tc += 1.0f;
    th += 0.5;
    ok = ok && __real__ tc == 2.5f && (double)th == 2.0;
    printf("tls-init-widths %s\n", ok ? "ok" : "BAD");
    return ok ? 0 : 1;
}
