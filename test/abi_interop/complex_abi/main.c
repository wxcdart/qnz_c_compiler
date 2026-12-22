/* Sprint 974: _Complex ABI cluster shapes (see check.sh). */
#include <stdio.h>
int exercise(void); int exercise2(void); int exercise3(void); int exercise4(void);
int main(void){
  int a=exercise(), b=exercise2(), c=exercise3(), d=exercise4();
  printf("%d %d %d %d\n", a, b, c, d);
  return (a || b || c || d) != 0;
}
