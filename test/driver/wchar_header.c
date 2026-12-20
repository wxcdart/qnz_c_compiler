#ifdef STDARG_FIRST
#include <stdarg.h>
#endif
#include <wchar.h>
#include <stdarg.h>
#include <stddef.h>

#if defined(__need___va_list) && !defined(STDARG_FIRST)
#error stdarg.h did not consume the partial include request
#endif
#ifdef __GLIBC__
_Static_assert(_Generic((va_list *)0, __gnuc_va_list *: 1, default: 0),
               "GNU and standard va_list must be aliases");
#endif

static int get_arg(int ignored, ...) {
    va_list ap, copy;
    va_start(ap, ignored);
    va_copy(copy, ap);
    int first = va_arg(ap, int);
    int second = va_arg(copy, int);
    va_end(copy);
    va_end(ap);
    return first + second;
}

int main(void) {
    static const wchar_t text[] = L"xy";
    return text[0] != L'x' || text[1] != L'y' || text[2] ||
           wcslen(text) != 2 || get_arg(1, 21) != 42;
}
