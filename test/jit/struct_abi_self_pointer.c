/* A record's pointer members are not inline subobjects for SysV ABI typing. */
struct Link { struct Link *next; };
struct Aligned { _Alignas(16) struct Aligned *next; };
struct Extended { long double member; };
struct Holder { struct Extended *ptr; };

static __attribute__((noinline)) struct Link copy_link(struct Link value) { return value; }
static __attribute__((noinline)) struct Aligned copy_aligned(struct Aligned value) { return value; }
static __attribute__((noinline)) struct Holder copy_holder(struct Holder value) { return value; }

int main(void) {
    struct Link node = {0};
    struct Link link = {&node};
    struct Aligned aligned_node = {0};
    struct Aligned aligned = {&aligned_node};
    struct Extended extended = {1.0L};
    struct Holder holder = {&extended};
    struct Link got_link = copy_link(link);
    struct Aligned got_aligned = copy_aligned(aligned);
    struct Holder got_holder = copy_holder(holder);
    if (got_link.next != &node) return 1;
    if (got_aligned.next != &aligned_node) return 2;
    if (got_holder.ptr != &extended) return 3;
    return 0;
}
