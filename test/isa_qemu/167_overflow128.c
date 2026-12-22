/* Sprint 1001: __builtin_*_overflow with __int128 was x86-64-only
 * wide path; off-x86 returned garbage. */
#include <stdio.h>
int main(void){
  __int128 r; int ov;
  ov=__builtin_add_overflow((__int128)1<<126,(__int128)1<<126,&r);
  printf("add_ov %d hi %lld lo %llu\n",ov,(long long)(r>>64),(unsigned long long)r);
  ov=__builtin_add_overflow((__int128)5,(__int128)7,&r);
  printf("add_ok %d %lld\n",ov,(long long)r);
  ov=__builtin_sub_overflow(-((__int128)1<<126),(__int128)1<<126,&r);
  printf("sub_ov %d hi %lld\n",ov,(long long)(r>>64));
  ov=__builtin_mul_overflow((__int128)1<<64,(__int128)1<<64,&r);
  printf("mul_ov %d hi %lld lo %llu\n",ov,(long long)(r>>64),(unsigned long long)r);
  ov=__builtin_mul_overflow((__int128)1000000,(__int128)1000000,&r);
  printf("mul_ok %d %lld\n",ov,(long long)r);
  unsigned __int128 ur;
  ov=__builtin_add_overflow((unsigned __int128)-1,(unsigned __int128)1,&ur);
  printf("uadd_ov %d %llu\n",ov,(unsigned long long)ur);
  long long llr;
  ov=__builtin_add_overflow((__int128)1<<100,(__int128)1,&llr);
  printf("mixed_ov %d %lld\n",ov,llr);
  return 0;
}
