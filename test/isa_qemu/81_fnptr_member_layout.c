/* Check record layout without a symbolic data relocation. */
typedef int (*Callback)(int);
struct Direct { int (*call)(int); unsigned tag; };
struct ReturnsDouble { double (*call)(double); unsigned tag; };
struct ReturnsVoid { void (*call)(void); unsigned tag; };
struct CallbackArray { int (*call[2])(int); unsigned tag; };
struct Alias { Callback call; unsigned tag; };
struct ObjectPointer { int *ptr; unsigned tag; };
struct PointerToArray { int (*ptr)[2]; unsigned tag; };
union DirectUnion { int (*call)(int); unsigned tag; };
#pragma pack(push, 1)
struct Packed { unsigned char prefix; int (*call)(int); unsigned tag; };
#pragma pack(pop)

#define RECORD_OK(T, N) (sizeof(struct T) == ((N) + 1) * width && \
                         _Alignof(struct T) == width && \
                         __builtin_offsetof(struct T, tag) == (N) * width)

int main(void) {
    unsigned width = sizeof(void *);
    if (!RECORD_OK(Direct, 1)) return 1;
    if (!RECORD_OK(ReturnsDouble, 1)) return 2;
    if (!RECORD_OK(ReturnsVoid, 1)) return 3;
    if (!RECORD_OK(CallbackArray, 2)) return 4;
    if (!RECORD_OK(Alias, 1) || !RECORD_OK(ObjectPointer, 1) ||
        !RECORD_OK(PointerToArray, 1)) return 5;
    if (sizeof(union DirectUnion) != width || _Alignof(union DirectUnion) != width) return 6;
    if (sizeof(struct Packed) != 1 + width + sizeof(unsigned) ||
        _Alignof(struct Packed) != 1 ||
        __builtin_offsetof(struct Packed, tag) != 1 + width) return 7;
    return 0;
}
