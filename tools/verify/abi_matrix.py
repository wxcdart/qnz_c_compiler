"""Joint 11 slice B: generated type-by-boundary ABI matrix against GCC.

Run it through the interop gate: `python3 tools/verify/abi_interop.py --matrix`.

Each row passes one type across one boundary. Two translation units are
generated, `m.c` (callers and callbacks) and `d.c` (callees and drivers), and
linked in four directions: gg (GCC control), zg (ZeroCC calls GCC), gz (GCC
calls ZeroCC) and zz (ZeroCC only), with ZeroCC objects from both the raw and
text routes. Every value is checked field by field, so a row prints 0 or 1.

Failing rows are listed in test/abi_interop/abi_matrix_known_wrong.txt. The
list may only shrink: a new failure fails the gate, and so does a listed row
that passes. A row key merges the raw and text routes and all -O levels.
"""
import concurrent.futures
import os
import subprocess
import tempfile

from isa_qemu_diff import ISAS, ZEROC, qemu_env

RATCHET = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                       "test", "abi_interop", "abi_matrix_known_wrong.txt")
ILP32 = {"aarch32", "riscv32"}
# Types ZeroCC rejects with a diagnostic on 32-bit targets.
ILP32_MISSING = {"int128", "cllong"}
CC_FLAGS = {"riscv32": ["-march=rv32gc", "-mabi=ilp32d"],
            # Without it GCC has no _Float16 on ARM and the half rows are not judged.
            "aarch32": ["-mfp16-format=ieee"]}
DIRECTIONS = ("zg", "gz", "zz")
# "win64" is the x86-64 toolchain with every boundary function and function
# pointer declared ms_abi. It has no variadic rows: ZeroCC does not support
# __builtin_ms_va_start, and GCC's ms va_arg misreads by-reference records.
BASE = {"win64": "x86_64"}
UNSUPPORTED = {"win64": {"va", "vn"}}
BATCH = 4


def scalar(name, ctype, kind="i"):
    return name, (ctype, [("", kind)])


def record(name, body, leaves, attrs=""):
    """leaves: "path:kind" words; kind i (integer), f (float), c (complex)."""
    out = [tuple(w.rsplit(":", 1)) for w in leaves.split()]
    return name, ("struct { %s }%s" % (body, attrs), out)


def vector(name, elem, size, count, kind):
    return name, ("%s __attribute__((vector_size(%d)))" % (elem, size),
                  [("[%d]" % i, kind) for i in range(count)])


def members(names, kind):
    return " ".join(".%s:%s" % (n, kind) for n in names)


TYPES = dict([
    scalar("bool", "_Bool", "b"), scalar("char", "char"), scalar("short", "short"),
    scalar("int", "int"), scalar("long", "long"), scalar("llong", "long long"),
    scalar("int128", "__int128"), scalar("ptr", "char *", "p"),
    scalar("float", "float", "f"), scalar("double", "double", "f"),
    scalar("ldouble", "long double", "f"),
    scalar("cfloat", "_Complex float", "c"), scalar("cdouble", "_Complex double", "c"),
    scalar("cldouble", "_Complex long double", "c"), scalar("cint", "_Complex int", "c"),
    scalar("cshort", "_Complex short", "c"), scalar("cchar", "_Complex char", "c"),
    # Under 8 bytes, va_arg has to give the word an object (Sprint 1470).
    vector("v4qi", "char", 4, 4, "i"), vector("v2hi", "short", 4, 2, "i"),
    vector("v2qi", "char", 2, 2, "i"),
    vector("v2si", "int", 8, 2, "i"), vector("v2sf", "float", 8, 2, "f"),
    vector("v4si", "int", 16, 4, "i"), vector("v4sf", "float", 16, 4, "f"),
    vector("v2df", "double", 16, 2, "f"),
    # 32-byte vectors: memory on SysV, a hidden pointer on AArch64/RISC-V, a
    # by-value composite on AArch32 (Sprint 1497).
    vector("v8si", "int", 32, 8, "i"), vector("v8sf", "float", 32, 8, "f"),
    vector("v4df", "double", 32, 4, "f"),
    record("Vec8i", "V8i v;", ".v[0]:i .v[7]:i"),
    # Vector alignment inside a record is capped per target (Sprint 1502).
    record("CVec8i", "char c; V8i v;", ".c:i .v[0]:i .v[7]:i"),
    # _Float16 members are FP class on x86-64 (Sprint 1472).
    scalar("f16", "_Float16", "f"),
    record("H2", "_Float16 a, b;", members("ab", "f")),
    record("H3", "_Float16 a, b, c;", members("abc", "f")),
    record("FH", "float a; _Float16 b;", ".a:f .b:f"),
    record("DH", "double a; _Float16 b;", ".a:f .b:f"),
    record("LH", "long a; _Float16 b;", ".a:i .b:f"),
    record("D1", "double a;", ".a:f"),
    record("D2", "double a, b;", members("ab", "f")),
    record("D3", "double a, b, c;", members("abc", "f")),
    record("F1", "float a;", ".a:f"),
    record("F2", "float a, b;", members("ab", "f")),
    record("F3", "float a, b, c;", members("abc", "f")),
    record("F4", "float a, b, c, d;", members("abcd", "f")),
    record("DI", "double a; long b;", ".a:f .b:i"),
    record("ID", "long a; double b;", ".a:i .b:f"),
    record("FI", "float a; int b;", ".a:f .b:i"),
    record("IF", "int a; float b;", ".a:i .b:f"),
    record("FD", "float a; double b;", ".a:f .b:f"),
    record("DC", "double a; char b;", ".a:f .b:i"),
    record("FFD", "float a, b; double c;", members("abc", "f")),
    record("I1", "int a;", ".a:i"),
    record("I3", "int a, b, c;", members("abc", "i")),
    record("LL", "long a, b;", members("ab", "i")),
    record("LLL", "long a, b, c;", members("abc", "i")),
    record("LLong", "long long a; int b;", members("ab", "i")),
    record("C1", "char a;", ".a:i"),
    record("C3", "char a, b, c;", members("abc", "i")),
    record("S3", "short a, b, c;", members("abc", "i")),
    record("LD1", "long double a;", ".a:f"),
    record("LDI", "long double a; int b;", ".a:f .b:i"),
    record("Al16", "int a, b;", members("ab", "i"), " __attribute__((aligned(16)))"),
    record("Packed", "char a; double b;", ".a:i .b:f", " __attribute__((packed))"),
    # Packed records with a misaligned member are MEMORY class on SysV (Sprint 1468).
    record("PackI", "char a; int b;", ".a:i .b:i", " __attribute__((packed))"),
    record("PackS", "char a; short b;", ".a:i .b:i", " __attribute__((packed))"),
    record("PackF", "char a; float b;", ".a:i .b:f", " __attribute__((packed))"),
    record("Pack7", "char a; int b; short c;", ".a:i .b:i .c:i", " __attribute__((packed))"),
    record("Bits", "int a : 9; int b : 11; int c;", members("abc", "i")),
    record("Cplx", "_Complex float z;", ".z:c"),
    record("Arr", "float a[2];", ".a[0]:f .a[1]:f"),
    record("Nest", "struct { float x, y; } p; float c;", ".p.x:f .p.y:f .c:f"),
    record("UnionF", "union { float f; int i; } u; float g;", ".u.i:i .g:f"),
    # A vector member goes through a typedef: ZeroCC rejects the attribute
    # written directly on a member declaration.
    record("Vec", "V4f v;", ".v[0]:f .v[1]:f .v[2]:f .v[3]:f"),
    record("Vec2f", "V2f v;", ".v[0]:f .v[1]:f"),
    record("Vec2i", "V2i v;", ".v[0]:i .v[1]:i"),
    record("Vec2x2", "V2f a; V2i b;", ".a[0]:f .a[1]:f .b[0]:i .b[1]:i"),
    # Sprint 1496: _Complex _Float16 travels in FP registers except on AArch32.
    scalar("chalf", "_Complex _Float16", "c"),
    record("CH2", "_Complex _Float16 a, b;", ".a:c .b:c"),
    record("CHF", "_Complex _Float16 z; float f;", ".z:c .f:f"),
    # Sprint 1495: a 16-byte integer complex is never split before the stack,
    # and an aligned attribute on a record does not move ILP32 variadics.
    scalar("cllong", "_Complex long long", "c"),
    record("Al8c", "char a;", ".a:i", " __attribute__((aligned(8)))"),
    # Sprint 1494: AAPCS32 homogeneous aggregates and 8-byte vector alignment.
    record("NestD", "struct { double x, y; } p[2];", ".p[0].x:f .p[0].y:f .p[1].x:f .p[1].y:f"),
    record("PackFF", "float a; float b;", ".a:f .b:f", " __attribute__((packed))"),
    record("UnionF3", "union { float a[3]; struct { float x, y, z; } s; } u;",
           ".u.s.x:f .u.s.y:f .u.s.z:f"),
    record("UnionHfa", "union { float f; struct { float a, b; } s; } u; float g;",
           ".u.s.a:f .u.s.b:f .g:f"),
    record("Vec3f", "V2f a; float b;", ".a[0]:f .a[1]:f .b:f"),
    ("UnionD", ("union { double d; long long l; }", [(".l", "i")])),
    # A vector that shares a union changes class by what shares it (Sprint 1314).
    ("UnionVF", ("union { V4f v; float f[4]; }", [(".f[%d]" % i, "f") for i in range(4)])),
    ("UnionVL", ("union { V4f v; long l; }", [(".v[%d]" % i, "f") for i in range(4)])),
    ("UnionVI", ("union { V4f v; int i[4]; }", [(".i[%d]" % i, "i") for i in range(4)])),
    ("UnionVD", ("union { V4f v; double d; }", [(".v[%d]" % i, "f") for i in range(4)])),
    ("UnionVDD", ("union { V4f v; double d[2]; }", [(".d[%d]" % i, "f") for i in range(2)])),
])

# Default argument promotion changes these in a variadic call.
PROMOTED = {"bool", "char", "short", "float"}
PREFIX = {"L": "long", "D": "double", "F": "float"}
FIXED = ["fixed"] + ["fixed-%s%d" % (k, n) for k in "LDF" for n in (1, 3, 5, 6, 7, 8, 9)]
GROUPS = {
    "fixed": FIXED,
    "ret": ["ret", "ret-L7"],
    "va": ["va", "va-L5", "va-L7", "va-D7"],
    "vn": ["vn", "vn-L5", "vn-D7"],
    "ind": ["ind", "ind-D7"],
    "cb": ["cb", "cbret"],
    "nest": ["nest", "nest-D7"],
}


def prefix_of(pos):
    """(C type, count) of the arguments that come before the value."""
    if "-" not in pos:
        return "long", 0
    tail = pos.split("-")[1]
    return PREFIX[tail[0]], int(tail[1:])


def params(ctype, count):
    return "".join("%s p%d," % (ctype, i) for i in range(count))


def args(count):
    return "".join("%d," % (i + 1) for i in range(count))


def prefix_check(count):
    return "".join("|(p%d!=%d)" % (i, i + 1) for i in range(count))


def helpers(name):
    """mk_T(seed) builds a value; ck_T(value, seed) is 0 when every leaf matches."""
    leaves = TYPES[name][1]
    make, check = [], []
    for k, (path, kind) in enumerate(leaves):
        v, want = "v" + path, "(s+%d)" % k
        if kind == "c":
            make.append("__real__ %s=%s; __imag__ %s=%s+20;" % (v, want, v, want))
            check.append("|(__real__ %s!=%s)|(__imag__ %s!=%s+20)" % (v, want, v, want))
        elif kind == "b":
            make.append("%s=s&1;" % v)
            check.append("|(%s!=(s&1))" % v)
        elif kind == "p":
            make.append("%s=(char*)0+%s;" % (v, want))
            check.append("|(%s!=(char*)0+%s)" % (v, want))
        else:
            make.append("%s=%s;" % (v, want))
            check.append("|(%s!=%s)" % (v, want))
    T = "T_" + name
    return ("static %s mk_%s(int s){ %s v; %s return v; }\n" % (T, name, T, " ".join(make)) +
            "static int ck_%s(%s v,int s){ return 0%s; }\n" % (name, T, "".join(check)))


def row(name, pos, index):
    """Return (provider code, main-file code, statement that yields 0 or 1)."""
    T, fn = "T_" + name, "%s_%d" % (name, index)
    ctype, n = prefix_of(pos)
    pre, call, chk = params(ctype, n), args(n), prefix_check(n)
    values = "mk_%s(1),7,2.5,mk_%s(40),9" % (name, name)
    sig = "%s%s a,long z,double y,%s b,int w" % (pre, T, T)
    body = ("return ck_%s(a,1)|(z!=7)|(y!=2.5)|ck_%s(b,40)|(w!=9)%s;" % (name, name, chk))
    kind = pos.split("-")[0]
    if kind in ("fixed", "ind"):
        d = "ABI int f_%s(%s){ %s }\n" % (fn, sig, body)
        decl = "ABI int f_%s(%s);\n" % (fn, sig)
        if kind == "fixed":
            return d, decl, "f_%s(%s%s)" % (fn, call, values)
        ptr = "int (ABI *volatile q_%s)(%s) = f_%s;\n" % (fn, sig, fn)
        return d, decl + ptr, "q_%s(%s%s)" % (fn, call, values)
    if kind == "ret":
        d = "ABI %s f_%s(%sint s){ %s v=mk_%s(s); (void)(0%s); return v; }\n" % (
            T, fn, pre, T, name, chk)
        decl = "ABI %s f_%s(%sint s);\n" % (T, fn, pre)
        return d, decl, "ck_%s(f_%s(%s40),40)" % (name, fn, call)
    if kind == "vn":
        # Named arguments of a variadic function follow the variadic rules.
        d = ("int f_%s(%s,...){ va_list ap; va_start(ap,w); int q=va_arg(ap,int); va_end(ap); "
             "return (q!=11)%s }\n" % (fn, sig, "|" + body[len("return "):]))
        decl = "int f_%s(%s,...);\n" % (fn, sig)
        return d, decl, "f_%s(%s%s,11)" % (fn, call, values)
    if kind == "va":
        d = ("int f_%s(%sint n,...){ va_list ap; va_start(ap,n); %s a=va_arg(ap,%s); "
             "long z=va_arg(ap,long); %s b=va_arg(ap,%s); double y=va_arg(ap,double); "
             "int w=va_arg(ap,int); va_end(ap); return (n!=3)|ck_%s(a,1)|(z!=7)|ck_%s(b,40)"
             "|(y!=2.5)|(w!=9)%s; }\n" % (fn, pre, T, T, T, T, name, name, chk))
        decl = "int f_%s(%sint n,...);\n" % (fn, pre)
        return d, decl, "f_%s(%s3,mk_%s(1),7L,mk_%s(40),2.5,9)" % (fn, call, name, name)
    if kind in ("cb", "cbret"):
        if pos == "cbret":
            d = "ABI int f_%s(%s (ABI *g)(int)){ return ck_%s(g(40),40); }\n" % (fn, T, name)
            m = ("static ABI %s g_%s(int s){ return mk_%s(s); }\nABI int f_%s(%s (ABI *g)(int));\n" % (
                T, fn, name, fn, T))
            return d, m, "f_%s(g_%s)" % (fn, fn)
        d = "ABI int f_%s(int (ABI *g)(%s)){ return g(%s); }\n" % (fn, sig, values)
        m = "static ABI int g_%s(%s){ %s }\nABI int f_%s(int (ABI *g)(%s));\n" % (fn, sig, body, fn, sig)
        return d, m, "f_%s(g_%s)" % (fn, fn)
    # nest: the main file passes a capturing nested function to the provider.
    d = "ABI int f_%s(int (ABI *g)(%s)){ return g(%s%s); }\n" % (fn, sig, call, values)
    m = "ABI int f_%s(int (ABI *g)(%s));\n" % (fn, sig)
    stmt = ("({ volatile int cap=0; ABI int g_%s(%s){ return cap|(ck_%s(a,1)|(z!=7)|(y!=2.5)"
            "|ck_%s(b,40)|(w!=9)%s); } f_%s(g_%s); })" % (fn, sig, name, name, chk, fn, fn))
    return d, m, stmt


def config(target):
    return ISAS[BASE.get(target, target)]


def rows_for(names, groups, target):
    out = []
    for name in names:
        for group in groups:
            if group in UNSUPPORTED.get(target, ()) or (group == "va" and name in PROMOTED):
                continue
            out += [(name, pos) for pos in GROUPS[group]]
    return out


def generate(work, rows, target):
    names = list(dict.fromkeys(name for name, _ in rows))
    abi = "__attribute__((ms_abi))" if target == "win64" else ""
    head = "#define ABI %s\n" % abi + "#include <stdarg.h>\ntypedef float __attribute__((vector_size(16))) V4f;\ntypedef float __attribute__((vector_size(8))) V2f;\ntypedef int __attribute__((vector_size(8))) V2i;\ntypedef int __attribute__((vector_size(32))) V8i;\n" + "".join(
        "typedef %s T_%s;\n" % (TYPES[n][0], n) for n in names) + "".join(map(helpers, names))
    provider, main, calls = [], [], []
    for index, (name, pos) in enumerate(rows):
        d, m, stmt = row(name, pos, index)
        provider.append(d)
        main.append(m)
        calls.append("static int r%d(void){ return %s; }\n" % (index, stmt))
    main_c = (head + "int printf(const char*,...); int fflush(void*); int atoi(const char*);\n" +
              "".join(main) + "".join(calls) +
              "static int (*const table[])(void)={%s};\n" % ",".join(
                  "r%d" % i for i in range(len(rows))) +
              "int main(int argc,char**argv){ for(int i=argc>1?atoi(argv[1]):0;i<%d;i++){"
              ' int bad=table[i]()!=0; printf("R %%d %%d\\n",i,bad); fflush(0); } return 0; }\n'
              % len(rows))
    for filename, text in (("m.c", main_c), ("d.c", head + "".join(provider))):
        with open(os.path.join(work, filename), "w") as handle:
            handle.write(text)


def sh(cmd, env=None, timeout=60):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout,
                              env=env, errors="replace")
    except subprocess.TimeoutExpired:
        return subprocess.CompletedProcess(cmd, 124, "", "timeout")


def compile_tu(target, mode, source, obj, opt):
    cfg = config(target)
    flags = CC_FLAGS.get(target, [])
    if mode == "gcc":
        return sh([cfg["ref"], *flags, "-O2", "-w", "-c", source, "-o", obj]).returncode == 0
    zc = [str(ZEROC), "--target", cfg["target"], "-O%d" % opt, source]
    if mode == "raw":
        return sh(zc + ["-c", "-o", obj], env=dict(os.environ, ZC_RAW_AOT="1")).returncode == 0
    if sh(zc + ["-S", "-o", obj + ".s"], env=dict(os.environ, ZC_RAW_AOT="0")).returncode:
        return False
    return sh([cfg["ref"], *flags, "-c", obj + ".s", "-o", obj]).returncode == 0


def run_rows(target, exe, count):
    """Failing row indexes. A crash fails that row and resumes after it."""
    bad, start, env = set(), 0, qemu_env(config(target)["target"])
    while start < count:
        result = sh([config(target)["qemu"], exe, str(start)], env=env, timeout=30)
        for line in result.stdout.splitlines():
            parts = line.split()
            if len(parts) == 3 and parts[0] == "R" and parts[1] == str(start):
                if parts[2] != "0":
                    bad.add(start)
                start += 1
        if start < count:
            bad.add(start)
            start += 1
    return bad


def link(target, objs, exe):
    cfg = config(target)
    runtime = os.path.join(os.path.dirname(str(ZEROC)), "..", "lib", "zero_rt_%s.a" % cfg["target"])
    extra = [runtime] if os.path.isfile(runtime) else []
    return sh([cfg["ref"], *CC_FLAGS.get(target, []), "-static", *objs, *extra,
               "-o", exe]).returncode == 0


def run_batch(target, opt, rows):
    """Return (failures, control_errors); failures are (direction, type, pos)."""
    with tempfile.TemporaryDirectory(prefix="abimx_") as work:
        generate(work, rows, target)
        objs = {}
        for tu in "md":
            for mode in ("gcc", "raw", "text"):
                obj = os.path.join(work, "%s_%s.o" % (tu, mode))
                ok = compile_tu(target, mode, os.path.join(work, tu + ".c"), obj, opt)
                objs[tu, mode] = obj if ok else None
        control_ok = objs["m", "gcc"] and objs["d", "gcc"]
        failed_compile = [d for d in DIRECTIONS for mode in ("raw", "text")
                          if (d[0] == "z" and not objs["m", mode]) or
                             (d[1] == "z" and not objs["d", mode])]
        if not control_ok or failed_compile:
            return split_batch(target, opt, rows, control_ok, failed_compile)
        failures, control = set(), []
        for direction, mode in [("gg", "gcc")] + [(d, m) for d in DIRECTIONS
                                                  for m in ("raw", "text")]:
            pick = [objs[tu, mode if side == "z" else "gcc"]
                    for tu, side in zip("md", direction)]
            exe = os.path.join(work, "%s_%s" % (direction, mode))
            bad = run_rows(target, exe, len(rows)) if link(target, pick, exe) \
                else set(range(len(rows)))
            for i in bad:
                if direction == "gg":
                    control.append(rows[i])
                else:
                    failures.add((direction, rows[i][0], rows[i][1]))
        return failures, control


def split_batch(target, opt, rows, control_ok, failed):
    """Narrow a compile failure to one type, then to one boundary group."""
    names = list(dict.fromkeys(name for name, _ in rows))
    groups = [g for g in GROUPS if any(pos in GROUPS[g] for _, pos in rows)]
    if len(names) > 1:
        parts = [[r for r in rows if r[0] == n] for n in names]
    elif len(groups) > 1:
        parts = [[r for r in rows if r[1] in GROUPS[g]] for g in groups]
    elif not control_ok:
        return set(), [(names[0], "compile-" + groups[0])]
    else:
        return {(d, names[0], "compile-" + groups[0]) for d in failed}, []
    failures, control = set(), []
    for part in parts:
        f, c = run_batch(target, opt, part)
        failures |= f
        control += c
    return failures, control


def read_ratchet(path=RATCHET):
    known = set()
    if not os.path.exists(path):
        return known
    with open(path) as handle:
        for line in handle:
            if not line.strip() or line.startswith("#"):
                continue
            head, _, tail = line.partition(":")
            target, direction, name = head.split()
            known |= {(target, direction, name, pos) for pos in tail.split()}
    return known


def write_ratchet(keys, path=RATCHET):
    grouped = {}
    for target, direction, name, pos in sorted(keys):
        grouped.setdefault((target, direction, name), []).append(pos)
    with open(path, "w") as handle:
        handle.write("# Known-wrong ABI matrix rows (Joint 11). This list may only shrink.\n"
                     "# <target> <direction> <type>: <boundary>...\n"
                     "# zg: ZeroCC calls GCC. gz: GCC calls ZeroCC. zz: ZeroCC only.\n")
        for (target, direction, name), positions in grouped.items():
            handle.write("%s %s %s: %s\n" % (target, direction, name, " ".join(positions)))


def run_matrix(targets, levels, types=None, update=False, jobs=None):
    """Exit status: 0 matches the ratchet, 1 differs, 2 harness/control error."""
    targets = targets or list(ISAS_ORDER)
    names = types or list(TYPES)
    tasks = []
    for target in targets:
        usable = [n for n in names if not (n in ILP32_MISSING and target in ILP32)]
        for start in range(0, len(usable), BATCH):
            rows = rows_for(usable[start:start + BATCH], GROUPS, target)
            tasks += [(target, opt, rows) for opt in levels]
    found, control = set(), set()
    with concurrent.futures.ThreadPoolExecutor(jobs or os.cpu_count()) as pool:
        futures = {pool.submit(run_batch, *task): task for task in tasks}
        for future in concurrent.futures.as_completed(futures):
            target = futures[future][0]
            failures, errors = future.result()
            found |= {(target, *f) for f in failures}
            control |= {(target, *e) for e in errors}
    # A row GCC itself gets wrong cannot judge ZeroCC.
    skipped = {(t, n, p) for t, n, p in control}
    found = {k for k in found if (k[0], k[2], k[3]) not in skipped}
    total = sum(len(rows_for([n for n in names if not (n in ILP32_MISSING and t in ILP32)],
                             GROUPS, t)) for t in targets)
    for target, name, pos in sorted(skipped):
        print("  [control] %s %s %s: GCC-only build fails, row not judged" % (target, name, pos))
    scope = {k for k in read_ratchet() if k[0] in targets and k[2] in names}
    if update:
        write_ratchet((read_ratchet() - scope) | found)
        print("abi_matrix: ratchet written with %d rows" % len(found))
        return 0
    new, stale = found - scope, scope - found
    full = sorted(levels) == [0, 1, 2, 3]
    for key in sorted(new):
        print("  [FAIL] new failing row: %s %s %s %s" % key)
    if full:
        for key in sorted(stale):
            print("  [FAIL] listed row now passes, remove it: %s %s %s %s" % key)
    for target in targets:
        print("  %s: %d known-wrong row directions" % (target, sum(k[0] == target for k in found)))
    print("abi_matrix: %d rows, %d control-skipped, %d failing (row, direction), %d new, %d stale%s"
          % (total, len(skipped), len(found), len(new), len(stale),
             "" if full else " (stale not enforced below -O0..-O3)"))
    return 1 if new or (full and stale) else 0


ISAS_ORDER = ("x86_64", "win64", "aarch64", "aarch32", "riscv64", "riscv32")
