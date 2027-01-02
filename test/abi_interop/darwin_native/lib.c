/* Sprint 1608: Darwin native smoke dylib, dlopen'd by the harness. */
int darwin_lib_counter = 40;

int darwin_lib_add(int a, int b) { return a + b + darwin_lib_counter - 40; }
