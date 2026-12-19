typedef _Atomic struct { _Bool value; } atomic_flag_type;
extern _Bool read_flag(volatile atomic_flag_type *);
extern _Bool read_flag(volatile atomic_flag_type *flag);

struct state { long value; };
typedef _Atomic struct state atomic_state, *atomic_state_ptr;
extern long read_state(volatile atomic_state *);
extern long read_state(volatile atomic_state *state);

typedef _Atomic union { long number; void *pointer; } atomic_choice;

static atomic_flag_type flag;
static atomic_state state;
static atomic_choice choice;

int main(void) {
    typedef _Atomic struct { _Bool value; } local_flag;
    local_flag local;
    atomic_state_ptr ptr = &state;
    _Static_assert(sizeof(atomic_flag_type) == sizeof(_Bool), "anonymous struct alias");
    _Static_assert(sizeof(atomic_choice) == sizeof(long), "union alias");
    _Static_assert(sizeof(*ptr) == sizeof(struct state), "atomic pointer alias");
    _Static_assert(__builtin_types_compatible_p(atomic_state_ptr, _Atomic struct state *),
                   "atomic qualification follows the pointee");
    _Static_assert(!__builtin_types_compatible_p(atomic_state_ptr, struct state *),
                   "unqualified tag remains distinct");
    return sizeof(local) != sizeof(flag) || sizeof(choice) != sizeof(long);
}
