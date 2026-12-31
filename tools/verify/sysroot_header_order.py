#!/usr/bin/env python3
"""With a bundled musl sysroot, <sys/types.h> and <pthread.h> mix in any order.

Skips when build/sysroot/x86_64 has not been built (`make sysroot-x86_64`).
"""

import os
import subprocess
import sys
import tempfile

BODY = r"""
#include <stdio.h>
int main(void) {
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    dev_t d = makedev(3, 4);
    ssize_t n = 1;
    if (pthread_mutex_lock(&m) || pthread_mutex_unlock(&m)) return 1;
    printf("ok %u %u %d\n", major(d), (unsigned)minor(d), (int)n);
    return 0;
}
"""
EXPECTED = "ok 3 4 1\n"
ORDERS = (("pthread.h", "sys/types.h"), ("sys/types.h", "pthread.h"))


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    zc = os.path.join(root, "build", "bin", "zerocc")
    if not os.path.exists(os.path.join(root, "build", "sysroot", "x86_64", "lib", "libc.a")):
        print("SKIP: no bundled x86_64 sysroot")
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        for index, order in enumerate(ORDERS):
            src = os.path.join(tmp, f"o{index}.c")
            with open(src, "w") as handle:
                handle.write("".join(f"#include <{name}>\n" for name in order) + BODY)
            for flags in (["-static"], ["--zerocc-link", "-static"]):
                label = f"{' then '.join(order)} {' '.join(flags)}"
                exe = os.path.join(tmp, "a")
                build = subprocess.run([zc, *flags, src, "-o", exe],
                                       capture_output=True, text=True, timeout=120)
                if build.returncode:
                    print(f"FAIL {label}: build\n{build.stdout}{build.stderr}")
                    return 1
                run = subprocess.run([exe], capture_output=True, text=True, timeout=60)
                if run.returncode or run.stdout != EXPECTED:
                    print(f"FAIL {label}: rc={run.returncode} output={run.stdout!r}")
                    return 1
                print(f"ok {label}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
