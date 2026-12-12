#include <stdio.h>
#include <stddef.h>
#include <complex.h>
struct S{ char c; _Atomic _Complex double x; };
struct T{ char c; _Complex double x; };
int main(void){
 printf("acdbl size=%zu align=%zu off=%zu\n", sizeof(_Atomic _Complex double), _Alignof(_Atomic _Complex double), offsetof(struct S,x));
 printf("cdbl  size=%zu align=%zu off=%zu\n", sizeof(_Complex double), _Alignof(_Complex double), offsetof(struct T,x));
 printf("adbl  size=%zu align=%zu\n", sizeof(_Atomic double), _Alignof(_Atomic double));
 printf("acflt size=%zu align=%zu\n", sizeof(_Atomic _Complex float), _Alignof(_Atomic _Complex float));
 printf("acld  size=%zu align=%zu\n", sizeof(_Atomic _Complex long double), _Alignof(_Atomic _Complex long double));
 return 0;
}
