_Thread_local int ti = 111;
_Thread_local double td = -2.5;
int tls_get_ti(void) { return ti; }
void tls_bump(void) { ti += 1; td *= 2.0; }
int *tls_addr_ti(void) { return &ti; }
