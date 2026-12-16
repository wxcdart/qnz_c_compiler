#include "layout.h"
int numbers[2] = { 7, 19 };
struct StringRef string_ref = { "reloc" + 1, 0x11223344u };
struct ObjectRef array_ref = { &numbers[1], 0x22334455u };
struct ObjectRef external_ref = { &external_number, 0x33445566u };
struct FunctionRef function_ref = { external_function, 0x44556677u };
