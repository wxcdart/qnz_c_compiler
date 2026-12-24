#include "values.h"

int consume(va_list ap, int kind)
{
    return read_args(ap, kind);
}
