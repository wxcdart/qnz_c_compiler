/* Sprint 472: zero_rt %g emitted stale bytes. The %g case formats into
 * a local buffer through an RtSink whose sink_put never NUL-terminates,
 * but sink_emit's core_len >= width fast path called sink_puts (writes
 * up to NUL), so a short conversion after a longer one re-emitted the
 * previous conversion's trailing bytes ("20" printed as "205" after
 * "2.5"). Only cross targets saw it: native x86 links the host libc
 * printf. Back-to-back %g conversions of decreasing length, in one call
 * and across calls. Output is identical on all five ISAs. */
#include <stdio.h>
int main(void) {
    printf("%g %g %g %g %g\n", 2.5, 20.0, 1.5, 10.0, 0.5);
    printf("%g\n", 2.5);
    printf("%g\n", 20.0);
    printf("%g\n", 1.5);
    printf("%g\n", 10.0);
    printf("%g\n", 0.5);
    printf("%g %g\n", 100.25, 3.0);
    return 0;
}
