#define COMMENT_TOKEN 8
#if 0
int disabled;
#endif /* inactive branch
          COMMENT_TOKEN > 4 */
_Static_assert(__LINE__ == 6, "line count after inactive endif");

#if 1 /* active expression comment
       * COMMENT_TOKEN */ && 1
int active;
#else /* inactive branch follows
       * COMMENT_TOKEN */
#error unexpected branch
#endif /* selected branch above
          COMMENT_TOKEN > 4 */
_Static_assert(__LINE__ == 16, "line count after active if/else");

#if 0
#error unexpected branch
#elif '/' /* continued condition
   #error inside comment */ == '/'
int selected;
#endif
_Static_assert(__LINE__ == 24, "line count after elif");

#ifndef COMMENT_TOKEN /* inactive conditional
   #endif is not a directive */
#error unexpected branch
#endif

#if '\'' == '\'' /* line comment literal controls */ && 1
int quoted;
#endif // a line comment mentioning /*, with a spliced newline \
COMMENT_TOKEN > 4 */
_Static_assert(__LINE__ == 35, "line count after spliced line comment");

int main(void) { return active + selected + quoted; }
