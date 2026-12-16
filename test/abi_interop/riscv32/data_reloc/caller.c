#include "layout.h"
int external_number = 23;
int external_function(int value) { return value + 11; }
int main(void) {
    if (string_ref.tag != 0x11223344u || !string_ref.ptr || string_ref.ptr[0] != 'e') return 1;
    if (array_ref.tag != 0x22334455u || array_ref.ptr != &numbers[1] || *array_ref.ptr != 19) return 2;
    if (external_ref.tag != 0x33445566u || external_ref.ptr != &external_number || *external_ref.ptr != 23) return 3;
    if (function_ref.tag != 0x44556677u || function_ref.ptr != external_function || function_ref.ptr(13) != 24) return 4;
    return 0;
}
