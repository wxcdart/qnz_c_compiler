#!/usr/bin/env python3
"""AArch32 default link uses musl, matching the built-in headers.

Builds a file-I/O program with the default (system-linker) link, runs it under
qemu, and checks that a missing musl prefix is a named error rather than a
silent glibc link.  Needs ZC_AARCH32_MUSL or a discoverable prefix, the arm
cross gcc and qemu-arm-static.
"""

import os
import shutil
import subprocess
import sys
import tempfile

SOURCE = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "w+");
    if (!f || fwrite("0123456789", 1, 10, f) != 10 || fflush(f)) return 1;
    char buf[5] = {0};
    struct stat a, b;
    if (fstat(fileno(f), &a) || stat(argv[1], &b)) return 2;
    long n = pread(fileno(f), buf, 4, 3);
    fseeko(f, 7, SEEK_SET);
    printf("%d %d %ld %s %lld %d %d\n", (int)a.st_size, (int)b.st_size, n, buf,
           (long long)ftello(f), (int)sizeof(off_t), time(NULL) > 1600000000);
    return argc != 2;
}
"""
EXPECTED = "10 10 4 3456 7 8 1\n"


BIG_STRINGS = 700
BIG_FILL = "abcdefghij" * 20


def big_expected():
    x = 0
    for i in range(BIG_STRINGS):
        h = 5381
        for c in f"{BIG_FILL}-{i}".encode():
            h = (h * 33 + c) & 0xFFFFFFFF
        x = (x * 31 + h) & 0xFFFFFFFF
    d = 1.5
    for _ in range(3):
        d = d * 2.25 + 0.125
    return f"{x} {int(d * 1000)} tail-string\n"


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    zc = os.path.join(root, "build", "bin", "zerocc")
    qemu = shutil.which("qemu-arm-static")
    if not qemu:
        print("FAIL: qemu-arm-static not found")
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "io.c")
        with open(src, "w") as handle:
            handle.write(SOURCE)
        for name, flags in (("arm", []), ("thumb", ["-mthumb"])):
            exe = os.path.join(tmp, name)
            build = subprocess.run([zc, "--target", "aarch32", *flags, src, "-o", exe],
                                   capture_output=True, text=True, timeout=120)
            if build.returncode:
                print(f"FAIL {name}: build\n{build.stdout}{build.stderr}")
                return 1
            run = subprocess.run([qemu, exe, os.path.join(tmp, name + ".dat")],
                                 capture_output=True, text=True, timeout=60)
            if run.returncode or run.stdout != EXPECTED:
                print(f"FAIL {name}: rc={run.returncode} output={run.stdout!r}")
                return 1
            print(f"ok {name}")
        # .rodata well past 64 KB: a MOVW/MOVT pair must keep the carry.
        big = os.path.join(tmp, "big.c")
        with open(big, "w") as handle:
            handle.write("#include <stdio.h>\n"
                         "static unsigned h(const char *s) { unsigned x = 5381;"
                         " while (*s) x = x * 33 + (unsigned char)*s++; return x; }\n"
                         "int main(void) { unsigned x = 0;\n")
            for i in range(BIG_STRINGS):
                handle.write(f'x = x * 31 + h("{BIG_FILL}-{i}");\n')
            handle.write('double d = 1.5; for (int i = 0; i < 3; i++) d = d * 2.25 + 0.125;\n'
                         'printf("%u %d %s\\n", x, (int)(d * 1000), "tail-string"); return 0; }\n')
        for name, flags in (("arm", []), ("thumb", ["-mthumb"])):
            for level in ("-O0", "-O2"):
                exe = os.path.join(tmp, "big")
                build = subprocess.run([zc, "--target", "aarch32", *flags, level, big, "-o", exe],
                                       capture_output=True, text=True, timeout=240)
                if build.returncode:
                    print(f"FAIL big {name} {level}: build\n{build.stdout}{build.stderr}")
                    return 1
                run = subprocess.run([qemu, exe], capture_output=True, text=True, timeout=60)
                if run.returncode or run.stdout != big_expected():
                    print(f"FAIL big {name} {level}: rc={run.returncode} output={run.stdout[:200]!r}")
                    return 1
                print(f"ok big {name} {level}")
        env = dict(os.environ, ZC_AARCH32_MUSL=os.path.join(tmp, "missing"))
        build = subprocess.run([zc, "--target", "aarch32", src, "-o", os.path.join(tmp, "no")],
                               capture_output=True, text=True, timeout=120, env=env)
        if build.returncode == 0 or "AArch32 musl prefix not found" not in build.stderr:
            print(f"FAIL missing prefix: rc={build.returncode}\n{build.stderr}")
            return 1
        print("ok missing-prefix error")
    return 0


if __name__ == "__main__":
    sys.exit(main())
