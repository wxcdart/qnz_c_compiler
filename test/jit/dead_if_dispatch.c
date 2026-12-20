extern void unavailable(void);
extern int unreachable_rhs(void);
static void (*dispatch)(void);
static volatile int calls, flag;

static int cpu_flags(void) { ++calls; return flag; }
static void chosen(void) { ++calls; }

static void init(void) {
    int flags = cpu_flags();
    if (0 && (flags & 128)) dispatch = unavailable;
    if (0 && flags) {
        switch (flags) { case 128: dispatch = unavailable; }
    }
    if (1 || unreachable_rhs()) dispatch = chosen;
    else dispatch = unavailable;
    if (flags) dispatch();
}

static int via_label(void) {
    goto enter;
    if (0) { switch (flag) { case 128: enter: return 11; } }
    return 0;
}

static int via_switch(int n) {
    switch (n) {
    if (0) { case 4: return 12; }
    default: return 0;
    }
}

int main(void) {
    flag = 128;
    init();
    return calls != 2 || via_label() != 11 || via_switch(4) != 12 || via_switch(5) != 0;
}
