#ifndef RV32_DATA_RELOC_LAYOUT_H
#define RV32_DATA_RELOC_LAYOUT_H
struct StringRef { const char *ptr; unsigned tag; };
struct ObjectRef { const int *ptr; unsigned tag; };
struct FunctionRef { int (*ptr)(int); unsigned tag; };
extern struct StringRef string_ref;
extern struct ObjectRef array_ref, external_ref;
extern struct FunctionRef function_ref;
extern int numbers[2];
extern int external_number;
int external_function(int);
#endif
