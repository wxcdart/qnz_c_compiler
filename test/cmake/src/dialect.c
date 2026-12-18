#include "expected.h"

#if !defined(__ZEROCC__) || __ZEROCC__ != 1
#error Expected ZeroCC
#endif
#if __GNUC__ != 4 || __GNUC_MINOR__ != 2
#error GNU compatibility macros must not change
#endif
#if __STDC_VERSION__ != EXPECTED
#error Unexpected C language mode
#endif

int main(void)
{
    return zero_smoke_status;
}
