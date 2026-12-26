/* A block-scope `extern` names the file-scope object. It must be read and
 * called like that object, not treated as a local that hides it
 * (Sprint 1313). */
int printf(const char *, ...);
int *gp; int gi = 5; int arr[3] = {1,2,3};
int (*fp)(int);
static int dbl(int k){ return 2*k; }
int main(void){
  gp = &gi; fp = dbl;
  { extern int *gp; printf("%d\n", *gp); }
  { extern char **environ; printf("%d\n", environ != 0 && environ[0] != 0); }
  { extern int gi; extern int arr[]; printf("%d %d\n", gi, arr[2]); }
  { extern int (*fp)(int); printf("%d %d\n", fp(4), (*fp)(5)); }
  { extern int *gp; *gp = 9; gp[0]++; printf("%d\n", gi); }
  return 0; }
