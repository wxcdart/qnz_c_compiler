#include "layout.h"

struct Direct direct = { target, 0x12345678u };
struct Alias alias = { target, 0x23456789u };

unsigned direct_size(void) { return sizeof(struct Direct); }
unsigned direct_tag_offset(void) { return __builtin_offsetof(struct Direct, tag); }
