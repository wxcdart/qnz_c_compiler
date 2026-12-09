#include <stdio.h>
typedef _Complex long long CLL;
int main(void){
  CLL z; __real__ z = 0x100000007LL; __imag__ z = 0x200000008LL;
  printf("local %llx %llx\n",(unsigned long long)__real__ z,(unsigned long long)__imag__ z);
  CLL w = z; printf("copy %llx %llx\n",(unsigned long long)__real__ w,(unsigned long long)__imag__ w);
  volatile CLL v = z; CLL u=v; printf("vol %llx %llx\n",(unsigned long long)__real__ u,(unsigned long long)__imag__ u);
  CLL c = 0x100000007LL + 0x200000008LL*1i; printf("lit %llx %llx\n",(unsigned long long)__real__ c,(unsigned long long)__imag__ c);
  return 0;}
