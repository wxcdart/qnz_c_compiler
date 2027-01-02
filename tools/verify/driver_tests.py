#!/usr/bin/env python3
"""Driver-level multi-file tests (T1) for the ZeroCC compiler binary.

Exercises the multi-input driver paths that the in-process unit suite
cannot reach:
  - multi-TU JIT execution (--run / default)
  - multi-TU AOT link (-o) + execution of the result
  - -c / -S: one object / assembly output per input
  - error cases: duplicate definition, missing main, -o with -c + multi

Run:  python3 tools/driver_tests.py     (requires `make build/bin/zerocc`)
"""
import sys
from pathlib import Path

# Make the tools package importable so we can use find_repo_root.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
import hashlib
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = find_repo_root()
DRIVER = os.path.join(ROOT, "test", "driver")
BIN = os.path.join(ROOT, "build", "bin", "zerocc")


def run_zerocc(args, cwd=None, timeout=120):
    p = subprocess.run([BIN] + args, capture_output=True, text=True,
                       cwd=cwd, timeout=timeout)
    return p.returncode, p.stdout, p.stderr


def src(name):
    return os.path.join(DRIVER, name)


def run_exe(path, timeout=30):
    return subprocess.run([path], capture_output=True, text=True, timeout=timeout)


RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append((name, ok))
    tag = "ok  " if ok else "FAIL"
    line = f"{tag} {name}"
    if detail and not ok:
        line += f"  ({detail})"
    print(line)


def expect_program(name, sources, expect_out=None, expect_rc=0):
    """Compile with both JIT and AOT and run the program."""
    exe = f"/tmp/zerocc_driver_{name}"
    rc, out, err = run_zerocc(sources + ["--run"])
    if expect_rc is not None and expect_rc != 0:
        check(name + "-jit", rc != 0, f"rc={rc} out={out!r} err={err!r}")
    else:
        ok = rc == expect_rc
        if expect_out is not None:
            ok = ok and expect_out in out
        check(name + "-jit", ok, f"rc={rc} out={out!r} err={err!r}")

    rc, out, err = run_zerocc(sources + ["-o", exe])
    ok = rc == 0
    if ok:
        r = run_exe(exe)
        ok = r.returncode == expect_rc
        if ok and expect_out is not None:
            ok = expect_out in r.stdout
        if ok:
            ok = (r.returncode == expect_rc)
        detail = f"link rc={rc} err={err!r}"
        if ok:
            detail = f"run rc={r.returncode} out={r.stdout!r} err={r.stderr!r}"
    check(name + "-aot", ok, detail)
    if os.path.exists(exe):
        os.unlink(exe)



def check_preprocessed_assembly(tmp):
    """Build assembly through ZeroCC without a host assembler and run its object."""
    work = Path(tmp) / "assembly input with spaces"
    work.mkdir()
    fixture = src("asm_stage.S")
    options = ["-I", src("asm_include"), "-DASM_ADD=2", "-DUNUSED_MACRO=1", "-UUNUSED_MACRO"]
    rc, _, err = run_zerocc(["-c", fixture, *options], cwd=work)
    default = work / "asm_stage.o"
    check("asm-S-default-object", rc == 0 and default.is_file(), f"rc={rc} err={err!r}")

    obj = work / "explicit output.o"
    dep = work / "assembly.d"
    rc, _, err = run_zerocc(["-c", fixture, *options, "-MD", "-MF", str(dep), "-o", str(obj)], cwd=work)
    ok = rc == 0 and obj.is_file() and dep.is_file()
    if ok:
        ok = obj.read_bytes()[:4] == b"\x7fELF" and "asm_stage_value.h" in dep.read_text()
    check("asm-S-flags-and-output", ok, f"rc={rc} err={err!r}")

    main_c = Path(tmp) / "asm_stage_main.c"
    main_c.write_text("extern int zc_asm_stage_value(void);\n"
                      "int main(void) { return zc_asm_stage_value() != 42; }\n")
    exe = Path(tmp) / "asm_stage"
    link_obj = Path(tmp) / "asm-stage-link.o"
    if default.is_file():
        shutil.copyfile(default, link_obj)
    rc, _, err = run_zerocc(["--bundled-sysroot", "-static", str(main_c), str(link_obj), "-o", str(exe)])
    check("asm-S-object-runs", rc == 0 and run_exe(exe).returncode == 0, f"rc={rc} err={err!r}")

    empty_path = str(work / "empty-path")
    env = dict(os.environ, PATH=empty_path)
    own = work / "own.o"
    assembled = subprocess.run([BIN, "-c", fixture, *options, "-o", str(own)],
                               env=env, capture_output=True, text=True, timeout=10)
    check("asm-S-own-assembler", assembled.returncode == 0 and default.is_file() and
          own.is_file() and own.read_bytes() == default.read_bytes(), assembled.stderr)

    # Compact independent reference with relocations, CIE-style label
    # differences, LEBs, suffix-sharing section names, and a hidden symbol.
    rel = work / "relocs.o"
    assembled = subprocess.run([BIN, "-c", src("asm_relocs.S"), "-o", str(rel)],
                               env=env, capture_output=True, text=True, timeout=10)
    # GNU binutils 2.38, `as --64` on ZeroCC's -E output, verification only.
    expected = "d22de3820d8626f7ed768fb5402fe87c766b07b46933718943b6c963bb7c8212"
    check("asm-S-relocatable-object-parity", assembled.returncode == 0 and rel.is_file() and
          hashlib.sha256(rel.read_bytes()).hexdigest() == expected, assembled.stderr)

    rejected_source = work / "unsupported.S"
    rejected_output = work / "unsupported.o"
    for name, text, message in (
        ("unsupported", ".text\n.unimplemented 123\n", "unsupported assembly directive"),
        ("missing-local", ".text\ncall .Lmissing\n", "undefined local assembly label"),
        ("bad-size", ".text\nfoo:\n.size foo, .-\n", "expected assembly symbol"),
    ):
        rejected_source.write_text(text)
        denied = subprocess.run([BIN, "-c", str(rejected_source), "-o", str(rejected_output)],
                                env=env, capture_output=True, text=True, timeout=10)
        check(f"asm-S-{name}", denied.returncode == 1 and not rejected_output.exists() and
              message in denied.stderr, denied.stderr)
    ordinary = work / "ordinary C.o"
    raw = subprocess.run([BIN, "-c", str(main_c), "-o", str(ordinary)],
                         env=env, capture_output=True, text=True, timeout=10)
    check("asm-S-no-new-C-assembler-dependency", raw.returncode == 0 and ordinary.is_file(), raw.stderr)


def check_reloc_table_capacity():
    """Past 16384 references were left unpatched; a full table must now fail."""
    with tempfile.TemporaryDirectory(prefix="zerocc-relocs-") as tmp:
        for kind, limit_text in (("str", "string and constant references"),
                                 ("data", "pointer initializers")):
            for count, fits in ((20000, True), (40000, False)):
                name = f"reloc-capacity-{kind}-{count}"
                source = Path(tmp) / f"{kind}{count}.c"
                source.write_text(reloc_capacity_source(kind, count))
                exe = os.path.join(tmp, f"{kind}{count}")
                rc, _, err = run_zerocc([str(source), "-o", exe])
                if fits:
                    result = run_exe(exe).returncode if rc == 0 else None
                    check(name, result == 0, f"compile={rc} return={result} err={err!r}")
                else:
                    check(name, rc != 0 and limit_text in err, f"rc={rc} err={err!r}")


def reloc_capacity_source(kind, count):
    """A program returning 0 only if all `count` strings read back correctly."""
    want = count * (count - 1) // 2
    head = "#include <stdlib.h>\n"
    if kind == "data":
        items = ",".join(f'"{i}"' for i in range(count))
        return (head + f"static const char *t[]={{{items}}};\n"
                f"int main(void){{long s=0;for(int i=0;i<{count};i++)s+=atol(t[i]);"
                f"return s!={want}L;}}\n")
    starts = range(0, count, 500)
    funcs = "".join(
        f"static long f{n}(void){{long s=0;"
        + "".join(f's+=atol("{i}");' for i in range(start, min(count, start + 500)))
        + "return s;}\n" for n, start in enumerate(starts))
    calls = "".join(f"s+=f{n}();" for n in range(len(starts)))
    return head + funcs + f"int main(void){{long s=0;{calls}return s!={want}L;}}\n"


def check_cmdline_macros(scratch):
    """-D'NAME(params)=body' defines a function-like macro, as GCC does."""
    defines = ["ID(x)=x", "EMPTY=", "STR(x)=#x", "XSTR(x)=STR(x)", "VALUE=42", "CAT(a,b)=a##b",
               "ADD(a, b)=((a)+(b))", "COUNT(...)=(int)(sizeof((int[]){__VA_ARGS__})/sizeof(int))",
               "ZERO()=0", "AGAIN(x)=x", "AGAIN(x)=((x)*2)", "TO_OBJECT(x)=x", "TO_OBJECT=6",
               "TO_FUNCTION=0", "TO_FUNCTION(x)=((x)+1)", "EQUALS=1==1", "NO_BODY_VALUE"]
    expect_program("cmdline-macros", [src("cmdline_macros.c"), *("-D" + d for d in defines)])


def check_jit_phase_reporting():
    """The verbose trace must be ordered and kept out of ordinary output."""
    single = os.path.join(DRIVER, "dlopen_embedded.c")
    main = os.path.join(DRIVER, "hello_main.c")
    helper = os.path.join(DRIVER, "hello_impl.c")
    execution = ["JIT phase: execute begin", "JIT phase: execute end"]
    cases = (
        ("single", [single], "dlopen-embedded ok", [
            f"JIT phase: compile begin: {single}", f"JIT phase: compile end: {single}",
        ]),
        ("multi", [main, helper], "result=42", [
            f"JIT phase: compile begin: {main}", f"JIT phase: compile end: {main}",
            f"JIT phase: compile begin: {helper}", f"JIT phase: compile end: {helper}",
            f"JIT phase: merge begin: {helper}", f"JIT phase: merge end: {helper}",
        ]),
    )
    for name, files, result, phases in cases:
        rc, out, err = run_zerocc(["--run", *files])
        check(f"jit-phase-quiet-{name}", rc == 0 and result in out and
              "JIT phase:" not in out + err, f"rc={rc} out={out!r} err={err!r}")
        rc, out, err = run_zerocc(["-v", "--run", *files])
        found = [line for line in err.splitlines() if line.startswith("JIT phase:")]
        check(f"jit-phase-verbose-{name}", rc == 0 and result in out and
              "JIT phase:" not in out and found == phases + execution,
              f"rc={rc} out={out!r} trace={found!r}")


def check_member_load_width(scratch):
    """Compare x86-64 memory widths in raw and GNU-assembled member reads."""
    fixture = os.path.join(ROOT, "test", "isa_qemu", "88_scalar_member_load_width.c")
    expected = {"read_flags": "DWORD", "masked_flags": "DWORD",
                "indexed_flags": "DWORD", "read_tag": "WORD",
                "read_code": "BYTE", "read_byte": "BYTE"}
    env = dict(os.environ, LC_ALL="C")
    gcc = shutil.which("gcc")
    objdump = shutil.which("objdump")
    if not gcc or not objdump:
        check("member-load-width-tools", False, "requires gcc and GNU objdump")
        return

    def tool(args):
        return subprocess.run(args, capture_output=True, text=True, timeout=45, env=env)

    ref = str(scratch / "members-gcc")
    p = tool([gcc, "-O2", fixture, "-o", ref])
    result = run_exe(ref) if p.returncode == 0 else p
    if not (p.returncode == result.returncode == 0 and result.stdout == "scalar member widths ok\n"):
        check("member-load-width-gcc", False, f"rc={result.returncode} err={result.stderr!r}")
        return
    for level in range(4):
        opt = f"-O{level}"
        for path in ("raw", "text"):
            name = f"member-load-width-{path}-{opt}"
            asm = str(scratch / "members.s")
            obj = str(scratch / "members.o")
            exe = str(scratch / "members")
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([opt, *args])
            if path == "text" and rc == 0:
                p = tool([gcc, "-c", asm, "-o", obj])
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            missing = []
            for fn, want in expected.items():
                insns = tool([objdump, "-d", "-Mintel", f"--disassemble={fn}", obj])
                # The small leaf functions only touch the frame spills and
                # one member. Ignore frame traffic when finding the latter.
                mem = re.findall(r"\b(BYTE|WORD|DWORD|QWORD) PTR \[([^\]]+)\]", insns.stdout)
                widths = [w for w, addr in mem if not re.search(r"\b(?:[er][bs]p)\b", addr)]
                if insns.returncode or widths != [want]:
                    missing.append(f"{fn}: {widths!r} != {[want]!r}")
            p = tool([gcc, "-no-pie", obj, "-o", exe])
            actual = run_exe(exe) if p.returncode == 0 else p
            ok = (not missing and p.returncode == 0 and
                  (actual.returncode, actual.stdout) == (result.returncode, result.stdout))
            check(name, ok, "; ".join(missing) or f"rc={actual.returncode} err={actual.stderr!r}")



def check_fib_edge_loop(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "89_fib_one_edge.c")
    obj, asm, exe = scratch / "fib-edge.o", scratch / "fib-edge.s", scratch / "fib-edge"
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("fib-edge-tools", False, "requires gcc and GNU objdump")
        return
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("pic", ["-O2", "-fPIC"], False),
              ("interpose", ["-O2", "-fsemantic-interposition"], False),
              ("no-sibling", ["-O2", "-fno-optimize-sibling-calls"], False),
              ("san", ["-O2", "-fsanitize=undefined"], False),
              ("frame", ["-O2", "-fno-omit-frame-pointer"], False)]
    hot = re.compile(r"lea\s+-0x1\(%r\w+\),%edi\ncall\s+[^\n]+\nadd\s+%rax,%r\w+\n"
                     r"sub\s+\$0x2,(%e\w+|%r\d+d)\ncmp\s+\$0x2,\1\njge\s+([0-9a-f]+)\b")
    for label, flags, transform in modes:
        for path in ("raw", "text"):
            name = f"fib-edge-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            env = {**os.environ, "ZC_RAW_AOT": "1", "ZC_VERIFY_IR_MODE": "aot"}
            p = subprocess.run([BIN, *flags, "-Dmain=fib_fixture_main", "-fverify-ir", *args],
                               env=env, capture_output=True, text=True, timeout=60)
            if path == "text" and p.returncode == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
            if p.returncode:
                check(name, False, p.stderr[:1200])
                continue
            errors = []
            for fn, match in (("loop_fib", transform), ("other_stride", False), ("weak_fib", False)):
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                ins = [(int(pc, 16), op.strip()) for pc, op in re.findall(r"(?m)^\s*([0-9a-f]+):\s+([^\n]+)", p.stdout)]
                ops = "\n".join(op for _, op in ins)
                calls = len(re.findall(r"(?m)^callq?\s", ops))
                jumps = [(pc, int(j[1], 16)) for pc, op in ins if (j := re.match(r"j\w+\s+([0-9a-f]+)\b", op))]
                loops = [(pc, dst) for pc, dst in jumps if dst < pc]
                if p.returncode or calls != (1 if match else 2) or len(loops) != int(match):
                    errors.append(f"{fn}: {calls} calls, {len(loops)} backedges")
                    continue
                if match:
                    leaf = re.match(r"cmp\s+\$0x2,%edi\njge\s+([0-9a-f]+)[^\n]*\nmovslq\s+%edi,%rax\nret\s*\n"
                                    r"sub\s+\$0x([0-9a-f]+),%rsp\n", ops)
                    edge = hot.search(ops)
                    if (not leaf or int(leaf[1], 16) != ins[4][0] or int(leaf[2], 16) % 16 != 8 or
                            not edge or int(edge[2], 16) != loops[0][1] or
                            ins[ops.count("\n", 0, edge.start())][0] != loops[0][1]):
                        errors.append(f"{fn}: no signed fast leaf, aligned frame, or direct staged dword backedge")
            if transform:
                p = subprocess.run([gcc, "-O2", "-Wl,-z,noexecstack", "-no-pie", src("fib_compact_oracle.c"),
                                    src("fib_compact_abi.S"), obj, "-o", exe], capture_output=True, text=True, timeout=30)
                if p.returncode:
                    errors.append(p.stderr[:1200])
                else:
                    p = run_exe(exe)
                    if p.returncode or p.stdout != "compact fib: 77 numerical and SysV ABI probes ok\n":
                        errors.append(f"oracle rc={p.returncode} stdout={p.stdout!r} stderr={p.stderr!r}")
            check(name, not errors, "; ".join(errors))


def check_scalar_reduce(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "90_scalar_reduce.c")
    obj, asm = str(scratch / "reduce.o"), str(scratch / "reduce.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("scalar-reduce-tools", False, "requires gcc and GNU objdump")
        return
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False)]
    for label, flags, matched in modes:
        for path in ("raw", "text"):
            name = f"scalar-reduce-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([*flags, *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn in ("reduce_scale2", "reduce_volatile", "reduce_byte"):
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                text = p.stdout
                cmov = len(re.findall(r"\bcmov(?:g|le)\s", text))
                data_loads = len(re.findall(r"\bmov\s+\([^\n]*\),%", text))
                branches = len(re.findall(r"\bj(?!mp)[a-z]+\s", text))
                signs = len(re.findall(r"\bmovslq\s", text))
                want_cmov = int(matched and fn == "reduce_scale2")
                shape_ok = cmov == want_cmov
                if want_cmov:
                    shape_ok &= data_loads == 1 and branches == 2
                if matched and fn == "reduce_byte":
                    shape_ok &= signs <= 2 and bool(re.search(r"\bmovzbq\s+\(", text))
                if p.returncode or f"<{fn}>:" not in text or not shape_ok:
                    errors.append(f"{fn}: cmov={cmov}, loads={data_loads}, branches={branches}, sext={signs}")
            check(name, not errors, "; ".join(errors))


def check_scan_byte_mul33(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "91_scan_byte_mul33.c")
    obj, asm = str(scratch / "scan.o"), str(scratch / "scan.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("scan-byte-tools", False, "requires gcc and GNU objdump")
        return
    for level in (2, 3):
        strict_env = dict(os.environ, ZC_VERIFY_IR_MODE="aot")
        p = subprocess.run([BIN, f"-O{level}", "-fverify-ir", "-c", fixture, "-o", obj],
                           env=strict_env, capture_output=True, text=True, timeout=30)
        check(f"scan-byte-strict-aot-O{level}", p.returncode == 0, p.stderr)
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False)]
    for label, flags, matched in modes:
        for path in ("raw", "text"):
            name = f"scan-byte-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([*flags, *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn in ("scan_mix", "scale_signed", "scale_unsigned", "scale_other", "scale_narrow"):
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                text = p.stdout
                shifts = len(re.findall(r"\bshl\s+\$0x5,", text))
                mul = len(re.findall(r"\bimul\s", text))
                sext = len(re.findall(r"\bmovsb[ql]\s", text))
                loads = len(re.findall(r"\bmovzbq\s+\(", text))
                want_shift = int(matched and fn not in ("scale_other", "scale_narrow"))
                shape_ok = shifts == want_shift and mul == int(not want_shift) + int(fn == "scan_mix")
                if matched and fn == "scan_mix":
                    signed_load = len(re.findall(r"\bmovsbq\s+\(", text))
                    shape_ok &= sext == signed_load == 1 and loads == 0
                if p.returncode or f"<{fn}>:" not in text or not shape_ok:
                    errors.append(f"{fn}: shift5={shifts}, mul={mul}, byte extensions={sext}, loads={loads}")
            check(name, not errors, "; ".join(errors))


def check_halfword_extends(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "x86_halfword_extend.c")
    obj, asm = str(scratch / "halfword.o"), str(scratch / "halfword.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("halfword-extend-tools", False, "requires gcc and GNU objdump")
        return
    for level in (2, 3):
        for path in ("raw", "text"):
            name = f"halfword-extend-{path}-O{level}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([f"-O{level}", "-fverify-ir", *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for suffix in ("signed_reuse", "unsigned_reuse", "change_kind", "mixed_join"):
                fn = f"halfword_{suffix}"
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                signed = len(re.findall(r"\bmovsw[lq]\s", p.stdout))
                zero_reg = len(re.findall(r"\bmovzw[lq]\s+%", p.stdout))
                word_load = len(re.findall(r"\bmovzw[lq]\s+[^%,]*\(", p.stdout))
                if suffix in ("signed_reuse", "unsigned_reuse"):
                    ok = signed == int(suffix == "signed_reuse") and zero_reg == 0 and word_load == 1
                else:
                    ok = zero_reg > 0  # sign-to-zero or full-width join still needs truncation
                if p.returncode or f"<{fn}>:" not in p.stdout or not ok:
                    errors.append(f"{fn}: sext={signed}, reg zext={zero_reg}, word loads={word_load}")
            check(name, not errors, "; ".join(errors))


def check_scan_cursor_oracle(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "103_scan_cursor.c")
    obj, asm, exe = scratch / "scan-cursor.o", scratch / "scan-cursor.s", scratch / "scan-cursor"
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("scan-cursor-tools", False, "requires gcc and GNU objdump")
        return
    expected = "scan cursor: 87720 modulo, 1020 defined signed\n"
    for opt in (2, 3):
        for path in ("raw", "text"):
            name = f"scan-cursor-oracle-{path}-O{opt}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            env = {**os.environ, "ZC_RAW_AOT": "1", "ZC_VERIFY_IR_MODE": "aot"}
            p = subprocess.run([BIN, f"-O{opt}", "-fverify-ir", *args], env=env,
                               capture_output=True, text=True, timeout=60)
            if path == "text" and p.returncode == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
            if p.returncode:
                check(name, False, p.stderr[:1200])
                continue
            errors = []
            for fn in ("signed", "wrap", "unsigned_byte", "volatile", "near"):
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble=cursor_{fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                ins = [(int(pc, 16), op.strip()) for pc, op in re.findall(r"(?m)^\s*([0-9a-f]+):\s+([^\n]+)", p.stdout)]
                edges = [(pc, int(j[1], 16)) for pc, op in ins if
                         (j := re.match(r"jne\s+([0-9a-f]+)\b", op)) and int(j[1], 16) < pc]
                matched = fn not in ("volatile", "near")
                if p.returncode or not ins or len(edges) != int(matched):
                    errors.append(f"{fn}: unexpected cursor backedge")
                elif matched:
                    hi, lo = edges[0]
                    hot = "\n".join(op for pc, op in ins if lo <= pc <= hi)
                    load = "movzbq" if fn == "unsigned_byte" else "movsbq"
                    entry = re.match(rf"{load}\s+\((%r\w+)\),(%r\w+)", hot)
                    if (not entry or not re.search(rf"\bcmp\s+%r\w+,{entry[2]}\b", hot) or
                            not re.search(rf"\badd\s+\$0x1,{entry[1]}\n"
                                          rf"cmp\s+%r\w+,{entry[1]}\njne\s+", hot) or
                            re.search(r"\(%r(?:sp|bp)\)", hot) or
                            len(re.findall(r"\bmov[sz]bq\s", hot)) != 1 or len(re.findall(r"\([^\n]+\)", hot)) != 1):
                        errors.append(f"{fn}: hot loop does not contain exactly one register-based byte load")
            p = subprocess.run([gcc, "-Wl,-z,noexecstack", "-no-pie", obj, "-o", exe],
                               capture_output=True, text=True, timeout=30)
            if p.returncode:
                errors.append(p.stderr[:1200])
            else:
                p = run_exe(exe)
                if p.returncode or p.stdout != expected:
                    errors.append(f"oracle rc={p.returncode} stdout={p.stdout!r} stderr={p.stderr!r}")
            check(name, not errors, "; ".join(errors))


def check_unsigned_mix(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "92_unsigned_hash_mix.c")
    obj, asm = str(scratch / "hash-mix.o"), str(scratch / "hash-mix.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("hash-mix-tools", False, "requires gcc and GNU objdump")
        return
    for level in (2, 3):
        env = dict(os.environ, ZC_VERIFY_IR_MODE="aot")
        p = subprocess.run([BIN, f"-O{level}", "-fverify-ir", "-c", fixture, "-o", obj],
                           env=env, capture_output=True, text=True, timeout=30)
        check(f"hash-mix-strict-aot-O{level}", p.returncode == 0, p.stderr)
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False)]
    for label, flags, matched in modes:
        for path in ("raw", "text"):
            name = f"hash-mix-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([*flags, *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn, imm in (("mix_exact", "1b"), ("mix_edge", "3f"), ("mix_near", ""), ("mix_volatile", "")):
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                text = p.stdout
                rotates = re.findall(r"\brol\s+\$0x([0-9a-f]+),", text)
                want_rotate = matched and imm
                if p.returncode or f"<{fn}>:" not in text or rotates != ([imm] if want_rotate else []):
                    errors.append(f"{fn}: rotates={rotates!r}")
                    continue
                if want_rotate:
                    insns = re.findall(r"^\s*([0-9a-f]+):\s+([^\n]+)", text, re.M)
                    back = [(int(pc, 16), int(m.group(1), 16)) for pc, op in insns
                            if (m := re.match(r"jne\s+([0-9a-f]+)", op)) and int(m.group(1), 16) < int(pc, 16)]
                    if len(back) != 1 or any("(" in op for pc, op in insns if back[0][1] <= int(pc, 16) <= back[0][0]):
                        errors.append(f"{fn}: expected a register-only loop")
            check(name, not errors, "; ".join(errors))


def check_byte_zero_branch(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "93_byte_zero_branch.c")
    obj, asm = str(scratch / "byte-branch.o"), str(scratch / "byte-branch.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("byte-branch-tools", False, "requires gcc and GNU objdump")
        return
    for level in range(4):
        for path in ("raw", "text"):
            name = f"byte-branch-{path}-O{level}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([f"-O{level}", *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn, direct in (("count_unmarked", "jne"), ("until_marked", "je"),
                               ("keep_boolean", ""), ("count_primes", "jne")):
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={fn}", obj],
                                   capture_output=True, text=True, timeout=30)
                text = p.stdout
                materialized = bool(re.search(r"\bset(?:e|ne)\s", text))
                if level >= 2 and direct:
                    shape = (not materialized and bool(re.search(r"\bmovzbq\s+\([^\n]*\),(%[a-z0-9]+)\s*\n"
                             r"\s*[a-f0-9]+:\s*test\s+\1,\1\s*\n\s*[a-f0-9]+:\s*" + direct + r"\s", text)))
                else:
                    shape = materialized
                if p.returncode or f"<{fn}>:" not in text or not shape:
                    errors.append(f"{fn}: materialized={materialized}, expected direct={direct or 'none'}")
            check(name, not errors, "; ".join(errors))


def check_signed_comparator(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "94_signed_comparator.c")
    obj, asm = str(scratch / "threeway.o"), str(scratch / "threeway.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("threeway-tools", False, "requires gcc and GNU objdump")
        return
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("debug", ["-O2", "-g"], False), ("san", ["-O2", "-fsanitize=undefined"], False),
              ("frame", ["-O2", "-fno-omit-frame-pointer"], False)]
    for label, flags, matched in modes:
        for path in ("raw", "text"):
            name = f"threeway-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([*flags, *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn in ("exact", "typed", "unsigned", "volatile", "alternate", "reversed", "effect"):
                sym = f"compare_{fn}"
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={sym}", obj],
                                   capture_output=True, text=True, timeout=30)
                text = p.stdout
                cmov = bool(re.search(r"\bcmovg\s", text))
                hits = matched and fn in ("exact", "typed")
                if p.returncode or f"<{sym}>:" not in text or cmov != hits:
                    errors.append(f"{sym}: cmov={cmov}, expected={hits}")
                elif hits and (len(re.findall(r"\bcmp\s", text)) != 1 or "%rsp" in text or "%rbp" in text or
                               re.findall(r"\bmov\s+\((%r[ds]i)\),", text) != ["%rdi", "%rsi"] or
                               re.search(r"\b(j[a-z]+|call)\s", text)):
                    errors.append(f"{sym}: expected two direct loads and one compare, no spills or branches")
            check(name, not errors, "; ".join(errors))


def check_scalar_matmul_nest(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "96_scalar_matmul_nest.c")
    obj, asm = str(scratch / "matmul-nest.o"), str(scratch / "matmul-nest.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("matmul-nest-tools", False, "requires gcc and GNU objdump")
        return
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False),
              ("frame", ["-O2", "-fno-omit-frame-pointer"], False)]
    for label, flags, matched in modes:
        for path in ("raw", "text"):
            name = f"matmul-nest-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([*flags, *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn in ("exact", "one", "volatile", "alias", "short", "zero"):
                sym = f"matmul_{fn}"
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={sym}", obj],
                                   capture_output=True, text=True, timeout=30)
                insns = [(int(pc, 16), op) for pc, op in re.findall(r"^\s*([0-9a-f]+):\s+([^\n]+)", p.stdout, re.M)]
                branches = [(pc, int(m.group(1), 16)) for pc, op in insns
                            if (m := re.match(r"jne\s+([0-9a-f]+)", op)) and int(m.group(1), 16) < pc]
                bodies = [[op for ip, op in insns if start <= ip <= pc] for pc, start in branches]
                dots = [[op.split()[0] for op in body] for body in bodies
                        if not any("%rsp" in op or "%rbp" in op for op in body)]
                scalar = ["movsd", "movsd", "mulsd", "add", "add", "addsd", "cmp", "jne"]
                packed = ["movsd", "shufps", "movups", "mulpd", "add", "add", "addpd", "cmp", "jne"]
                four = ["movsd", "shufps", "movaps" if path == "raw" else "movapd",
                        "movups", "mulpd", "movups", "mulpd",
                        "add", "add", "addpd", "addpd", "cmp", "jne"]
                mxc = bool(re.search(r"\bstmxcsr\s", p.stdout))
                if p.returncode or f"<{sym}>:" not in p.stdout:
                    errors.append(f"{sym}: no disassembly")
                elif matched and fn == "exact":
                    if dots.count(scalar) != 1 or dots.count(packed) != 1 or dots.count(four) != 1 or not mxc:
                        errors.append(f"{sym}: expected masked four-column dot, pair tail and scalar tail/fallback")
                elif matched and fn == "one":
                    if dots.count(scalar) != 1 or packed in dots or four in dots or mxc:
                        errors.append(f"{sym}: expected scalar-only pointer nest for one column")
                elif scalar in dots or packed in dots or four in dots or mxc:
                    errors.append(f"{sym}: expected generic lowering")
            check(name, not errors, "; ".join(errors))



def check_aarch64_call_stage(scratch):
    readelf = shutil.which("readelf")
    if not readelf:
        check("aarch64-call-stage-tools", False, "requires readelf for raw AArch64 ELF")
        return
    obj = scratch / "aarch64-call-stage.o"
    fixture = src("arm64_call_stage.c")
    for level in range(4):
        name = f"aarch64-call-stage-raw-O{level}"
        p = subprocess.run([BIN, "--target", "aarch64", f"-O{level}", "-fverify-ir", "-c", fixture, "-o", obj],
                           env={**os.environ, "ZC_RAW_AOT": "1", "ZC_VERIFY_IR_MODE": "aot"},
                           capture_output=True, text=True, timeout=120)
        if p.returncode:
            check(name, False, p.stderr)
            continue
        p = subprocess.run([readelf, "-W", "-S", obj], capture_output=True, text=True, timeout=30)
        section = re.search(r"\]\s+\.text\s+PROGBITS\s+\w+\s+(\w+)\s+(\w+)", p.stdout)
        if p.returncode or not section:
            check(name, False, "no .text section for AArch64 object")
            continue
        offset, size = (int(v, 16) for v in section.groups())
        data = obj.read_bytes()[offset:offset + size]
        insns = [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]
        # The prologue/epilogue legitimately adjust SP by aligned amounts.
        # Reject the old 8-byte register staging and any unaligned SP
        # immediate adjustment; require both direct and indirect calls.
        legacy = {0xf81f8fe0, 0xf84087e0}
        bad = [w for w in insns if (w & ~31) in legacy or
               ((w & 0xff8003ff) in (0x910003ff, 0xd10003ff)
                and not (w & (1 << 22)) and ((w >> 10) & 15))]
        direct = any((w & 0xfc000000) == 0x94000000 for w in insns)
        indirect = any((w & 0xfffffc1f) == 0xd63f0000 for w in insns)
        check(name, not bad and direct and indirect,
              f"misaligned words: {[hex(w) for w in bad]}, BL={direct}, BLR={indirect}")


def check_aarch64_matmul(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "96_scalar_matmul_nest.c")
    asm = scratch / "arm64-matmul-nest.s"
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False),
              ("frame", ["-O2", "-fno-omit-frame-pointer"], False),
              ("debug", ["-O2", "-g"], False)]
    for label, flags, matched in modes:
        name = f"matmul-nest-aarch64-{label}"
        rc, _, err = run_zerocc(["--target", "aarch64", *flags, "-S", fixture, "-o", str(asm)])
        if rc:
            check(name, False, f"compile rc={rc} err={err!r}")
            continue
        text = asm.read_text()
        errors = []
        for fn in ("exact", "one", "volatile", "alias", "short", "zero"):
            sym = f"matmul_{fn}"
            body = re.search(rf"(?ms)^{sym}:\n(.*?)(?=^\s*\.globl\s|\Z)", text)
            if not body:
                errors.append(f"{sym}: no assembly")
                continue
            code = body[1]
            dots = []
            packed = quad = 0
            for edge in re.finditer(r"(?m)^\s*b\.ne\s+(\.L\w+)\s*$", code):
                start = re.search(rf"(?m)^{re.escape(edge[1])}:$", code[:edge.start()])
                if start:
                    loop = code[start.end():edge.start()]
                    ops = re.findall(r"(?m)^\s+([a-z0-9.]+)\s", loop)
                    if ops == ["ldr", "ldr", "fmul", "add", "add", "fadd", "cmp"] and "[sp" not in loop:
                        dots.append(loop)
                    if ops == ["ld1r", "ld1", "fmul", "add", "add", "fadd", "cmp"] and "[sp" not in loop:
                        packed += 1
                    if (ops == ["ld1r", "ld1", "add", "ld1", "fmul", "fmul",
                                "add", "add", "fadd", "fadd", "cmp"] and "[sp" not in loop):
                        quad += 1
                        if not re.match(r"\s*st1\s+\{v[0-9]+\.2d\}[^\n]+\n"
                                        r"\s*add[^\n]+\n\s*st1\s+\{v[0-9]+\.2d\}", code[edge.end():]):
                            errors.append(f"{sym}: quad exit must store two 8-byte-element pairs")
            expect_packed = int(matched and fn == "exact")
            expect_scalar = 2 if expect_packed else int(matched and fn == "one")
            if len(dots) != expect_scalar or packed != expect_packed or quad != expect_packed:
                errors.append(f"{sym}: scalar dots {len(dots)}/{expect_scalar}, "
                              f"pair dots {packed}/{expect_packed}, quad dots {quad}/{expect_packed}")
            guard = re.findall(r"(?m)^\s*mrs\s+x[0-9]+, fpcr$", code)
            stores = re.findall(r"\bst1\s+\{v[0-9]+\.2d\}", code)
            if len(guard) != expect_packed or len(stores) != 3 * expect_packed:
                errors.append(f"{sym}: expected {expect_packed} FPCR reads and {3 * expect_packed} structured pair stores")
            if expect_packed and re.search(r"\b(?:ldr|str)\s+q[0-9]+", code):
                errors.append(f"{sym}: 16-byte element access would need extra alignment")
            if expect_packed:
                gate = re.search(r"mrs\s+(x[0-9]+), fpcr\s+movz\s+(x[0-9]+), #40711\s+"
                                 r"and\s+\1, \1, \2\s+cmp\s+\1, #0\s+b\.ne\s+(\.L\w+)", code)
                if not gate:
                    errors.append(f"{sym}: expected all trap-enable and alternative-FP bits in the entry guard")
                else:
                    slow = re.search(rf"(?m)^{re.escape(gate[3])}:$", code[gate.end():])
                    tail = code[gate.end() + slow.end():] if slow else ""
                    if not tail or re.search(r"\b(?:ld1r?|st1)\b", tail) or "fadd" not in tail:
                        errors.append(f"{sym}: guarded path must run the full scalar nest")
            if (expect_scalar and re.search(r"\b(?:fmadd|fmla)\b", code)) or re.search(r"\bmsr\s+fpcr\b", code):
                errors.append(f"{sym}: unexpected fused arithmetic or FPCR write")
        check(name, not errors, "; ".join(errors))


def check_matmul_packed_env(scratch):
    if not sys.platform.startswith("linux"):
        return  # this test uses Linux SIGFPE/SysV x86-64
    gcc = shutil.which("gcc")
    if not gcc:
        check("matmul-env-tools", False, "requires GCC for the independent SSE2 and signal oracle")
        return
    obj, asm = str(scratch / "matmul-env.o"), str(scratch / "matmul-env.s")
    exe = str(scratch / "matmul-env")
    for level in range(4):
        for path in ("raw", "text"):
            name = f"matmul-env-{path}-O{level}"
            fixture = src("matmul_packed_kernel.c")
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([f"-O{level}", *args])
            if not rc and path == "text":
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if not rc:
                p = subprocess.run([gcc, "-O2", "-ffp-contract=off", "-no-pie", src("matmul_packed_env.c"), obj,
                                    "-o", exe], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile/link rc={rc} err={err!r}")
                continue
            p = subprocess.run([exe], capture_output=True, text=True, timeout=30)
            check(name, p.returncode == 0 and p.stdout == "packed matmul environment ok\n",
                  f"rc={p.returncode} stdout={p.stdout!r} stderr={p.stderr!r}")


def check_matmul_quad_env(scratch):
    if not sys.platform.startswith("linux"):
        return  # this test uses Linux SIGFPE/SysV x86-64
    gcc = shutil.which("gcc")
    if not gcc:
        check("matmul-quad-env-tools", False, "requires GCC for the independent SSE2 and signal oracle")
        return
    obj, asm, exe = (str(scratch / f"matmul-quad.{ext}") for ext in ("o", "s", "run"))
    for cols in range(4, 12):
        for level in range(4):
            for path in ("raw", "text"):
                name = f"matmul-quad-env-cols{cols}-{path}-O{level}"
                define = f"-DMATMUL_COLS={cols}"
                outfile = ["-c", "-o", obj] if path == "raw" else ["-S", "-o", asm]
                rc, _, err = run_zerocc([f"-O{level}", define, *outfile, src("matmul_quad_kernel.c")])
                if not rc and path == "text":
                    p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                    rc, err = p.returncode, p.stderr
                if not rc:
                    p = subprocess.run([gcc, "-O2", "-ffp-contract=off", "-no-pie", define,
                                        src("matmul_quad_env.c"), obj, "-o", exe],
                                       capture_output=True, text=True, timeout=30)
                    rc, err = p.returncode, p.stderr
                if rc:
                    check(name, False, f"compile/link rc={rc} err={err!r}")
                    continue
                p = subprocess.run([exe], capture_output=True, text=True, timeout=30)
                check(name, p.returncode == 0 and p.stdout == "four-column matmul environment ok\n",
                      f"rc={p.returncode} stdout={p.stdout!r} stderr={p.stderr!r}")


def check_struct_conditional_addr(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "97_struct_conditional_addr.c")
    obj, asm = str(scratch / "struct-addr.o"), str(scratch / "struct-addr.s")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("struct-addr-tools", False, "requires gcc and GNU objdump")
        return
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False)]
    for label, flags, matched in modes:
        for path in ("raw", "text"):
            name = f"struct-addr-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            rc, _, err = run_zerocc([*flags, *args])
            if path == "text" and rc == 0:
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                rc, err = p.returncode, p.stderr
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            errors = []
            for fn, shift in (("signed", "sar"), ("unsigned", "shr"), ("neighbor", "shr"), ("two_arms", "shr")):
                sym = f"struct_{fn}"
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={sym}", obj],
                                   capture_output=True, text=True, timeout=30)
                imuls = len(re.findall(r"\bimul\s", p.stdout))
                hits = matched and fn in ("signed", "unsigned")
                if p.returncode or f"<{sym}>:" not in p.stdout or not re.search(r"\b" + shift + r"\s", p.stdout):
                    errors.append(f"{sym}: expected {shift} in {path} object")
                elif (hits and imuls != 1) or (not hits and imuls < 2):
                    errors.append(f"{sym}: address multiplies={imuls}, expected {'one' if hits else 'at least two'}")
                elif hits:
                    insns = [(int(pc, 16), op) for pc, op in re.findall(r"^\s*([0-9a-f]+):\s+([^\n]+)", p.stdout, re.M)]
                    backedges = [(pc, int(j.group(1), 16)) for pc, op in insns
                                 if (j := re.match(r"jne\s+([0-9a-f]+)", op)) and int(j.group(1), 16) < pc]
                    loop = "\n".join(op for ip, op in insns if len(backedges) == 1 and backedges[0][1] <= ip <= backedges[0][0])
                    if not loop or re.search(r"%r(?:sp|bp)|\bimul\b", loop) or any(
                            not re.search(rf"0x{off}\(%r[a-z0-9]+\)", loop) for off in ("8", "10", "14")):
                        errors.append(f"{sym}: expected register-only cursor with folded field offsets")
            check(name, not errors, "; ".join(errors))


def check_lp64_cross_struct_addr(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "97_struct_conditional_addr.c")
    asm = scratch / "struct-addr-lp64.s"
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False), ("debug", ["-O2", "-g"], False)]
    for target in ("aarch64", "riscv64"):
        for label, flags, matched in modes:
            name = f"struct-addr-{target}-{label}"
            rc, _, err = run_zerocc(["--target", target, *flags, "-S", fixture, "-o", str(asm)])
            if rc:
                check(name, False, f"compile rc={rc} err={err!r}")
                continue
            text = asm.read_text()
            errors = []
            for fn, arith in (("signed", True), ("unsigned", False), ("neighbor", False), ("two_arms", False)):
                sym = f"struct_{fn}"
                body = re.search(rf"(?ms)^{sym}:\n(.*?)(?=^\s*\.globl\s|\Z)", text)
                shift = ("asr" if arith else "lsr") if target == "aarch64" else ("srai?" if arith else "srli?")
                if not body or not re.search(rf"\b{shift}\s", body[1]):
                    errors.append(f"{sym}: no body or expected shift {shift}")
                    continue
                muls = len(re.findall(r"(?m)^\s*mul\s", body[1]))
                same_element = matched and fn in ("signed", "unsigned")
                if target == "aarch64":
                    pairs = re.findall(r"(?m)^\s*ldp\s+x[0-9]+, x[0-9]+, \[x[0-9]+\]$", body[1])
                    if len(pairs) != int(same_element):
                        errors.append(f"{sym}: expected {int(same_element)} non-writeback LDPs")
                    if same_element and (re.search(r"(?m)^\s*stp\s", body[1]) or
                                         not re.search(r"str\s+x[0-9]+, \[x[0-9]+\].*?"
                                                       r"str\s+x[0-9]+, \[x[0-9]+, #8\]", body[1], re.S)):
                        errors.append(f"{sym}: expected unpaired ordered x/y stores")
                if (same_element and muls != 1) or (not same_element and muls < 2):
                    errors.append(f"{sym}: address multiplies={muls}, expected {'one' if same_element else 'at least two'}")
                elif same_element:
                    code = body[1]
                    offsets = all(re.search(rf", #{off}\]" if target == "aarch64" else
                                            rf"\b{off}\([a-z0-9]+\)", code) for off in (8, 16, 20))
                    if not offsets or re.search(r"\[sp[\],]|\(sp\)", code):
                        errors.append(f"{sym}: expected all three displacements with no frame traffic")
            check(name, not errors, "; ".join(errors))


def check_x86_scalar_copy(scratch):
    fixture = os.path.join(ROOT, "test", "isa_qemu", "102_scalar_copy_overlap.c")
    gcc, objdump = shutil.which("gcc"), shutil.which("objdump")
    if not gcc or not objdump:
        check("x86-scalar-copy-tools", False, "requires gcc and GNU objdump")
        return
    asm, obj, exe = scratch / "copy.s", scratch / "copy.o", scratch / "copy"
    modes = [(f"O{lv}", [f"-O{lv}"], lv >= 2) for lv in range(4)]
    modes += [("san", ["-O2", "-fsanitize=undefined"], False),
              ("frame", ["-O2", "-fno-omit-frame-pointer"], False),
              ("debug", ["-O2", "-g"], False)]
    # One scaled dword load, multiply/add/store in that order, then the
    # same index advances and the one signed backedge returns to the load.
    hot = re.compile(r"mov\s+\(%r\w+,(%r\w+),4\),(%e\w+|%r\d+d)\n"
                     r"imul\s+(?:%e\w+|%r\d+d),\2\nadd\s+\$0x1,\2\n"
                     r"mov\s+\2,\(%r\w+,\1,4\)\nadd\s+\$0x1,\1\n"
                     r"cmp\s+%r\w+,\1\njl\s+([0-9a-f]+)\b")
    for label, flags, enabled in modes:
        for path in ("raw", "text"):
            name = f"x86-scalar-copy-{path}-{label}"
            args = ["-c", fixture, "-o", obj] if path == "raw" else ["-S", fixture, "-o", asm]
            env = {**os.environ, "ZC_RAW_AOT": "1", "ZC_VERIFY_IR_MODE": "aot"}
            p = subprocess.run([BIN, "--target", "x86-64", *flags, "-fverify-ir", *args],
                               env=env, capture_output=True, text=True, timeout=60)
            if path == "text" and p.returncode == 0:
                if label == "debug":
                    # Check debug GNU emission directly: the preexisting
                    # debug .file/.loc formatting is not accepted by gas.
                    text = asm.read_text()
                    ok = all(f"scalar_copy_{s}:" in text for s in ("s", "u", "neighbor", "volatile", "ms"))
                    check(name, ok and "\timull\t" not in text, "debug text took the compact path")
                    continue
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
            if p.returncode:
                check(name, False, p.stderr[:1200])
                continue
            errors = []
            for suffix in ("s", "u", "neighbor", "volatile", "ms"):
                sym = f"scalar_copy_{suffix}"
                p = subprocess.run([objdump, "-d", "--no-show-raw-insn", f"--disassemble={sym}", obj],
                                   capture_output=True, text=True, timeout=30)
                ins = re.findall(r"(?m)^\s*([0-9a-f]+):\s+([^\n]+)", p.stdout)
                ops = "\n".join(op for _, op in ins)
                hits = [m for m in hot.finditer(ops) if
                        int(m[3], 16) == int(ins[ops.count("\n", 0, m.start())][0], 16)]
                # Sprint 1410: at -O2/-O3 the s/u loops vectorize with a
                # runtime-scalar splat plus alias guard to the scalar
                # clone (the oracle below still checks overlap); the
                # closed scalar hot loop is the clone, not the main path.
                vec = "pmulld" in ops and "paddd" in ops
                want_vec = enabled and suffix in ("s", "u")
                if p.returncode or not ins or vec != want_vec or \
                        (not want_vec and hits):
                    errors.append(f"{sym}: unexpected loop shape")
            if enabled:
                p = subprocess.run([gcc, "-no-pie", obj, "-o", exe], capture_output=True, text=True, timeout=30)
                if p.returncode:
                    errors.append(p.stderr)
                else:
                    p = run_exe(exe)
                    expected = "scalar copy: 9430 defined signed, 11830 unsigned whole buffers\n"
                    if p.returncode or p.stdout != expected:
                        errors.append(f"oracle rc={p.returncode} stdout={p.stdout!r} stderr={p.stderr!r}")
            check(name, not errors, "; ".join(errors))


def check_x86_inline_text_alignment(scratch):
    """Keep the inline label aligned after TU merge and ELF placement."""
    fixture = str(Path(ROOT) / "test" / "asm" / "asm_p2align5.c")
    main_c = scratch / "align_main.c"
    main_c.write_text("extern int zc_inline_align_check(void);\n"
                      "int main(void) { return zc_inline_align_check(); }\n")
    provider = ["-O2", "-DZC_ALIGN_PROVIDER", fixture]
    rc, _, err = run_zerocc(["--run", str(main_c), *provider])
    check("p2align5-multi-tu-jit", rc == 0, f"rc={rc} err={err!r}")

    readelf = shutil.which("readelf")
    gcc = shutil.which("gcc")
    exe = str(scratch / "align_exe")
    asm = str(scratch / "align.s")
    rc, _, err = run_zerocc(["-O2", "-S", fixture, "-o", asm])
    if rc == 0 and gcc:
        cc = subprocess.run([gcc, "-no-pie", asm, "-o", exe],
                            capture_output=True, text=True, timeout=30)
        rc, err = cc.returncode, cc.stderr
        if rc == 0:
            rc = run_exe(exe).returncode
    check("p2align5-text", rc == 0, f"rc={rc} err={err!r}")

    for name, flags, expected in (
        ("default", [], {".text": 32, ".text.zc_align": 32}),
        ("split", ["-ffunction-sections"], {".text.default_address": 32,
         ".text.zc_align": 32, ".text.zc_inline_align_check": 16}),
    ):
        obj = str(scratch / f"align-{name}.o")
        cmd = [BIN, *provider, *flags, "-c", "-o", obj]
        raw = subprocess.run(cmd, env={**os.environ, "ZC_RAW_AOT": "1"},
                             capture_output=True, text=True, timeout=30)
        ok = raw.returncode == 0
        detail = raw.stderr
        if ok and readelf:
            sec = subprocess.run([readelf, "-WS", obj], capture_output=True,
                                 text=True, timeout=30)
            sections = {}
            for line in sec.stdout.splitlines():
                m = re.match(r"^\s*\[\s*\d+\]\s+(\.text\S*)\s+PROGBITS\s+"
                             r"(?:\S+\s+){4}(\S+)\s+\d+\s+\d+\s+(\d+)$", line)
                if m:
                    sections[m[1]] = (m[2], int(m[3]))
            ok = sec.returncode == 0 and all(sections.get(s) == ("AX", a)
                                             for s, a in expected.items())
            detail = repr(sections)
        check(f"p2align5-{name}-elf", ok, detail)
        rc, _, err = run_zerocc(["--bundled-sysroot", "-static", str(main_c), obj, "-o", exe])
        check(f"p2align5-{name}-own-link", rc == 0 and run_exe(exe).returncode == 0, err)
        if gcc:
            cc = subprocess.run([gcc, "-no-pie", str(main_c), obj, "-o", exe],
                                capture_output=True, text=True, timeout=30)
            check(f"p2align5-{name}-gnu-link", cc.returncode == 0 and run_exe(exe).returncode == 0,
                  cc.stderr)


def check_grouped_brace_address(scratch):
    """Consume balanced address groups without swallowing brace delimiters."""
    fixture = str(Path(ROOT) / "test" / "jit" / "grouped_brace_address_offset.c")
    rc, _, err = run_zerocc(["-O2", "--run", fixture])
    check("brace-grouped-address-jit", rc == 0, f"rc={rc} err={err!r}")
    obj = str(scratch / "brace-address.o")
    exe = str(scratch / "brace-address")
    rc, _, err = run_zerocc(["-O2", "-c", fixture, "-o", obj])
    if rc == 0:
        rc, _, err = run_zerocc(["--bundled-sysroot", "-static", obj, "-o", exe])
        if rc == 0:
            rc = run_exe(exe).returncode
    check("brace-grouped-address-raw", rc == 0, f"rc={rc} err={err!r}")
    asm = str(scratch / "brace-address.s")
    rc, _, err = run_zerocc(["-O2", "-S", fixture, "-o", asm])
    gcc = shutil.which("gcc")
    if rc == 0 and gcc:
        text = subprocess.run([gcc, "-no-pie", asm, "-o", exe],
                              capture_output=True, text=True, timeout=30)
        rc, err = text.returncode, text.stderr
        if rc == 0:
            rc = run_exe(exe).returncode
    check("brace-grouped-address-text", rc == 0, f"rc={rc} err={err!r}")

    bad = scratch / "brace-address-bad.c"
    for name, expr, diagnostic in (
        ("missing-close", "((&a[0]) + 1", "unclosed parentheses in brace address initializer"),
        ("extra-close", "((&a[0]) + 1))", "unexpected token in brace initializer"),
    ):
        bad.write_text("struct S { int *p; }; static int a[2];\n"
                       f"static struct S s = {{ {expr} }};\n"
                       "int main(void) { return s.p != &a[1]; }\n")
        for mode, args in (
            ("jit", ["--run"]),
            ("raw", ["-c", "-o", str(scratch / "bad-address.o")]),
            ("text", ["-S", "-o", str(scratch / "bad-address.s")]),
        ):
            rc, _, err = run_zerocc([*args, str(bad)])
            check(f"brace-grouped-address-{name}-{mode}", rc == 1 and diagnostic in err,
                  f"rc={rc} err={err!r}")


def check_grouped_array_decay(scratch):
    """Verify every group/cast slot, architecture relocation, and scaled addend."""
    readelf = shutil.which("readelf")
    if not readelf:
        check("grouped-array-decay-reloc-tools", False, "requires GNU readelf")
        return
    fixture = src("grouped_brace_array_decay_reloc.c")
    obj = str(scratch / "grouped-array-decay.o")
    slots = {"grouped_ptrs": [0, 0, 0, 0, 4], "scaled_ptrs": [4, 1]}
    targets = (
        ("x86-64", [], 8, "R_X86_64_64"),
        ("aarch64", [], 8, "R_AARCH64_ABS64"),
        ("aarch32", [], 4, "R_ARM_ABS32"),
        ("aarch32", ["-mthumb"], 4, "R_ARM_ABS32"),
        ("riscv64", [], 8, "R_RISCV_64"),
        ("riscv32", [], 4, "R_RISCV_32"),
    )
    for target, extra, width, kind in targets:
        for level in range(4):
            for label, mode in (("plain", []), ("pic", ["-fPIC"]), ("pie", ["-fPIE"])):
                name = f"grouped-array-decay-{target}{'-thumb' if extra else ''}-O{level}-{label}"
                args = ["--target", target, *extra, f"-O{level}", *mode, "-c", fixture, "-o", obj]
                rc, _, err = run_zerocc(args)
                if rc:
                    check(name, False, err)
                    continue
                elf = subprocess.run([readelf, "-srW", obj], capture_output=True,
                                     text=True, timeout=30)
                starts = {symbol: int(value, 16) for value, symbol in re.findall(
                    r"^\s*\d+:\s+([0-9a-f]+)\s+\d+\s+OBJECT\s+GLOBAL\s+\S+\s+\d+\s+"
                    r"(grouped_ptrs|scaled_ptrs)\s*$", elf.stdout, re.M)}
                want = sorted((starts[symbol] + i * width, kind, addend)
                              for symbol, offsets in slots.items() if symbol in starts
                              for i, addend in enumerate(offsets))
                got = sorted((int(off, 16), typ, int(add, 16)) for off, typ, add in re.findall(
                    r"^([0-9a-f]+)\s+[0-9a-f]+\s+(R_\S+)\s+[0-9a-f]+\s+target_array\s+\+\s+"
                    r"([0-9a-f]+)\s*$", elf.stdout, re.M))
                check(name, elf.returncode == 0 and starts.keys() == slots.keys() and got == want,
                      f"expected {want}; got {got}; {elf.stderr}")

    # The previous fallthrough put process-dependent host pointers in .data.
    args = ["-O0", "-c", fixture, "-o", obj]
    first = run_zerocc(args)
    before = Path(obj).read_bytes() if first[0] == 0 else None
    second = run_zerocc(args)
    check("grouped-array-decay-reproducible", second[0] == 0 and before == Path(obj).read_bytes(),
          first[2] or second[2] or "identical compilations produced different objects")



def check_elf_symbol_index_wrap(scratch):
    """Sprint 1633: relocations past symbol 65535 must not wrap (uint16)."""
    readelf = shutil.which("readelf")
    if not readelf:
        check("elf-symbol-index-wrap-tools", False, "requires GNU readelf")
        return
    source = scratch / "elf-symbol-index-wrap.c"
    source.write_text(
        "".join(f"int v{i};\n" for i in range(65600))
        + "int target = 42;\nint *p = &target;\n"
        + "int main(void) { return *p == 42 ? 0 : 1; }\n")
    for label, args in (("elf64", []), ("elf32", ["--target", "aarch32"])):
        obj = str(scratch / f"elf-symbol-index-wrap-{label}.o")
        rc, _, err = run_zerocc([*args, "-c", str(source), "-o", obj])
        names = []
        nsyms = 0
        if rc == 0:
            elf = subprocess.run([readelf, "-srW", obj], capture_output=True,
                                 text=True, timeout=60)
            names = re.findall(r"R_\S+\s+[0-9a-f]+\s+(target|p)\s+\+",
                               elf.stdout)
            nsyms = len(re.findall(r"^\s*\d+:", elf.stdout, re.M))
            rc = elf.returncode
            err = elf.stderr
        check(f"elf-symbol-index-wrap-{label}",
              rc == 0 and nsyms > 65535 and sorted(set(names)) == ["p", "target"],
              f"rc={rc} nsyms={nsyms} reloc-symbols={names} err={err!r}")
    gcc = shutil.which("gcc")
    if gcc:
        obj = str(scratch / "elf-symbol-index-wrap-elf64.o")
        exe = str(scratch / "elf-symbol-index-wrap")
        link = subprocess.run([gcc, obj, "-o", exe], capture_output=True,
                              text=True, timeout=60)
        result = run_exe(exe).returncode if link.returncode == 0 else None
        check("elf-symbol-index-wrap-run", result == 0,
              f"link={link.returncode} return={result} err={link.stderr!r}")

def check_null_base_offset_diagnostics(scratch):
    bad = scratch / "null-base-offset-bad.c"
    for name, expression in (
        ("missing", "((struct S *)0)->missing"),
        ("non-record", "((int *)0)->member"),
        ("bit-field", "((struct S *)0)->bit"),
    ):
        bad.write_text("struct S { int member; unsigned bit : 1; };\n"
                       f"unsigned long offsets[] = {{ (unsigned long)&{expression} }};\n")
        rc, _, err = run_zerocc(["-c", str(bad), "-o", str(scratch / "bad-offset.o")])
        check(f"null-base-offset-{name}", rc == 1 and "cannot take address of member" in err,
              f"rc={rc} err={err!r}")


def check_hidden_name_spelling(scratch):
    """A renamed hiding declaration keeps its source spelling for the user."""
    bad = scratch / "hidden-name~1.c"
    bad.write_text("typedef int T;\nint main(void) { char *T = 0; int T = 1; return 0; }\n")
    rc, _, err = run_zerocc(["-c", str(bad), "-o", str(scratch / "bad.o")])
    check("hidden-name-diagnostic",
          rc == 1 and "redefinition of 'T'" in err and "T~" not in err,
          f"rc={rc} err={err!r}")
    good = scratch / "hidden.c"
    good.write_text("typedef int T;\nint main(void) { int T = 1; return T - 1; }\n")
    obj = scratch / "hidden.o"
    rc, _, err = run_zerocc(["-g", "-c", str(good), "-o", str(obj)])
    data = obj.read_bytes() if rc == 0 else b""
    check("hidden-name-dwarf", rc == 0 and b"\0T\0" in data and b"T~0\0" not in data,
          f"rc={rc} err={err!r}")


def check_fixed_narrow_enum(scratch):
    """C23 `enum : type` narrower than int: globals and members load at the
    declared width and signedness. A driver check: the host compiler that
    builds test/jit predates the syntax."""
    src = scratch / "fixed-enum.c"
    src.write_text(
        "enum E : unsigned char { B = 200 }; enum F : signed char { N = -3 };\n"
        "enum G : short { H = -1000 }; enum U : unsigned { M = 5 };\n"
        "static enum E e = B; static enum F f = N; static enum G g = H;\n"
        "static enum U u = M;\n"
        "static struct { enum E a; enum F b; enum E c; } s = {B, N, B};\n"
        "int main(void) { return !(e == 200 && f == -3 && g == -1000 &&\n"
        "    s.a == 200 && s.b == -3 && s.c == 200 && sizeof s == 3 &&\n"
        "    u - 6 > 0 && _Generic(f, signed char: 1, default: 0)); }\n")
    exe = scratch / "fixed-enum"
    rc, _, err = run_zerocc(["-std=gnu23", str(src), "-o", str(exe)])
    run_rc = subprocess.run([str(exe)]).returncode if rc == 0 else None
    check("fixed-narrow-enum", rc == 0 and run_rc == 0, f"rc={rc} run={run_rc} err={err!r}")


def check_fast_int_predefines(scratch):
    """The __INT_FAST*_TYPE__ predefines name ZeroCC's <stdint.h> fast types.
    A driver check: the host compiler that builds test/jit disagrees."""
    src = scratch / "fast-int.c"
    pairs = [(f"__{u}INT_FAST{w}_TYPE__", f"{u.lower()}int_fast{w}_t")
             for u in ("", "U") for w in (8, 16, 32, 64)]
    terms = " && ".join(f"_Generic(({m})0, {t}: 1, default: 0)" for m, t in pairs[:3] + pairs[4:7])
    wide = " && ".join(f"sizeof({m}) == sizeof({t})" for m, t in (pairs[3], pairs[7]))
    src.write_text(f"#include <stdint.h>\nint main(void) {{ return !({terms} && {wide}); }}\n")
    exe = scratch / "fast-int"
    rc, _, err = run_zerocc([str(src), "-o", str(exe)])
    run_rc = subprocess.run([str(exe)]).returncode if rc == 0 else None
    check("fast-int-predefines", rc == 0 and run_rc == 0, f"rc={rc} run={run_rc} err={err!r}")


def check_wide_atomics(scratch):
    artifact = scratch / "wide-atomic.output"
    source = src("wide_atomic_operations.c")
    modes = (("jit", ["--run"]), ("raw", ["--zerocc-link", "-o", str(artifact)]),
             ("bundled", ["--bundled-sysroot", "-static", "-o", str(artifact)]))
    for size in (32, 64):
        for vector in (0, 1):
            for api in ("gnu", "c11"):
                defines = [f"-DWIDE_BYTES={size}", f"-DWIDE_VECTOR={vector}"]
                if api == "c11":
                    defines.append("-DWIDE_C11")
                for mode, flags in modes:
                    for opt in ("-O0", "-O2"):
                        artifact.unlink(missing_ok=True)
                        # The freestanding allocator is not the pthread provider.
                        threaded = ["-DCONTENTION"] if mode != "raw" else []
                        rc, out, err = run_zerocc([opt, *flags, *defines, *threaded, source])
                        if rc == 0 and mode != "jit":
                            r = run_exe(str(artifact))
                            out, result = r.stdout, r.returncode
                        else:
                            result = rc
                        check(f"wide-atomic-{size}-{vector}-{api}-{mode}{opt}",
                              rc == 0 and result == 0 and out == "wide atomics: ok\n",
                              f"compile={rc} return={result} out={out!r} err={err!r}")
    bad = scratch / "wide-atomic-bad.c"
    for size in (32, 64):
        for name, call, diagnostic in (
            ("arity", "__atomic_load(&object, &object)", "expects 3 arguments"),
            ("buffer", "__atomic_store(&object, &scalar, 5)", f"point to a {size}-byte object"),
        ):
            bad.write_text(f"struct obj {{ char data[{size}]; }} object; int scalar;\n"
                           f"int main(void) {{ {call}; return 0; }}\n")
            artifact.unlink(missing_ok=True)
            rc, _, err = run_zerocc(["-c", str(bad), "-o", str(artifact)])
            empty = not artifact.exists() or artifact.stat().st_size == 0
            check(f"wide-atomic-{size}-bad-{name}",
                  rc == 1 and diagnostic in err and empty and "internal error" not in err.lower(),
                  f"rc={rc} empty={empty} err={err!r}")
    for size in (32, 64):
        bad.write_text(f"struct obj {{ char data[{size}]; }} object, out;\n"
                       "int main(void) { __atomic_load(&object, &out, 5); return 0; }\n")
        for target, args in (("aarch32", ["--target", "aarch32"]), ("win64", ["--pe"])):
            artifact.unlink(missing_ok=True)
            rc, _, err = run_zerocc([*args, "-c", str(bad), "-o", str(artifact)])
            diagnostic = f"does not support {size}-byte atomic struct or vector objects on this target"
            empty = not artifact.exists() or artifact.stat().st_size == 0
            check(f"wide-atomic-{size}-{target}-unsupported",
                  rc == 1 and diagnostic in err and empty and "internal error" not in err.lower(),
                  f"rc={rc} empty={empty} err={err!r}")
    source = src("wide_atomic_lock_free.c")
    for mode, flags in modes:
        for opt in ("-O0", "-O2"):
            artifact.unlink(missing_ok=True)
            rc, _, err = run_zerocc([opt, *flags, source])
            result = run_exe(str(artifact)).returncode if rc == 0 and mode != "jit" else rc
            check(f"wide-atomic-lock-free-{mode}{opt}", rc == 0 and result == 0,
                  f"compile={rc} return={result} err={err!r}")


# Parallel shard for the standalone check_* functions: each runs in its
# own process with its own scratch dir; results and output merge back
# in declaration order so counts and failure attribution are identical
# to the serial run. ZC_TEST_JOBS=1 forces serial.
PARALLEL_CHECKS = [
    "check_pe_object_link",
    "check_ms_abi_csr", "check_cmdline_macros",
    "check_jit_phase_reporting", "check_preprocessed_assembly",
    "check_grouped_brace_address", "check_grouped_array_decay",
    "check_null_base_offset_diagnostics", "check_wide_atomics",
    "check_hidden_name_spelling", "check_fast_int_predefines", "check_fixed_narrow_enum",
    "check_member_load_width", "check_fib_edge_loop",
    "check_scalar_reduce", "check_scan_byte_mul33",
    "check_halfword_extends", "check_scan_cursor_oracle",
    "check_unsigned_mix", "check_byte_zero_branch",
    "check_signed_comparator", "check_scalar_matmul_nest",
    "check_aarch64_matmul", "check_aarch64_call_stage",
    "check_matmul_packed_env", "check_matmul_quad_env",
    "check_struct_conditional_addr", "check_x86_scalar_copy",
    "check_x86_inline_text_alignment", "check_lp64_cross_struct_addr",
    "check_reloc_table_capacity", "check_elf_symbol_index_wrap",
]


def check_ms_abi_csr(scratch):
    """ms_abi callees keep the seven Win64 nonvolatile GPRs (Sprint 1363)."""
    gcc = shutil.which("gcc")
    if not gcc:
        check("ms-abi-csr-tools", False, "requires gcc")
        return
    callee = os.path.join(ROOT, "test", "driver", "ms_abi_csr.c")
    oracle = os.path.join(ROOT, "test", "driver", "ms_abi_csr_oracle.c")
    obj, exe = scratch / "ms_abi_csr.o", scratch / "ms_abi_csr"

    def build(compiler):
        p = subprocess.run([*compiler, "-c", callee, "-o", obj], capture_output=True, text=True, timeout=60)
        if p.returncode == 0:
            p = subprocess.run([gcc, oracle, obj, "-o", exe], capture_output=True, text=True, timeout=60)
        if p.returncode:
            return None, p.stderr[:1200]
        p = run_exe(exe)
        return p.stdout if p.returncode == 0 else None, f"rc={p.returncode} {p.stderr[:400]}"

    want, detail = build([gcc, "-O2"])
    if want is None or any(not line.startswith("0 ") for line in want.splitlines()):
        check("ms-abi-csr-oracle", False, want or detail)
        return
    for level in range(4):
        got, detail = build([BIN, "--target", "x86-64", f"-O{level}"])
        check(f"ms-abi-csr-O{level}", got == want, detail if got is None else f"got {got!r} want {want!r}")


def _coff_tables(path):
    """Sections, symbols and relocations of a COFF object."""
    data = path.read_bytes()
    count = struct.unpack_from("<H", data, 2)[0]
    symoff, nsyms = struct.unpack_from("<II", data, 8)
    strings = data[symoff + 18 * nsyms:]
    symbols = []
    for i in range(nsyms):
        raw = data[symoff + 18 * i:symoff + 18 * (i + 1)]
        if raw[:4] == b"\0\0\0\0":
            off = struct.unpack_from("<I", raw, 4)[0]
            name = strings[off:strings.index(b"\0", off)]
        else:
            name = raw[:8].rstrip(b"\0")
        section, _, klass = struct.unpack_from("<hHB", raw, 12)
        symbols.append((name.decode(), section, klass))
    sections = {}
    for i in range(count):
        head = data[20 + 40 * i:60 + 40 * i]
        size, raw, reloff = struct.unpack_from("<III", head, 16)
        nrel = struct.unpack_from("<H", head, 32)[0]
        relocs = []
        for r in range(nrel):
            at, sym, kind = struct.unpack_from("<IIH", data, reloff + 10 * r)
            relocs.append((symbols[sym][0], kind, data[raw + at:raw + at + 4]))
        sections[head[:8].rstrip(b"\0").decode()] = (size, relocs)
    return sections, {s[0]: (s[1], s[2]) for s in symbols}


def check_pe_object_link(scratch):
    """PE objects carry exact symbols and clean addends (Sprint 1364)."""
    a, b = (os.path.join(ROOT, "test", "driver", f"pe_link_{n}.c") for n in "ab")
    want = "2 101 3 6 2002 101\n3 5 12 3 2 7\nhey\nhey\n"
    wine = shutil.which("wine")
    for level in (0, 2):
        obj_a, obj_b, exe = scratch / "pe_a.obj", scratch / "pe_b.obj", scratch / "pe.exe"
        steps = [[a, "-c", "-o", obj_a], [b, "-c", "-o", obj_b], [obj_b, obj_a, "-o", exe]]
        for args in steps:
            p = subprocess.run([BIN, "-mpe", f"-O{level}", *args], capture_output=True, text=True, timeout=60)
            if p.returncode or "undefined reference" in p.stderr:
                check(f"pe-object-link-O{level}", False, p.stderr[:1200])
                return
        sections, symbols = _coff_tables(obj_a)
        errors = []
        text, data = sections[".text"][1], sections[".data"][1]
        calls = [r for r in text if r[1] == 4 and not r[0].startswith(".")]
        if any(r[2] != b"\0\0\0\0" for r in calls):
            errors.append("REL32 field not cleared")
        if not {"add2", "abcdefgh"} <= set(symbols):
            errors.append("missing function symbol")
        if not {".text", ".rdata", ".data", ".bss", "puts"} <= {r[0] for r in data}:
            errors.append(f".data relocations: {[r[0] for r in data]}")
        if symbols.get("helper", (0, 0))[1] != 3 or symbols.get("cg", (0, 0))[0] != 2:
            errors.append(f"helper/cg symbols: {symbols.get('helper')} {symbols.get('cg')}")
        if symbols.get("bz", (0, 0))[0] != 4 or sections.get(".bss", (0, []))[0] < 20000:
            errors.append("zero-initialized array not in .bss")
        check(f"pe-object-link-O{level}", not errors, "; ".join(errors))
        if wine:
            for label, inputs in (("objects", [obj_b, obj_a]), ("sources", [a, b])):
                p = subprocess.run([BIN, "-mpe", f"-O{level}", *inputs, "-o", exe],
                                   capture_output=True, text=True, timeout=60)
                if p.returncode == 0:
                    p = subprocess.run([wine, exe], capture_output=True, text=True, timeout=60)
                got = p.stdout.replace("\r\n", "\n")
                check(f"pe-object-run-{label}-O{level}", p.returncode == 0 and got == want,
                      f"rc={p.returncode} got {got!r}")


def _run_one_check(name):
    import contextlib
    import inspect
    import io
    fn = globals()[name]
    start = len(RESULTS)
    buf = io.StringIO()
    with tempfile.TemporaryDirectory(prefix="zerocc_driver_") as tmp:
        with contextlib.redirect_stdout(buf):
            if inspect.signature(fn).parameters:
                fn(Path(tmp))
            else:
                fn()
    results = RESULTS[start:]
    del RESULTS[start:]
    return name, results, buf.getvalue()


def run_parallel_checks():
    jobs = int(os.environ.get("ZC_TEST_JOBS", "0")) or (os.cpu_count() or 1)
    if jobs <= 1:
        for name in PARALLEL_CHECKS:
            _, results, out = _run_one_check(name)
            RESULTS.extend(results)
            sys.stdout.write(out)
        return
    from concurrent.futures import ProcessPoolExecutor
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        for _name, results, out in pool.map(_run_one_check,
                                            PARALLEL_CHECKS):
            RESULTS.extend(results)
            sys.stdout.write(out)


def check_header_precedence(scratch):
    work = scratch / "header-precedence"
    for name in ("source/nested", "user", "empty-path", "explicit/include", "explicit/lib"):
        (work / name).mkdir(parents=True)
    # Compile-only: sysroot selection checks that the archive path exists.
    # No linker runs or opens this placeholder.
    (work / "explicit/lib/libc.a").touch()
    env = {"PATH": str(work / "empty-path")}
    bundle = Path(BIN).resolve().parent.parent / "sysroot/x86_64/include"
    # Intentional independent oracle; do not infer it from the C policy.
    expected_configured_first = (
        "math.h", "errno.h", "pthread.h", "dirent.h", "signal.h", "time.h",
        "unistd.h", "sys/ioctl.h", "poll.h", "sys/stat.h", "fcntl.h",
        "sys/time.h", "limits.h", "inttypes.h", "string.h", "stdio.h", "stdlib.h",
        "sys/select.h", "ucontext.h", "sys/ucontext.h",
    )
    # Use the same data as the resolver to predict the source; the exact
    # fixed list above separately guards against accidental policy changes.
    policy = Path(ROOT) / "src/zero_cc/core/include_precedence.def"
    rows = [line.strip() for line in policy.read_text().splitlines()
            if line.strip() and not line.strip().startswith("/*")]
    entries = [re.fullmatch(r'ZC_CONFIGURED_FIRST\("([a-z/]+\.h)"\)', line) for line in rows]
    configured_first = tuple(match[1] for match in entries if match)
    expected = set(expected_configured_first)
    configured = set(configured_first)
    check("header-precedence-policy", len(entries) == len(configured_first) == len(expected)
          and configured == expected,
          f"added={configured - expected}; missing={expected - configured}; rows={rows!r}")
    # Keep testing the fixed surface even if a bad manifest drops a row.
    headers = expected_configured_first + ("ctype.h", "pwd.h", "stdarg.h", "stdatomic.h")
    ordinary = "zc_precedence_fixture.h"
    for header in (*headers, ordinary):
        for directory, marker in (("source", 1), ("user", 2), ("explicit/include", 3)):
            fixture = work / directory / header
            fixture.parent.mkdir(parents=True, exist_ok=True)
            fixture.write_text(f"#define ZC_PRECEDENCE_WINNER {marker}\n")
    (work / "zc_precedence_fixture.h").write_text("#error unexpectedly chose cwd\n")
    (work / "source/nested/wrapper.h").write_text(f'#include "{ordinary}"\n')
    (work / "user/zc_probe_only.h").touch()
    source = work / "source/probe.c"
    deps = work / "probe.d"
    modes = {"plain": [], "bundled": ["--bundled-sysroot"],
             "explicit": ["--sysroot=explicit"]}
    search = {"none": [], "user": ["-Iuser"], "system": ["-isystem", "user"]}
    markers = {"source": 1, "user": 2, "explicit": 3, "bundle": 0, "virtual": 0}
    physical_dirs = {"source": work / "source", "user": work / "user",
                     "explicit": work / "explicit/include", "bundle": bundle}

    def run_case(header, mode, form, pathkind, winner, depflag):
        quoted = f'"{header}"' if form != "angle" else f"<{header}>"
        directive = {"force": "", "nested": '#include "nested/wrapper.h"\n'}.get(
            form, f"#include {quoted}\n")
        source.write_text(
            f"#define ZC_HEADER_UNDER_TEST {quoted}\n"
            "#if !__has_include(ZC_HEADER_UNDER_TEST)\n#error expected header\n#endif\n"
            "#if __has_include(<zc_missing_precedence_fixture.h>)\n#error unexpected header\n#endif\n"
            + ("#if !__has_include(<zc_probe_only.h>)\n#error expected probe-only header\n#endif\n"
               if pathkind != "none" else "") + directive
            + "#ifndef ZC_PRECEDENCE_WINNER\n#define ZC_PRECEDENCE_WINNER 0\n#endif\n"
            f"#if ZC_PRECEDENCE_WINNER != {markers[winner]}\n#error unexpected header winner\n#endif\n"
            "int zc_precedence_sentinel;\n"
        )
        args = [*modes[mode], *search[pathkind], "--target", "x86-64"]
        if form == "force":
            args += ["-include", header]
        deps.unlink(missing_ok=True)
        result = subprocess.run([BIN, *args, "-E", depflag, "-MF", deps.name, "source/probe.c"],
                                cwd=work, env=env, capture_output=True, text=True, timeout=30)
        text = deps.read_text() if deps.is_file() else ""
        actual = {(work / part).resolve() for part in
                  text.partition(":")[2].replace("\\\n", " ").split()}
        expected = {source}
        if form == "nested":
            expected.add(work / "source/nested/wrapper.h")
        if winner != "virtual" and (depflag == "-MD" or
                                    (winner not in ("explicit", "bundle") and
                                     not (winner == "user" and pathkind == "system"))):
            expected.add((physical_dirs[winner] / header).resolve())
        # Some real musl headers pull additional physical headers. Permit
        # these only for the bundled winner and only in the full dep file.
        extra = actual - expected
        extra_ok = (winner == "bundle" and depflag == "-MD" and
                    all(path.is_relative_to(bundle) for path in extra))
        if (result.returncode or result.stderr or "int zc_precedence_sentinel;" not in result.stdout
                or not expected <= actual or (extra and not extra_ok)
                or work / "user/zc_probe_only.h" in actual):
            return (f"{mode}/{form}/{pathkind}/{depflag}: rc={result.returncode}; "
                    f"{result.stderr.strip()}; deps={text!r}; missing={expected - actual}")
        return None

    for header in (*headers, ordinary):
        failures = []
        cells = 0
        for mode in modes:
            for form in ("quote", "angle", "force") + (("nested",) if header == ordinary else ()):
                for pathkind in search:
                    if header == ordinary:
                        if form == "angle" and pathkind == "none":
                            # The real bundled sysroot has no test fixture.
                            if mode != "explicit":
                                continue
                            winner = "explicit"
                        else:
                            winner = "user" if form == "angle" else "source"
                    elif mode == "plain" or header not in configured:
                        winner = "virtual"
                    elif pathkind != "none":
                        winner = "user"
                    else:
                        winner = "bundle" if mode == "bundled" else "explicit"
                    for flag in ("-MD", "-MMD"):
                        failure = run_case(header, mode, form, pathkind, winner, flag)
                        if failure:
                            failures.append(failure)
                        cells += 1
        check(f"header-precedence-{header} ({cells} cells)", not failures,
              "\n".join(failures[:3]))


def check_platform_sysroot(scratch):
    # Synthetic headers make a wrong runtime visible without an SDK or linker.
    work = scratch / "platform-sysroot"
    root = work / "sysroot"
    (root / "include").mkdir(parents=True)
    (root / "lib").mkdir()
    (root / "include/stdio.h").touch()
    (root / "include/math.h").write_text("#define ZC_TEST_LINUX_SYSROOT 1\n")
    (root / "lib/libc.a").touch()
    custom = work / "custom"
    shutil.copytree(root, custom)
    (root / "ZEROCC_SYSROOT").write_text("linux-musl\n")
    (custom / "include/math.h").write_text("int from_custom;\n")
    source = work / "probe.c"
    source.write_text('#include <math.h>\n#ifdef ZC_TEST_LINUX_SYSROOT\nint from_linux;\n#endif\n')
    script = work / "board.ld"
    script.write_text("ENTRY(Reset_Handler)\n")
    cases = (
        ("board-flag", ["--target=aarch32", "--baremetal"], "bare-metal board"),
        ("board-triple", ["--target=arm-none-eabi"], "bare-metal board"),
        ("board-semihosting", ["--target=aarch32", "--semihosting"], "bare-metal board"),
        ("board-script", ["-ffreestanding", "-T", str(script)], "bare-metal board"),
        ("darwin-x86", ["--target=x86_64-apple-darwin"], "Darwin Mach-O"),
        ("darwin-arm64", ["--target=aarch64-apple-darwin"], "Darwin Mach-O"),
        ("darwin-flag", ["--macho"], "Darwin Mach-O"),
        ("windows-triple", ["--target=x86_64-w64-mingw32"], "Windows PE/COFF"),
        ("windows-flag", ["--pe"], "Windows PE/COFF"),
    )
    sysroot_flags = ([f"--sysroot={root}"], ["--sysroot", str(root)], ["--bundled-sysroot"])
    env = {"PATH": "", "ZC_SYSROOT": str(root)}

    def preprocess(flags, compiler=BIN):
        return subprocess.run([compiler, *flags, "-E", str(source)], cwd=work, env=env,
                              capture_output=True, text=True, timeout=20)

    for name, flags, target in cases:
        plain = preprocess(flags)
        check(f"platform-{name}-default", plain.returncode == 0 and not plain.stderr
              and "from_linux" not in plain.stdout, plain.stderr)
        local = preprocess([f"--sysroot={custom}", *flags])
        check(f"platform-{name}-custom-header-root", local.returncode == 0 and not local.stderr
              and "int from_custom;" in local.stdout, local.stderr)
        for i, option in enumerate(sysroot_flags):
            proc = preprocess(option + flags)
            check(f"platform-{name}-reject-linux-{i}", proc.returncode != 0
                  and proc.stderr.strip() == ("zerocc: error: Linux/musl sysroot options "
                                             f"do not apply to {target} targets")
                  and not proc.stdout, f"rc={proc.returncode}; {proc.stderr!r}")
    # Relocate the compiler to give it an unmarked, old-style bundle.
    # A symlink to that root is known Linux; the custom fixture is not.
    local_bin = work / "install/bin/zerocc"
    local_bin.parent.mkdir(parents=True)
    shutil.copy2(BIN, local_bin)
    legacy_bundle = work / "install/sysroot/x86_64"
    shutil.copytree(custom, legacy_bundle)
    alias = work / "old-bundle-alias"
    alias.symlink_to(legacy_bundle, target_is_directory=True)
    for name, flags, _ in cases:
        proc = preprocess([f"--sysroot={alias}", *flags], local_bin)
        check(f"platform-{name}-reject-local-old-bundle", proc.returncode != 0
              and "Linux/musl sysroot options do not apply" in proc.stderr
              and not proc.stdout, proc.stderr)
    for name, flags in (("hosted", []), ("freestanding-c", ["-ffreestanding"])):
        proc = preprocess(sysroot_flags[0] + flags)
        check(f"platform-linux-{name}-keeps-sysroot", proc.returncode == 0 and not proc.stderr
              and "int from_linux;" in proc.stdout, proc.stderr)


def check_decimal_targets(scratch):
    """Decimal floating types compile on x86-64 and are rejected elsewhere
    with one diagnostic (Sprint 1569)."""
    sources = {
        "type": "_Decimal64 g;\n",
        "literal": "int main(void) { return (int)1.5dl; }\n",
        "member": "typedef _Decimal128 d128;\n"
                  "struct S { d128 v; } s;\n"
                  "void f(void) { s.v = 2.5dl; }\n",
    }
    for name, text in sources.items():
        src_path = scratch / f"decimal_{name}.c"
        src_path.write_text(text)
        for target in ("x86-64", "aarch64", "aarch32", "thumb", "riscv64",
                       "riscv32"):
            rc, out, err = run_zerocc(
                ["--target", target, "-c", str(src_path), "-o",
                 str(scratch / "decimal.o")])
            log = out + err
            if target == "x86-64":
                ok = rc == 0
            else:
                ok = (rc != 0 and "internal error" not in log and
                      "decimal floating point is not supported" in log)
            check(f"decimal-{name}-{target}", ok, log)
    # The __DEC* limits follow the target, __STDC_IEC_60559_DFP__ is never
    # defined, and a skipped block is not rejected.
    skipped = scratch / "decimal_skipped.c"
    skipped.write_text(
        "#if defined(__STDC_IEC_60559_DFP__)\n#error library claim\n#endif\n"
        "#if defined(__x86_64__)\n"
        "#if __DEC32_MANT_DIG__ != 7 || __DEC64_MANT_DIG__ != 16 || "
        "__DEC128_MANT_DIG__ != 34 || __DEC_EVAL_METHOD__ != 2\n"
        "#error decimal limits\n#endif\n"
        "_Decimal128 m = __DEC128_MAX__;\n"
        "#elif defined(__DEC32_MANT_DIG__) || defined(__DEC64_MANT_DIG__) || "
        "defined(__DEC128_MANT_DIG__) || defined(__DEC_EVAL_METHOD__)\n"
        "#error decimal macro\n#endif\n"
        "#if 0\n_Decimal64 g;\n#endif\nint x;\n")
    for target in ("x86-64", "aarch64", "aarch32", "thumb", "riscv64",
                   "riscv32"):
        rc, out, err = run_zerocc(
            ["--target", target, "-c", str(skipped), "-o",
             str(scratch / "decimal.o")])
        check(f"decimal-skipped-{target}", rc == 0, out + err)


def main():
    if not os.path.exists(BIN):
        print(f"error: {BIN} not found - run `make` first", file=sys.stderr)
        return 1

    tmp = tempfile.mkdtemp(prefix="zerocc_driver_")
    try:
        # @file storage must survive argument parsing, vector growth and
        # dispatch; help and parse-error exits must release it too.
        scratch = Path(tmp)
        run_parallel_checks()
        source = scratch / "response.c"
        source.write_text("int response_probe(void) { return 42; }\n")
        flags = scratch / "flags.rsp"
        flags.write_bytes(("-O0\t" * 40 + "-c\r\n").encode())
        names = scratch / "names.rsp"
        names.write_text("response.c -o response.o\n")
        rc, _, err = run_zerocc(["@flags.rsp", "@names.rsp"], cwd=tmp)
        check("response-file-compile", rc == 0 and (scratch / "response.o").is_file(),
              f"rc={rc} err={err!r}")
        names.write_text("--version\n")
        rc, out, err = run_zerocc(["@flags.rsp", "@names.rsp"], cwd=tmp)
        check("response-file-version", rc == 0 and "ZeroCC C Compiler" in out,
              f"rc={rc} err={err!r}")
        names.write_text("--unknown-response-flag\n")
        rc, _, err = run_zerocc(["@flags.rsp", "@names.rsp"], cwd=tmp)
        check("response-file-error", rc == 1 and "Unknown option" in err and
              "LeakSanitizer" not in err, f"rc={rc} err={err!r}")

        # Sprint 1498 (Joint 5 probe): unimplemented -f/-m warn, -m32 errors.
        rc, _, err = run_zerocc(["-fnonexistent-flag-xyz", "-c", "response.c",
                                 "-o", "response.o"], cwd=tmp)
        check("unknown-f-flag-warns", rc == 0 and "warning: ignoring" in err,
              f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["-m32", "-c", "response.c",
                                 "-o", "response.o"], cwd=tmp)
        check("m32-diagnosed", rc != 0 and "-m32 is not supported" in err,
              f"rc={rc} err={err!r}")

        # Sprint 1560: a redeclaration keeps an initialized file-scope value.
        with open(os.path.join(tmp, "redecl.c"), "w") as fh:
            fh.write("int x = 1; int x; int a[2] = {3, 4}; int a[2];\n"
                     "__thread int t = 7; __thread int t;\n"
                     "int main(void) { extern int x; return !(x == 1 && a[1] == 4 && t == 7); }\n")
        rc, _, err = run_zerocc(["redecl.c", "-o", "redecl"], cwd=tmp)
        got = subprocess.run([os.path.join(tmp, "redecl")]).returncode if rc == 0 else -1
        check("redeclaration-keeps-value", got == 0, f"rc={rc} run={got} err={err!r}")
        for label, text in (("int", "int x = 2; int x = 1;\n"),
                            ("static", "static int x = 2; static int x = 1;\n"),
                            ("extern", "extern int x = 1; int x = 2;\n")):
            with open(os.path.join(tmp, "redef.c"), "w") as fh:
                fh.write(text)
            rc, _, err = run_zerocc(["-c", "redef.c", "-o", "redef.o"], cwd=tmp)
            check(f"redefinition-{label}-rejected", rc != 0 and "redefinition of 'x'" in err,
                  f"rc={rc} err={err!r}")

        # Sprint 1554: FPU-less requests fail on FP instead of emitting it.
        for name, text in (("soft_int.c", "int f(int x) { return x * 3; }\n"),
                           ("soft_fp.c", "float f(float x) { return x * 2; }\n"),
                           ("soft_cx.c", "_Complex float f(_Complex float x) { return x; }\n")):
            with open(os.path.join(tmp, name), "w") as fh:
                fh.write(text)
        for label, flags in (
                ("rv32imac", ["--target", "riscv32", "-march=rv32imac"]),
                ("ilp32", ["--target", "riscv32", "-mabi=ilp32"]),
                ("arm-soft", ["--target", "aarch32", "-mfloat-abi=soft"]),
                ("cortex-m3", ["--target", "aarch32", "-mthumb", "-mcpu=cortex-m3"]),
                ("thumbv7m", ["--target", "thumbv7m-none-eabi"])):
            rc, _, err = run_zerocc(flags + ["-c", "soft_int.c", "-o", "s.o"], cwd=tmp)
            check(f"soft-{label}-int-compiles", rc == 0, f"rc={rc} err={err!r}")
            rc, _, err = run_zerocc(flags + ["-c", "soft_fp.c", "-o", "s.o"], cwd=tmp)
            # Sprints 1561 (RV32) and 1598 (ARM): soft calls compile.
            check(f"soft-{label}-fp-compiles", rc == 0, f"rc={rc} err={err!r}")
            if label not in ("rv32imac", "ilp32"):
                rc, _, err = run_zerocc(flags + ["-c", "soft_cx.c", "-o", "s.o"], cwd=tmp)
                check(f"soft-{label}-complex-rejected", rc != 0 and "soft float cannot" in err,
                      f"rc={rc} err={err!r}")
        for label, flags in (("mcpu", ["--target", "aarch32", "-mcpu=cortex-m0"]),
                             ("triple", ["--target", "thumbv6m-none-eabi", "-S"]),
                             ("m23", ["--target", "aarch32", "-mcpu=cortex-m23"])):
            rc, _, err = run_zerocc(flags + ["-c", "soft_int.c", "-o", "s.o"], cwd=tmp)
            check(f"armv6m-{label}-rejected", rc != 0 and "ARMv6-M" in err,
                  f"rc={rc} err={err!r}")
        # Sprint 1640: freestanding integer objects are generated.
        rc, _, err = run_zerocc(["--target", "thumbv6m-none-eabi", "-c", "soft_int.c",
                                 "-o", "m0.o"], cwd=tmp)
        check("armv6m-freestanding-int-object", rc == 0, f"rc={rc} err={err!r}")
        # Sprint 1555: M cores are Thumb-only; more no-FPU spellings.
        for label, flags in (("m4", ["-mcpu=cortex-m4"]), ("nofp", ["-mcpu=cortex-m7+nofp"]),
                             ("spfpu", ["-mfpu=fpv5-sp-d16"]), ("m33", ["-mcpu=cortex-m33"])):
            rc, _, err = run_zerocc(["--target", "aarch32", *flags, "-c", "soft_fp.c",
                                     "-o", "s.o"], cwd=tmp)
            check(f"soft-{label}-fp-compiles", rc == 0, f"rc={rc} err={err!r}")
        # Sprint 1588: softfp is a different calling convention from hard.
        softfp = ["--target", "aarch32", "-mfloat-abi=softfp"]
        rc, _, err = run_zerocc(softfp + ["-c", "soft_int.c", "-o", "s.o"], cwd=tmp)
        check("softfp-int-compiles", rc == 0, f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(softfp + ["-c", "soft_fp.c", "-o", "s.o"], cwd=tmp)
        check("softfp-fp-rejected", rc != 0 and "calling convention" in err,
              f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(softfp + ["-mfloat-abi=hard", "-c", "soft_fp.c",
                                          "-o", "s.o"], cwd=tmp)
        check("softfp-then-hard-compiles", rc == 0, f"rc={rc} err={err!r}")
        # Sprint 1635: pcs attribute diagnostics match GCC.
        for name, text in (
                ("pcs_bad.c", '__attribute__((pcs("bogus"))) int f(float a) { return a; }\n'),
                ("pcs_var.c", '__attribute__((pcs("aapcs-vfp"))) int f(float a, ...) { return a; }\n'),
                ("pcs_call.c", '__attribute__((pcs("aapcs-vfp"))) int f(float a, ...);\n'
                               'int g(void) { return f(1.5f, 2); }\n'),
                ("pcs_param.c", 'int f(__attribute__((pcs("aapcs"))) float a, double b) { return a + b; }\n'),
                ("pcs_base_var.c", '__attribute__((pcs("aapcs"))) int f(float a, ...) { return a; }\n')):
            with open(os.path.join(tmp, name), "w") as fh:
                fh.write(text)
        rc, _, err = run_zerocc(["--target", "aarch32", "-c", "pcs_bad.c", "-o", "s.o"], cwd=tmp)
        check("pcs-bogus-warns", rc == 0 and "'pcs' attribute ignored" in err,
              f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["--target", "aarch32", "-c", "pcs_var.c", "-o", "s.o"], cwd=tmp)
        check("pcs-vfp-variadic-rejected",
              rc != 0 and "variadic functions must use the base AAPCS variant" in err,
              f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["--target", "aarch32", "-c", "pcs_call.c", "-o", "s.o"], cwd=tmp)
        check("pcs-vfp-variadic-call-rejected",
              rc != 0 and "variadic functions must use the base AAPCS variant" in err,
              f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["--target", "aarch32", "-c", "pcs_param.c", "-o", "s.o"], cwd=tmp)
        check("pcs-scalar-param-warns",
              rc == 0 and "'pcs' attribute only applies to function types" in err,
              f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["--target", "aarch32", "-c", "pcs_base_var.c", "-o", "s.o"], cwd=tmp)
        check("pcs-base-variadic-compiles", rc == 0, f"rc={rc} err={err!r}")
        for label, flags in (("m3", ["-mcpu=cortex-m3"]), ("v7em", ["-march=armv7e-m"]),
                             ("m7", ["-mcpu=cortex-m7"])):
            objs = []
            for extra in ([], ["-mthumb"]):
                rc, _, err = run_zerocc(["--target", "aarch32", *flags, *extra, "-c",
                                         "soft_int.c", "-o", "s.o"], cwd=tmp)
                with open(os.path.join(tmp, "s.o"), "rb") as fh:
                    objs.append((rc, fh.read()))
            check(f"cortex-{label}-implies-thumb", objs[0] == objs[1] and objs[0][0] == 0,
                  f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["--target", "aarch32", "-mcpu=cortex-m4", "-marm",
                                 "-c", "soft_int.c", "-o", "s.o"], cwd=tmp)
        check("cortex-marm-rejected", rc != 0 and "Thumb-only" in err, f"rc={rc} err={err!r}")
        rc, _, err = run_zerocc(["--target", "aarch32", "-mfloat-abi=soft",
                                 "-mfloat-abi=hard", "-c", "soft_fp.c", "-o", "s.o"], cwd=tmp)
        check("float-abi-last-wins", rc == 0, f"rc={rc} err={err!r}")

        # Sprint 1579: soft float links only against a soft musl named by
        # ZC_RV32_MUSL, and soft integer objects say soft in e_flags.
        soft = ["--target", "riscv32", "-march=rv32imac", "-mabi=ilp32"]
        rc, _, err = run_zerocc(soft + ["-c", "soft_int.c", "-o", "s.o"], cwd=tmp)
        flags_byte = Path(tmp, "s.o").read_bytes()[36] if rc == 0 else -1
        check("soft-int-object-abi", flags_byte & 0x6 == 0, f"rc={rc} e_flags={flags_byte}")
        # Sprint 1582: float/double <-> long double, and frames past 2 KiB.
        with open(os.path.join(tmp, "soft_ld.c"), "w") as fh:
            fh.write("double ld(double d, float f) { volatile char pad[6000]; pad[0] = 1;"
                     " long double x = (long double)d + f; return (double)x + (float)x + pad[0]; }\n"
                     "long double w(const float *f) { return *f; }\n")
        for level in ("-O0", "-O2"):
            rc, _, err = run_zerocc(soft + [level, "-c", "soft_ld.c", "-o", "ld.o"], cwd=tmp)
            check(f"soft-long-double-large-frame{level}", rc == 0, f"rc={rc} err={err!r}")
        with open(os.path.join(tmp, "soft_huge.c"), "w") as fh:
            fh.write("float h(float f) { volatile char pad[20000]; pad[0] = 1; return f + pad[0]; }\n")
        rc, _, err = run_zerocc(soft + ["-c", "soft_huge.c", "-o", "h.o"], cwd=tmp)
        check("soft-huge-frame", rc == 0, f"rc={rc} err={err!r}")   # Sprint 1589
        with open(os.path.join(tmp, "soft_main.c"), "w") as fh:
            fh.write("volatile float v; int main(void) { v = v * 2; return 0; }\n")
        saved = os.environ.pop("ZC_RV32_MUSL", None)
        try:
            for label, prefix in (("no-libc", None), ("hard-libc", os.path.join(
                    ROOT, "third_party", "vendor", "musl-cross", "riscv32"))):
                if prefix:
                    os.environ["ZC_RV32_MUSL"] = prefix
                rc, _, err = run_zerocc(soft + ["soft_main.c", "-o", "soft_main"], cwd=tmp)
                check(f"soft-link-{label}-rejected", rc != 0 and "rules out an FPU" in err,
                      f"rc={rc} err={err!r}")
        finally:
            os.environ.pop("ZC_RV32_MUSL", None)
            if saved is not None:
                os.environ["ZC_RV32_MUSL"] = saved

        # Sprint 1587: a zero decimal operand of && / || is false (x86-64).
        with open(os.path.join(tmp, "dec_logic.c"), "w") as fh:
            fh.write("int main(void) { volatile _Decimal32 a = 0.00df; volatile _Decimal64 b = 0.00dd;"
                     " volatile _Decimal128 c = 0.00dl;"
                     " return (a && 1) + (a || 0) + (b && 1) + (b || 0) + (c && 1) + (c || 0); }\n")
        expect_program("decimal-zero-logical", [os.path.join(tmp, "dec_logic.c")])
        with open(os.path.join(tmp, "f16_logic.c"), "w") as fh:
            fh.write("int main(void) { volatile _Float16 z = 0, n = -(_Float16)0.0, o = 1;\n"
                     "  int bad = (z && 1) + (n || 0) + (1 && z) + !!z + (z ? 1 : 0); if (n) bad++;\n"
                     "  return bad + ((o && 1) + (0 || o) != 2); }\n")
        expect_program("float16-zero-logical", [os.path.join(tmp, "f16_logic.c")])
        # The other unit's string comes first in .rodata: 0.0 must still be false.
        with open(os.path.join(tmp, "fp_sentinel.c"), "w") as fh:
            fh.write('const char *sentinel(void) { return "nonzero rodata first"; }\n')
        with open(os.path.join(tmp, "fp_logic.c"), "w") as fh:
            fh.write("const char *sentinel(void); volatile double z = 0.0, n = -0.0; volatile float f = 0;\n"
                     "int main(void) { return sentinel()[0] == 0 || (z && 1) + (n || 0) + (f && 1) + (1 && z); }\n")
        expect_program("float-zero-logical-two-units",
                       [os.path.join(tmp, "fp_sentinel.c"), os.path.join(tmp, "fp_logic.c")])

        # -- multi-TU execution ------------------------------------------------
        expect_program("hello2", [src("hello_main.c"), src("hello_impl.c")],
                       expect_out="result=42")
        expect_program("global2", [src("glob_main.c"), src("glob_impl.c")])
        expect_program("narrow-compound-extern",
                       [src("narrow_compound_main.c"), src("narrow_compound_impl.c")],
                       expect_out="-20 -1 -142 -6")
        expect_program("float2", [src("fglob_main.c"), src("fglob_impl.c")])
        expect_program("tls-extern2", [src("tls_extern_main.c"), src("tls_extern_impl.c")],
                       expect_out="tls-extern ok")
        expect_program("chain3", [src("chain_top.c"), src("chain_mid.c"),
                                  src("chain_leaf.c")])
        expect_program("str2", [src("str_main.c"), src("str_impl.c")],
                       expect_out="hello-from-tu2 42")
        # Unnamed parameters in prototypes (C99 6.7.6.3) - regression: the
        # file-scope parser dropped unnamed params, so `int anon(int, int *);`
        # became a 0-parameter prototype and the call was rejected.
        expect_program("anonparams", [src("anon_main.c"), src("anon_impl.c")])
        # Cross-TU pointer initializer `int *p = &g;` (kind-2 data reloc,
        # resolved against the merged registry in JIT mode).
        expect_program("crossptr2", [src("ptr_main.c"), src("ptr_impl.c")])
        expect_program("constexpr-init", [src("constexpr_init.c"), "-std=gnu23"])
        expect_program("complex-member-specs", [src("complex_member_specs.c")])
        expect_program("complex-real-return", [src("complex_real_return.c")])
        expect_program("complex-spec-order", [src("complex_spec_order.c")])
        expect_program("complex-ld-narrow", [src("complex_ld_narrow.c")])
        expect_program("complex-type-name", [src("complex_type_name.c")])
        rc, out, err = run_zerocc([src("constexpr_nonconst.c"), "-std=gnu23", "-c", "-o",
                                   os.devnull])
        check("constexpr-nonconst-rejected",
              rc != 0 and err.count("is not a constant expression") >= 3, f"rc={rc} err={err!r}")
        if platform.machine() == "x86_64":
            expect_program("complex-f128-declarations", [src("complex_f128_x86.c")])
            bad = []
            for case in range(1, 12):
                rc, out, err = run_zerocc([src("complex_f128_x86.c"), f"-DCASE={case}", "-c",
                                           "-o", os.devnull])
                if case in (4, 5):
                    if rc == 0 or ("_Complex _Float128 parameter/return is not "
                                   "supported on x86-64") not in err:
                        bad.append((case, rc, err))
                elif rc != 0:
                    bad.append((case, rc, err))
            check("complex-f128-x86-cases", not bad, f"bad={bad!r}")
        for isa in ("x86_64", "aarch64", "riscv64"):
            rc, out, err = run_zerocc([src("complex_f128_member.c"), "--target", isa, "-c",
                                       "-o", os.devnull])
            check(f"complex-f128-member-layout-{isa}", rc == 0, f"rc={rc} err={err!r}")
        expect_program("static-init-const", [src("static_init_const.c"), "-std=gnu23"])
        accepted = []
        for case in range(1, 10):
            rc, out, err = run_zerocc([src("static_init_nonconst.c"), f"-DCASE={case}", "-c",
                                       "-o", os.devnull])
            if rc == 0 or ("is not constant" not in err and "static initializer" not in err):
                accepted.append((case, rc, err))
        check("static-init-nonconst-rejected", not accepted, f"accepted={accepted!r}")
        expect_program("unsized-array-len", [src("unsized_array_len.c")])
        expect_program("elided-init", [src("elided_init.c")])
        expect_program("elided-static-addr", [src("elided_static_addr.c")])
        expect_program("static-clit-cond", [src("static_clit_cond.c")])
        expect_program("enum-bitfield-sign", [src("enum_bitfield_sign.c"), "-std=gnu23"])
        expect_program("wide-member-init", [src("wide_member_init.c")])
        for level in ("-O0", "-O2"):
            expect_program(f"vla-param-rows{level}", [src("vla_param_rows.c"), level])
        accepted = []
        for case in (6,):  # row shapes that are not lowered yet
            rc, out, err = run_zerocc([src("vla_param_rows.c"), f"-DCASE={case}", "-c",
                                       "-o", os.devnull])
            if rc == 0 or "variable-length array row" not in err:
                accepted.append((case, rc, err))
        check("vla-row-rejected", not accepted, f"accepted={accepted!r}")
        expect_program("bitfield-promotion-type", [src("bitfield_promotion_type.c")])
        expect_program("extern-record-objects",
                       [src("extern_record_main.c"), src("extern_record_defs.c")])
        expect_program("c23-auto", [src("c23_auto_types.c"), "-std=gnu23"])
        expect_program("c23-auto-storage", [src("c23_auto_storage.c"), "-std=gnu23"])
        rc, out, err = run_zerocc([src("c23_auto_storage_multi.c"), "-std=gnu23", "-c", "-o",
                                   os.devnull])
        check("c23-auto-storage-multi-rejected",
              rc != 0 and "one initialized identifier" in err, f"rc={rc} err={err!r}")

        # -- -c: one object per input ------------------------------------------
        # (Derived output names are placed next to the input file, so run on
        # copies in the scratch dir.)
        for f in ("hello_main.c", "hello_impl.c"):
            shutil.copyfile(src(f), os.path.join(tmp, f))
        rc, out, err = run_zerocc(["-c", "hello_main.c", "hello_impl.c"], cwd=tmp)
        ok = rc == 0 and os.path.exists(os.path.join(tmp, "hello_main.o")) \
            and os.path.exists(os.path.join(tmp, "hello_impl.o"))
        check("c-multi", ok, f"rc={rc} err={err!r} ls={os.listdir(tmp)!r}")
        if ok:
            # The per-input objects must link (with the system linker) to a
            # working program.
            exe = os.path.join(tmp, "c_linked")
            lr = subprocess.run(
                ["gcc", "hello_main.o", "hello_impl.o", "-o", exe],
                cwd=tmp, capture_output=True, text=True)
            ok2 = lr.returncode == 0
            if ok2:
                rr = run_exe(exe)
                ok2 = rr.returncode == 0 and "result=42" in rr.stdout
            check("c-multi-links", ok2, f"gcc: {lr.stderr!r}")

        # -- -S: one assembly file per input ------------------------------------
        for f in ("hello_main.s", "hello_impl.s"):
            if os.path.exists(os.path.join(tmp, f)):
                os.unlink(os.path.join(tmp, f))
        rc, out, err = run_zerocc(["-S", "hello_main.c", "hello_impl.c"], cwd=tmp)
        ok = rc == 0 and os.path.exists(os.path.join(tmp, "hello_main.s")) \
            and os.path.exists(os.path.join(tmp, "hello_impl.s"))
        check("s-multi", ok, f"rc={rc} err={err!r} ls={os.listdir(tmp)!r}")

        # -- link with no -o: a.out (Sprint 712), not JIT -----------------------
        # Sprint 762: the a.out default is link-mode only; c-multi/s-multi/
        # dep-mmd-default above pin the -c/-S derived names it must not
        # hijack, and this pins the autotools-probe behavior it exists for.
        aout = os.path.join(tmp, "a.out")
        if os.path.exists(aout):
            os.unlink(aout)
        rc, out, err = run_zerocc(["hello_main.c", "hello_impl.c"], cwd=tmp)
        ok = rc == 0 and os.path.exists(aout) and "result=42" not in out
        if ok:
            rr = run_exe(aout)
            ok = rr.returncode == 0 and "result=42" in rr.stdout
        check("link-no-o-aout", ok,
              f"rc={rc} out={out!r} err={err!r} ls={os.listdir(tmp)!r}")

        # Both GNU signed spellings must stay typedefs across separate objects.
        for dialect in ("gnu11", "c17"):
            objects = []
            errors = []
            for part in ("a", "b"):
                target = os.path.join(tmp, f"gnu_signed_alias_{dialect}_{part}.o")
                rc, _, err = run_zerocc([f"-std={dialect}", "-O2", "-c",
                                         src(f"gnu_signed_alias_{part}.c"), "-o", target])
                if rc == 0:
                    objects.append(target)
                else:
                    errors.append(err)
            alias_exe = os.path.join(tmp, f"gnu_signed_alias_{dialect}")
            if len(objects) == 2:
                rc, _, err = run_zerocc([*objects, "-o", alias_exe])
                if rc != 0:
                    errors.append(err)
            rr = run_exe(alias_exe) if not errors else None
            check("gnu-signed-alias-" + dialect, rr is not None and rr.returncode == 0,
                  f"errors={errors!r}, execution={rr!r}")

        # -- error cases ---------------------------------------------------------
        # Sprint 432: _Complex long long is rejected on 32-bit targets, accepted on 64-bit.
        for tgt, bad in (("riscv32", True), ("aarch32", True), ("riscv64", False), ("aarch64", False)):
            rc, out, err = run_zerocc(["--target", tgt, "-c", "-o", os.path.join(tmp, "cx.o"), src("complex_ll32.c")])
            msg = "_Complex long long is not supported on 32-bit targets" in err
            check("complex-ll-" + tgt, (rc != 0 and msg) if bad else (rc == 0 and not msg),
                  f"rc={rc} err={err[:120]}")
        for tgt in ("riscv32", "aarch32", "riscv64", "aarch64"):
            rc, _, err = run_zerocc(["--target", tgt, "-c", "-o", os.path.join(tmp, "cx.o"),
                                     src("complex_wide_compound.c")])
            bad = tgt in ("riscv32", "aarch32")
            msg = "arithmetic, comparison and truth tests on _Complex long long" in err
            check("complex-wide-compound-" + tgt, (rc != 0 and msg) if bad else (rc == 0 and not msg),
                  f"rc={rc} err={err[:180]}")
        wide_exe = os.path.join(tmp, "wide_compound")
        rc, _, err = run_zerocc([src("complex_wide_compound.c"), "-o", wide_exe])
        rr = run_exe(wide_exe) if rc == 0 else None
        check("complex-wide-compound-value", rr is not None and rr.returncode == 0 and
              rr.stdout == "4294967297 109\n", f"rc={rc} err={err[:180]}")
        rc, out, err = run_zerocc(
            [src("dup_a.c"), src("dup_b.c"), "--run"])
        check("dup-def", rc != 0 and "multiple definition" in err,
              f"rc={rc} err={err!r}")

        rc, out, err = run_zerocc(
            [src("nomain_a.c"), src("nomain_b.c"), "--run"])
        check("no-main", rc != 0 and "undefined reference to 'main'" in err,
              f"rc={rc} err={err!r}")

        rc, out, err = run_zerocc(
            ["-c", src("hello_main.c"), src("hello_impl.c"),
             "-o", os.path.join(tmp, "one.o")])
        check("c-o-multi", rc != 0 and "cannot specify -o" in err,
              f"rc={rc} err={err!r}")

        # single input keeps the -o semantics
        rc, out, err = run_zerocc(
            ["-c", src("hello_impl.c"), "-o", os.path.join(tmp, "impl.o")])
        ok = rc == 0 and os.path.exists(os.path.join(tmp, "impl.o"))
        check("c-o-single", ok, f"rc={rc} err={err!r}")

        # -- dependency generation (-MMD / -MF / -MT) ---------------------------
        dep_dir = os.path.join(tmp, "dep_test")
        os.makedirs(os.path.join(dep_dir, "include"), exist_ok=True)
        with open(os.path.join(dep_dir, "include", "dep_hdr.h"), "w") as f:
            f.write("#ifndef DEP_HDR_H\n#define DEP_HDR_H\nint answer = 42;\n#endif\n")
        with open(os.path.join(dep_dir, "main.c"), "w") as f:
            f.write('#include "dep_hdr.h"\n#include "dep_hdr.h"\nint main(void) { return answer; }\n')

        # 1. Default -MMD: creates main.o and main.d in cwd, target main.o
        rc, out, err = run_zerocc(["-MMD", "-Iinclude", "-c", "main.c"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "main.d")
        o_path = os.path.join(dep_dir, "main.o")
        ok = rc == 0 and os.path.exists(d_path) and os.path.exists(o_path)
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "main.o:" in d_content and "main.c" in d_content and "include/dep_hdr.h" in d_content
            # Deduplication: header should only appear once
            ok = ok and d_content.count("dep_hdr.h") == 1
        check("dep-mmd-default", ok, f"rc={rc} err={err!r} d={d_content!r}")

        # 2. -MMD with -o: creates custom.d and custom.o, target custom.o
        os.unlink(d_path)
        os.unlink(o_path)
        rc, out, err = run_zerocc(["-MMD", "-Iinclude", "-c", "main.c", "-o", "custom.o"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "custom.d")
        o_path = os.path.join(dep_dir, "custom.o")
        ok = rc == 0 and os.path.exists(d_path) and os.path.exists(o_path)
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "custom.o:" in d_content and "main.c" in d_content and "include/dep_hdr.h" in d_content
        check("dep-mmd-output", ok, f"rc={rc} err={err!r} d={d_content!r}")

        # 3. -MMD with -MF: writes to custom.d
        os.unlink(d_path)
        os.unlink(o_path)
        rc, out, err = run_zerocc(["-MMD", "-MF", "my_rules.d", "-Iinclude", "-c", "main.c"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "my_rules.d")
        o_path = os.path.join(dep_dir, "main.o")
        ok = rc == 0 and os.path.exists(d_path) and os.path.exists(o_path)
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "main.o:" in d_content and "main.c" in d_content and "include/dep_hdr.h" in d_content
        check("dep-mmd-mf", ok, f"rc={rc} err={err!r} d={d_content!r}")

        # 4. -MMD with -MT: custom target name
        os.unlink(d_path)
        os.unlink(o_path)
        rc, out, err = run_zerocc(["-MMD", "-MT", "build/target.o", "-Iinclude", "-c", "main.c"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "main.d")
        ok = rc == 0 and os.path.exists(d_path)
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "build/target.o:" in d_content and "main.c" in d_content
        check("dep-mmd-mt", ok, f"rc={rc} err={err!r} d={d_content!r}")

        # 5. -MMD with -S: default target uses the .s output basename
        os.unlink(d_path)
        rc, out, err = run_zerocc(["-MMD", "-Iinclude", "-S", "main.c"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "main.d")
        ok = rc == 0 and os.path.exists(d_path) and os.path.exists(os.path.join(dep_dir, "main.s"))
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "main.s:" in d_content and "main.c" in d_content
        check("dep-mmd-asm", ok, f"rc={rc} err={err!r} d={d_content!r}")

        # Sprint 771: system dependency classification follows where the
        # file was found (not quote/angle spelling) and the include chain.
        for dirname in ("system", "obj"):
            os.makedirs(os.path.join(dep_dir, dirname))
        dep_root = Path(dep_dir)
        (dep_root / "system/system_dep.h").write_text("#include <nested_dep.h>\n")
        (dep_root / "include/nested_dep.h").write_text("#define NESTED_DEP 6\n")
        (dep_root / "dep_modes.c").write_text(
            '#include <dep_hdr.h>\n#include "system_dep.h"\n'
            'int dep_probe(void) { return answer + NESTED_DEP; }\n'
        )
        dep_compile = ["-Iinclude", "-isystem", "system", "-c", "dep_modes.c",
                       "-o", "obj/dep_modes.o"]
        for label, flags, want_system in (
            ("md", ["-MD"], True),
            ("mmd", ["-MMD"], False),
            ("md-mmd", ["-MD", "-MMD"], False),
            ("mmd-md", ["-MMD", "-MD"], False),
        ):
            dep_path = dep_root / (label + ".d")
            rc, out, err = run_zerocc(
                dep_compile + flags + ["-MT", "obj/dep_modes.o", "-MF", dep_path.name, "-MP"],
                cwd=dep_dir,
            )
            actual = dep_path.read_text().replace("\\\n", " ").splitlines() if dep_path.exists() else []
            expected = ["dep_modes.c", "include/dep_hdr.h"]
            if want_system:
                expected += ["system/system_dep.h", "include/nested_dep.h"]
            ok = (rc == 0 and bool(actual) and
                  actual[0].split() == ["obj/dep_modes.o:", *expected] and
                  actual[1:] == [d + ":" for d in expected[1:]])
            check(f"dep-system-{label}", ok, f"rc={rc} err={err!r} d={actual!r}")
        rc, out, err = run_zerocc(dep_compile + ["-MD"], cwd=dep_dir)
        dep_path = dep_root / "obj/dep_modes.d"
        actual = dep_path.read_text() if dep_path.exists() else ""
        check("dep-md-default-output", rc == 0 and actual.startswith("obj/dep_modes.o:") and
              "system/system_dep.h" in actual, f"rc={rc} err={err!r} d={actual!r}")

        # GCC's preprocessor option does not inherit the -o target unless
        # the driver dependency mode is also present. It overrides -MF and
        # -MMD's system-header filter, while still honoring explicit -MT.
        for label, extra, want_target in (
            ("source-target", [], "dep_modes.o"),
            ("explicit-mt", ["-MT", "explicit"], "explicit"),
            ("mixed-mmd-mf", ["-MMD", "-MF", "ignored.d"], "obj/dep_modes.o"),
        ):
            dep_path = dep_root / ("wp-" + label + ".d")
            rc, out, err = run_zerocc(dep_compile + extra + ["-Wp,-MD," + dep_path.name], cwd=dep_dir)
            actual = dep_path.read_text().replace("\\\n", " ").split() if dep_path.exists() else []
            expected = [want_target + ":", "dep_modes.c", "include/dep_hdr.h",
                        "system/system_dep.h", "include/nested_dep.h"]
            check(f"dep-wp-md-{label}", rc == 0 and actual == expected and not (dep_root / "ignored.d").exists(),
                  f"rc={rc} err={err!r} d={actual!r}")
        rc, out, err = run_zerocc(dep_compile + ["-Wp,-MD,"], cwd=dep_dir)
        check("dep-wp-md-missing-file", rc != 0 and "requires one dependency file name" in err,
              f"rc={rc} err={err!r}")

        for flag in ("-MD", "-MMD"):
            name = flag[1:].lower() + "-sysroot.d"
            (dep_root / "dep_sysroot.c").write_text('#include <errno.h>\nint dep_errno(void) { return errno; }\n')
            rc, out, err = run_zerocc(["--bundled-sysroot", flag, "-MF", name,
                                       "-c", "dep_sysroot.c"], cwd=dep_dir)
            dep_path = dep_root / name
            actual = dep_path.read_text() if dep_path.exists() else ""
            check("dep-sysroot-" + flag[1:].lower(), rc == 0 and "dep_sysroot.c" in actual and
                  ("/include/errno.h" in actual) == (flag == "-MD"),
                  f"rc={rc} err={err!r} d={actual!r}")

        check_header_precedence(scratch)
        check_platform_sysroot(scratch)
        check_decimal_targets(scratch)

        # -- -E preprocess-only ------------------------------------------------
        # 7. -E to stdout: includes expanded, no #include lines remain
        rc, out, err = run_zerocc(["-E", "-Iinclude", "main.c"], cwd=dep_dir)
        ok = rc == 0 and "int answer = 42;" in out and "int main(void)" in out
        ok = ok and "#include" not in out
        check("e-stdout", ok, f"rc={rc} err={err!r} out[:120]={out[:120]!r}")

        # 8. -E -o: writes the preprocessed output to a file, nothing on stdout
        rc, out, err = run_zerocc(["-E", "-Iinclude", "main.c", "-o", "main.i"], cwd=dep_dir)
        i_path = os.path.join(dep_dir, "main.i")
        ok = rc == 0 and os.path.exists(i_path) and out == ""
        if ok:
            with open(i_path) as f:
                i_content = f.read()
            ok = "int answer = 42;" in i_content and "int main(void)" in i_content
        check("e-output-file", ok, f"rc={rc} err={err!r}")

        # GCC-style configure probes use -E -P -o; ordinary -E is marker-free too.
        p_args = ["-Iinclude", "main.c"]
        p0_rc, p0_out, p0_err = run_zerocc(["-E"] + p_args, cwd=dep_dir)
        rc, out, err = run_zerocc(["-P", "-E"] + p_args, cwd=dep_dir)
        check("e-p-stdout", rc == p0_rc == 0 and out == p0_out and
              "int answer = 42;" in out and not re.search(r"^\s*#\s*(?:line\s+)?[0-9]+", out, re.M),
              f"rc={rc} err={err!r} plain_rc={p0_rc} plain_err={p0_err!r}")
        rc, out, err = run_zerocc(["-E", "-P", "-o", "probe.i"] + p_args, cwd=dep_dir)
        probe_file = dep_root / "probe.i"
        check("e-p-output-file", rc == 0 and not out and probe_file.exists() and
              probe_file.read_text() == p0_out, f"rc={rc} err={err!r}")

        # -dM dumps the final table after includes and -D/-U, not C text.
        (dep_root / "dm_header.h").write_text("#define ZC_DM_HEADER 7\n")
        (dep_root / "dm.c").write_text(
            '#include "dm_header.h"\n#define ZC_DM_GONE 1\n#undef ZC_DM_GONE\n'
            '#define ZC_DM_EMPTY\n#define ZC_DM_FUNC(x) ((x) + 1)\n'
            '#define ZC_DM_VA(x,...) x\n#define ZC_DM_GNU(args...) args\n'
            '#if 0\n#define ZC_DM_INACTIVE 1\n#endif\nint zc_dm_code;\n')
        dm_args = ["-E", "-dM", "-DZC_DM_CMD=12", "-DZC_DM_UNDONE", "-UZC_DM_UNDONE", "dm.c"]
        rc, out, err = run_zerocc(dm_args, cwd=dep_dir)
        definitions = {line.rstrip() for line in out.splitlines()}
        expected = {"#define ZC_DM_HEADER 7", "#define ZC_DM_CMD 12", "#define ZC_DM_EMPTY",
                    "#define ZC_DM_FUNC(x) ((x) + 1)", "#define ZC_DM_VA(x,...) x",
                    "#define ZC_DM_GNU(args...) args"}
        ok = (rc == 0 and expected <= definitions and all(line.startswith("#define ") for line in definitions) and
              not any(name in out for name in ("ZC_DM_GONE", "ZC_DM_UNDONE", "ZC_DM_INACTIVE", "zc_dm_code")))
        check("e-dm-final-macro-table", ok, f"rc={rc} err={err!r} missing={expected - definitions}")
        rc, out, err = run_zerocc(dm_args + ["-o", "macros.out"], cwd=dep_dir)
        dm_file = dep_root / "macros.out"
        check("e-dm-output-file", rc == 0 and out == "" and dm_file.exists() and
              expected <= {line.rstrip() for line in dm_file.read_text().splitlines()}, f"rc={rc} err={err!r}")
        rc, out, err = run_zerocc(["--target", "riscv32", "-dM", "-E", "dm.c"], cwd=dep_dir)
        check("e-dm-target-builtins", rc == 0 and "#define __riscv_xlen 32" in out.splitlines() and
              "#define __x86_64__" not in out, f"rc={rc} err={err!r}")
        rc, out, err = run_zerocc(["-dM", "-c", "dm.c"], cwd=dep_dir)
        check("dm-requires-e", rc != 0 and "-dM requires -E" in err, f"rc={rc} err={err!r}")

        # Explicit ISO dialects set the header feature predefine. Overrides
        # follow normal command-line order; no flag still means GNU11.
        iso = ("c89", "c99", "c11", "c17", "c23", "c2y")
        gnu = ("gnu89", "gnu99", "gnu11", "gnu17", "gnu23", "gnu2y")
        dialect_cases = [(std, [f"-std={std}"], "1") for std in iso]
        dialect_cases += [(std, [f"-std={std}"], None) for std in gnu]
        dialect_cases += [("default", [], None), ("long-option", ["--std=c11"], "1"),
                          ("last-gnu", ["-std=c11", "-std=gnu11"], None),
                          ("last-iso", ["-std=gnu11", "-std=c11"], "1"),
                          ("undef", ["-std=c11", "-U__STRICT_ANSI__"], None),
                          ("define", ["-std=gnu11", "-D__STRICT_ANSI__=7"], "7"),
                          ("redefine", ["-std=c11", "-D__STRICT_ANSI__=7"], "7")]
        for name, args, expected_value in dialect_cases:
            rc, out, err = run_zerocc([*args, "-E", "-dM", "dm.c"], cwd=dep_dir)
            actual = [line for line in out.splitlines() if line.startswith("#define __STRICT_ANSI__ ")]
            expected_lines = [] if expected_value is None else [f"#define __STRICT_ANSI__ {expected_value}"]
            check(f"e-dm-strict-{name}", rc == 0 and actual == expected_lines,
                  f"rc={rc} err={err!r} macro={actual!r}")

        # The bundled math.h must see the dialect prior to its features.h.
        (dep_root / "strict_math.c").write_text("#include <math.h>\n")
        for name, args, expect_double, expect_float in (
            ("c11", ["-std=c11"], False, False),
            ("gnu11", ["-std=gnu11"], True, True),
            ("iso-xopen", ["-std=c11", "-D_XOPEN_SOURCE=700"], True, False),
            ("iso-bsd", ["-std=c11", "-D_BSD_SOURCE=1"], True, True),
            ("iso-undef", ["-std=c11", "-U__STRICT_ANSI__"], True, True),
        ):
            rc, out, err = run_zerocc([*args, "--bundled-sysroot", "-E", "strict_math.c"], cwd=dep_dir)
            has_double = bool(re.search(r"\bdouble\s+j0\(double\)", out))
            has_float = bool(re.search(r"\bfloat\s+j0f\(float\)", out))
            has_base = bool(re.search(r"\bdouble\s+nan\(const char\s*\*", out))
            check(f"bundled-math-feature-mode-{name}", rc == 0 and has_base and
                  (has_double, has_float) == (expect_double, expect_float),
                  f"rc={rc} err={err!r} base={has_base} j0={has_double} j0f={has_float}")

        # 9. -E -MMD: dep file derived from the input name, target <base>.o
        os.unlink(d_path) if os.path.exists(d_path) else None
        rc, out, err = run_zerocc(["-E", "-MMD", "-Iinclude", "main.c"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "main.d")
        ok = rc == 0 and os.path.exists(d_path)
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "main.o:" in d_content and "main.c" in d_content and "include/dep_hdr.h" in d_content
        check("e-mmd", ok, f"rc={rc} err={err!r} d={d_content!r}")

        # 10. -E -o with multiple inputs is an error (like gcc)
        rc, out, err = run_zerocc(["-E", "-Iinclude", "-o", "both.i", "main.c", "main.c"], cwd=dep_dir)
        ok = rc != 0
        check("e-o-multi-err", ok, f"rc={rc} err={err!r}")

        # -- build-system compatibility (Sprint 52) ---------------------------
        with open(os.path.join(dep_dir, "compat.c"), "w") as f:
            f.write('#ifdef FOO\nint main(void) { return 1; }\n#else\nint main(void) { return 2; }\n#endif\n')

        # 11. ubiquitous gcc flags are accepted (harmless no-ops for zerocc)
        rc, out, err = run_zerocc(["-g", "-Wall", "-O2", "-fPIC", "-pthread", "-rdynamic", "-static",
                                   "-std=gnu11", "-m64", "-pipe", "compat.c", "--run"], cwd=dep_dir)
        ok = rc == 2
        check("compat-flags-accepted", ok, f"rc={rc} err={err!r}")

        # 11a. Joint 10 Stage 1/3c + 10.5: x86-64, AArch64, RISC-V and
        # AArch32 ELF -fPIC/-fPIE are live (no warning).
        for flags in (["-fPIC"], ["-fpic"], ["-fPIE"], ["-fpie"],
                      ["-fPIC", "-fno-semantic-interposition"],
                      ["--target", "aarch64", "-fPIC"],
                      ["--target", "riscv64", "-fPIC"],
                      ["--target", "riscv32", "-fPIC"],
                      ["-fPIC", "-fno-PIC"], []):
            rc, _, err = run_zerocc([*flags, "-c", "compat.c", "-o", "compat.o"], cwd=dep_dir)
            said = err.count("has no effect: ELF output is not position-independent")
            ok = rc == 0 and said == 0 and "warning:" not in err
            check(f"pic-live{''.join(flags) or '-none'}", ok, f"rc={rc} err={err!r}")
        for flags in (["--target", "aarch32", "-fPIC"],
                      ["--target", "aarch32", "-fPIE"],
                      ["--target", "aarch32", "-mthumb", "-fPIC"],
                      ["--target", "aarch32", "-fPIC", "-fno-PIC"]):
            rc, _, err = run_zerocc([*flags, "-c", "compat.c", "-o", "compat_a32.o"], cwd=dep_dir)
            ok = rc == 0 and "has no effect" not in err and "warning:" not in err
            check(f"pic-live-a32{''.join(flags[2:])}", ok, f"rc={rc} err={err!r}")

        # 11b. -L<dir> -l<name> own-linker archive resolution
        lib_dir = Path(dep_dir) / "libtest"
        lib_dir.mkdir(exist_ok=True)
        (lib_dir / "libfn.c").write_text("int libfn_add(int a, int b) { return a + b; }\n")
        (lib_dir / "main_l.c").write_text("int libfn_add(int, int);\nint main(void) { return libfn_add(19, 23); }\n")
        rc1, _, e1 = run_zerocc(["--bundled-sysroot", "-c", "libfn.c", "-o", "libfn.o"], cwd=str(lib_dir))
        rc2, _, e2 = run_zerocc(["--ar", "rcs", "libfn.a", "libfn.o"], cwd=str(lib_dir))
        rc3, _, e3 = run_zerocc(["--bundled-sysroot", "main_l.c", "-L.", "-lfn", "-o", "main_l"], cwd=str(lib_dir))
        rc4 = subprocess.run([str(lib_dir / "main_l")], check=False).returncode if rc3 == 0 else -1
        check("lib-search-L-l-ownlink", rc1 == 0 and rc2 == 0 and rc3 == 0 and rc4 == 42,
              f"rc={(rc1, rc2, rc3, rc4)} errs={(e1, e2, e3)}")

        # 12. -D/-U apply in command-line order (gcc semantics)
        rc_a, _, _ = run_zerocc(["-DFOO=1", "-UFOO", "compat.c", "--run"], cwd=dep_dir)
        rc_b, _, _ = run_zerocc(["-UFOO", "-DFOO=1", "compat.c", "--run"], cwd=dep_dir)
        ok = rc_a == 2 and rc_b == 1
        check("du-ordered", ok, f"rc_a={rc_a} rc_b={rc_b}")

        # 13. -include force-includes a header before the main source
        with open(os.path.join(dep_dir, "forced.h"), "w") as f:
            f.write("#define FORCED 1\nint forced_val(void) { return 9; }\n")
        with open(os.path.join(dep_dir, "inc_user.c"), "w") as f:
            f.write('#ifdef FORCED\nint main(void) { return forced_val() - 8; }\n#else\nint main(void) { return 3; }\n#endif\n')
        rc, out, err = run_zerocc(["-include", "forced.h", "inc_user.c", "--run"], cwd=dep_dir)
        ok = rc == 1
        check("include-force", ok, f"rc={rc} err={err!r}")

        # 14. -include of a missing file is a hard error
        rc, out, err = run_zerocc(["-include", "nope.h", "inc_user.c"], cwd=dep_dir)
        ok = rc != 0 and "No such file" in err
        check("include-missing-err", ok, f"rc={rc} err={err!r}")

        # 15. -isystem works like -I
        rc, out, err = run_zerocc(["-isystem", "include", "-c", "main.c", "-o", "isys.o"], cwd=dep_dir)
        ok = rc == 0 and os.path.exists(os.path.join(dep_dir, "isys.o"))
        check("isystem", ok, f"rc={rc} err={err!r}")

        # 16. unknown flags still error
        rc, out, err = run_zerocc(["-Ztotally-bogus", "main.c"], cwd=dep_dir)
        ok = rc != 0
        check("unknown-flag-err", ok, f"rc={rc} err={err!r}")

        # 6. Full combo: -MMD -MT target.o -MF combo.d -o my.o + make verification
        os.unlink(d_path)
        rc, out, err = run_zerocc(["-MMD", "-MT", "target.o", "-MF", "combo.d", "-Iinclude", "-c", "main.c", "-o", "my.o"], cwd=dep_dir)
        d_path = os.path.join(dep_dir, "combo.d")
        o_path = os.path.join(dep_dir, "my.o")
        ok = rc == 0 and os.path.exists(d_path) and os.path.exists(o_path)
        d_content = ""
        if ok:
            with open(d_path) as f:
                d_content = f.read()
            ok = "target.o:" in d_content and "main.c" in d_content and "include/dep_hdr.h" in d_content
            with open(os.path.join(dep_dir, "Makefile"), "w") as mf:
                mf.write("include combo.d\nall:\n\t@echo make-ok\n")
            make_res = subprocess.run(["make", "-f", "Makefile", "all"], cwd=dep_dir, capture_output=True, text=True)
            ok = ok and make_res.returncode == 0 and "make-ok" in make_res.stdout
        check("dep-mmd-combo-and-make", ok, f"rc={rc} err={err!r} d={d_content!r}")

    # Sprint 153 (Host Runtime #11 Phase 1): the driver's own dlfcn must
    # resolve JIT far-call symbols from the pre-baked embedded table
    # (tools/embed_symtab.py), with and without /proc/self/exe access.
    # JIT-only: AOT binaries link zero_rt, which carries no dlfcn.
        for mode in (None, "embedded", "proc"):
            env = dict(os.environ)
            if mode:
                env["ZERO_RT_DL"] = mode
            else:
                env.pop("ZERO_RT_DL", None)
            p = subprocess.run([BIN, src("dlopen_embedded.c"), "--run"],
                               capture_output=True, text=True, env=env, timeout=60)
            label = mode or "default"
            ok = p.returncode == 0 and "dlopen-embedded ok" in p.stdout
            check(f"dlopen-embedded-{label}", ok,
                  f"rc={p.returncode} out={p.stdout!r} err={p.stderr!r}")

        # Sprint 183 (Phase 6): Standalone AOT packaging with --zerocc-link
        plugin_c = os.path.join(tmp, "libplugin.c")
        plugin_so = "/tmp/libplugin_test.so"
        with open(plugin_c, "w") as f:
            f.write("int plugin_calc(int a, int b) { return a * 10 + b; }\n")
        subprocess.run(["gcc", "-shared", "-fPIC", plugin_c, "-o", plugin_so], check=True)

        aot_bin = os.path.join(tmp, "dlopen_aot_standalone")
        rc, out, err = run_zerocc(["--zerocc-link", src("dlopen_aot_standalone.c"), "-o", aot_bin])
        if rc == 0:
            pr = subprocess.run([aot_bin], capture_output=True, text=True, timeout=30)
            aot_ok = pr.returncode == 0 and "dlopen-aot-standalone ok" in pr.stdout
            check("dlopen-aot-standalone", aot_ok, f"rc={pr.returncode} out={pr.stdout!r} err={pr.stderr!r}")
        else:
            check("dlopen-aot-standalone", False, f"build failed: rc={rc} err={err!r}")

        # DWARF debug information (-g) tests
        dwarf_src = os.path.join(tmp, "dwarf_test.c")
        with open(dwarf_src, "w") as f:
            f.write(
                "int global_val = 42;\n"
                "struct Point { int x; int y; };\n"
                "enum Status { STATUS_OK = 0, STATUS_BUSY = 2 };\n"
                "int square(int a) {\n"
                "    int b = a * a;\n"
                "    return b;\n"
                "}\n"
                "int main(void) {\n"
                "    int x = 5;\n"
                "    struct Point pt = {10, 20};\n"
                "    enum Status st = STATUS_BUSY;\n"
                "    int y = square(x) + pt.x + (int)st;\n"
                "    return y;\n"
                "}\n"
            )

        # The first definition need not be the first symbol. Register the
        # file before any location, once per assembly output, then let GNU
        # as build the line table and verify that it names the source file.
        forward = os.path.join(tmp, "dwarf_forward.c")
        with open(forward, "w") as f:
            f.write("int twice(int value);\n"
                    "int twice(int value) { return value * 2; }\n"
                    "int main(void) { return twice(21) != 42; }\n")
        gcc, readelf = shutil.which("gcc"), shutil.which("readelf")
        for level in range(4):
            for flag in ("-g", "-gdwarf-5"):
                name = f"dwarf-text-forward-{flag[1:]}-O{level}"
                asm, obj = os.path.join(tmp, name + ".s"), os.path.join(tmp, name + ".o")
                rc, _, err = run_zerocc([f"-O{level}", flag, "-S", forward, "-o", asm])
                if rc or not gcc or not readelf:
                    check(name, False, err or "requires gcc and readelf")
                    continue
                text = Path(asm).read_text()
                files = list(re.finditer(r"(?m)^\s*\.file\s+1\s", text))
                loc = re.search(r"(?m)^\s*\.loc\s+1\s", text)
                if len(files) != 1 or not loc or files[0].start() >= loc.start():
                    check(name, False, "expected one .file 1 before the first .loc 1")
                    continue
                p = subprocess.run([gcc, "-c", asm, "-o", obj], capture_output=True, text=True, timeout=30)
                if p.returncode:
                    check(name, False, p.stderr)
                    continue
                p = subprocess.run([readelf, "--debug-dump=decodedline", obj],
                                   capture_output=True, text=True, timeout=30)
                check(name, p.returncode == 0 and "dwarf_forward.c" in p.stdout, p.stdout + p.stderr)

        # 1. -g -c produces .debug_* sections
        dwarf_obj = os.path.join(tmp, "dwarf_test.o")
        rc, out, err = run_zerocc(["-g", "-c", dwarf_src, "-o", dwarf_obj])
        readelf = shutil.which("readelf")
        if rc == 0 and readelf:
            p = subprocess.run([readelf, "-S", dwarf_obj], capture_output=True, text=True)
            has_sections = (".debug_info" in p.stdout and ".debug_line" in p.stdout and
                            ".debug_abbrev" in p.stdout and ".debug_str" in p.stdout)
            check("dwarf-sections-present", has_sections, p.stdout)
        else:
            check("dwarf-sections-present", rc == 0, err)

        # 2. -g0 produces no debug sections
        nog_obj = os.path.join(tmp, "dwarf_nog.o")
        rc, out, err = run_zerocc(["-g0", "-c", dwarf_src, "-o", nog_obj])
        if rc == 0 and readelf:
            p = subprocess.run([readelf, "-S", nog_obj], capture_output=True, text=True)
            no_sections = (".debug_info" not in p.stdout and ".debug_line" not in p.stdout)
            check("dwarf-g0-sections-absent", no_sections, p.stdout)
        else:
            check("dwarf-g0-sections-absent", rc == 0, err)

        # 2b. -g with a self-referential anonymous-struct member must not crash
        # the compiler (c-torture compile/pr67106: unbounded type recursion).
        selfref_src = os.path.join(tmp, "dwarf_selfref.c")
        with open(selfref_src, "w") as f:
            f.write("typedef struct S S;\nstruct S { struct { S *s; }; int a; };\nS g;\n")
        rc, out, err = run_zerocc(["-g", "-c", selfref_src, "-o", os.path.join(tmp, "dwarf_selfref.o")])
        check("dwarf-selfref-anon-struct", rc == 0, f"rc={rc} err={err!r}")

        # 2c. `((a)+(b))` is not a pure paren run: it must compile and fold
        # (c-torture compile/920428-2; test/jit/const_paren_run_test.c).
        cp_src = os.path.join(tmp, "const_paren_run.c")
        with open(cp_src, "w") as f:
            f.write("enum { E = ((2)+(8)) };\nstruct S { int a[((2)+(8))]; };\n"
                    "int chk[(sizeof(struct S) == 40 && E == 10) ? 1 : -1];\n")
        rc, out, err = run_zerocc(["-c", cp_src, "-o", os.path.join(tmp, "const_paren_run.o")])
        check("const-paren-run-not-pure", rc == 0, f"rc={rc} err={err!r}")

        # 3. Interactive GDB source-level debugging test
        gdb = shutil.which("gdb")
        if gdb:
            dwarf_exe = os.path.join(tmp, "dwarf_test_exe")
            rc, out, err = run_zerocc(["-g", dwarf_src, "-o", dwarf_exe])
            if rc == 0:
                gdb_cmd = [
                    gdb, "--batch",
                    "-ex", "b main",
                    "-ex", "r",
                    "-ex", "n",
                    "-ex", "print x",
                    "-ex", "n",
                    "-ex", "print pt.x",
                    "-ex", "print pt.y",
                    "-ex", "print pt",
                    "-ex", "n",
                    "-ex", "print st",
                    "-ex", "ptype struct Point",
                    "-ex", "b square",
                    "-ex", "c",
                    "-ex", "print a",
                    "-ex", "bt",
                    "-ex", "print global_val",
                    "-ex", "c",
                    dwarf_exe
                ]
                gp = subprocess.run(gdb_cmd, capture_output=True, text=True, timeout=30)
                gdb_ok = (gp.returncode == 0 and
                          "$1 = 5" in gp.stdout and
                          "$2 = 10" in gp.stdout and
                          "$3 = 20" in gp.stdout and
                          "$4 = {x = 10, y = 20}" in gp.stdout and
                          "$5 = STATUS_BUSY" in gp.stdout and
                          "struct Point" in gp.stdout and
                          "$6 = 5" in gp.stdout and
                          "$7 = 42" in gp.stdout and
                          "#0  square" in gp.stdout and
                          "in main ()" in gp.stdout)
                check("dwarf-gdb-session", gdb_ok, f"gdb out={gp.stdout!r}")
            else:
                check("dwarf-gdb-session", False, f"compile failed: {err}")

        # 4. Cross-target DWARF emission
        for tgt in ("aarch64", "riscv64"):
            tgt_obj = os.path.join(tmp, f"dwarf_{tgt}.o")
            rc, out, err = run_zerocc(["--target", tgt, "-g", "-c", dwarf_src, "-o", tgt_obj])
            if rc == 0 and readelf:
                p = subprocess.run([readelf, "-S", tgt_obj], capture_output=True, text=True)
                has_secs = (".debug_info" in p.stdout and ".debug_line" in p.stdout)
                check(f"dwarf-cross-{tgt}", has_secs, p.stdout)
            else:
                check(f"dwarf-cross-{tgt}", rc == 0, err)

        # 4a. Sprint 569 DWARF residuals: restrict/atomic-pointer member
        # nesting, enum enumerator scoping + plain-enum unsigned choice,
        # VLA upper bound expression.
        res_src = os.path.join(tmp, "dwarf569.c")
        with open(res_src, "w") as f:
            f.write("struct S { int *restrict p; _Atomic int *q; int * _Atomic r; int a; };\n"
                    "struct S s;\n"
                    "enum E { EA = 1, EB = 2 };\n"
                    "enum F { FA = 0, FB = 4000000000U };\n"
                    "enum G { GA = -1, GB = 2 };\n"
                    "enum E e; enum F ff; enum G g;\n"
                    "int f(int n) { int vla[n]; vla[0] = n; return vla[0]; }\n"
                    "int main(void) { return f(3) != 3; }\n")
        res_obj = os.path.join(tmp, "dwarf569.o")
        rc, out, err = run_zerocc(["-g", "-c", res_src, "-o", res_obj])
        if rc == 0 and readelf:
            pi = subprocess.run([readelf, "--debug-dump=info", res_obj],
                                capture_output=True, text=True)
            info = pi.stdout
            check("dwarf569-restrict-member", "DW_TAG_restrict_type" in info, info[-2000:])
            check("dwarf569-atomic-members",
                  info.count("DW_TAG_atomic_type") >= 2 and "DW_AT_data_member_location: 16" in info,
                  info[-2000:])
            # Each enum DIE lists only its own enumerators: EA/EB, FA/FB, GA/GB
            # appear exactly once each.
            check("dwarf569-enum-scoping",
                  all(info.count(": " + n + "\n") == 1 for n in ("EA", "EB", "FA", "FB", "GA", "GB")),
                  info[-2000:])
            check("dwarf569-vla-bound", "DW_AT_upper_bound" in info and "DW_OP_fbreg" in info,
                  info[-2000:])
        else:
            check("dwarf569-compile", rc == 0, err)

        # 4b. DWARF 5 (-gdwarf-5) debug info tests
        d5_obj = os.path.join(tmp, "dwarf5_test.o")
        rc, out, err = run_zerocc(["-gdwarf-5", "-c", dwarf_src, "-o", d5_obj])
        if rc == 0 and readelf:
            p = subprocess.run([readelf, "-S", d5_obj], capture_output=True, text=True)
            has_d5_sections = (".debug_info" in p.stdout and ".debug_line" in p.stdout and
                               ".debug_line_str" in p.stdout and ".debug_rnglists" in p.stdout)
            check("dwarf5-sections-present", has_d5_sections, p.stdout)

            pi = subprocess.run([readelf, "-wi", d5_obj], capture_output=True, text=True)
            check("dwarf5-version-5", "Version:       5" in pi.stdout and "DW_UT_compile" in pi.stdout, pi.stdout)
        else:
            check("dwarf5-sections-present", rc == 0, err)

        if gdb:
            d5_exe = os.path.join(tmp, "dwarf5_test_exe")
            rc, out, err = run_zerocc(["-gdwarf-5", dwarf_src, "-o", d5_exe])
            if rc == 0:
                gdb_cmd_d5 = [
                    gdb, "--batch",
                    "-ex", "b main",
                    "-ex", "r",
                    "-ex", "n",
                    "-ex", "print x",
                    "-ex", "n",
                    "-ex", "print pt.x",
                    "-ex", "print pt.y",
                    "-ex", "print pt",
                    "-ex", "n",
                    "-ex", "print st",
                    "-ex", "ptype struct Point",
                    "-ex", "b square",
                    "-ex", "c",
                    "-ex", "print a",
                    "-ex", "bt",
                    "-ex", "print global_val",
                    "-ex", "c",
                    d5_exe
                ]
                gp5 = subprocess.run(gdb_cmd_d5, capture_output=True, text=True, timeout=30)
                gdb5_ok = (gp5.returncode == 0 and
                           "$1 = 5" in gp5.stdout and
                           "$2 = 10" in gp5.stdout and
                           "$3 = 20" in gp5.stdout and
                           "$4 = {x = 10, y = 20}" in gp5.stdout and
                           "$5 = STATUS_BUSY" in gp5.stdout and
                           "struct Point" in gp5.stdout and
                           "$6 = 5" in gp5.stdout and
                           "$7 = 42" in gp5.stdout and
                           "#0  square" in gp5.stdout and
                           "in main ()" in gp5.stdout)
                check("dwarf5-gdb-session", gdb5_ok, f"gdb out={gp5.stdout!r}")
            else:
                check("dwarf5-gdb-session", False, f"compile failed: {err}")

        for tgt in ("aarch64", "riscv64"):
            tgt_d5 = os.path.join(tmp, f"dwarf5_{tgt}.o")
            rc, out, err = run_zerocc(["--target", tgt, "-gdwarf-5", "-c", dwarf_src, "-o", tgt_d5])
            if rc == 0 and readelf:
                p = subprocess.run([readelf, "-S", tgt_d5], capture_output=True, text=True)
                has_secs = (".debug_info" in p.stdout and ".debug_line_str" in p.stdout and
                            ".debug_rnglists" in p.stdout)
                check(f"dwarf5-cross-{tgt}", has_secs, p.stdout)
            else:
                check(f"dwarf5-cross-{tgt}", rc == 0, err)

        # 4c. Decimal/exotic FP base types (Sprint 535): _Decimal32/64/128
        # must be DW_TAG_base_type DIEs with DW_ATE_decimal_float (15) and
        # sizes 4/8/16 (gcc convention), reached from members, array
        # members, typedefs, globals, params, locals and pointers - not
        # masquerading as float/double. Same table: __float128, _Float16,
        # __bf16, _Complex float/double/long double.
        dec_src = os.path.join(tmp, "dwarf_decimal.c")
        with open(dec_src, "w") as f:
            f.write(
                "typedef _Decimal64 D64;\n"
                "typedef _Decimal128 D128arr[2];\n"
                "struct DS { _Decimal32 d32; _Decimal64 d64; _Decimal128 d128;\n"
                "            _Decimal64 arr[3]; D64 td; __float128 f128;\n"
                "            _Float16 f16; __bf16 bf; _Complex double cx; };\n"
                "_Decimal32 g32; _Decimal128 g128; struct DS gs;\n"
                "typedef _Decimal32 Row32[2];\n"
                "struct DecimalPtrs { _Decimal128 *direct128; Row32 (*nested32)[3]; };\n"
                "struct DecimalPtrs debug_ptrs;\n"
                "_Complex float gcf; _Complex long double gcld;\n"
                "int df(_Decimal32 p32, _Decimal128 p128, _Decimal64 *pp) {\n"
                "    _Decimal64 l64 = *pp;\n"
                "    return (int)p32 + (int)p128 + (int)l64;\n"
                "}\n"
                "int main(void) { D128arr la; la[0] = g128;\n"
                "    return df(g32, la[1], &gs.d64); }\n"
            )
        dec_obj = os.path.join(tmp, "dwarf_decimal.o")
        rc, out, err = run_zerocc(["-g", "-c", dec_src, "-o", dec_obj])
        if rc == 0 and readelf:
            pi = subprocess.run([readelf, "-wi", dec_obj],
                                capture_output=True, text=True)
            dies = {}
            cur = None
            for line in pi.stdout.splitlines():
                m = re.match(r"\s*<\d+><([0-9a-f]+)>: Abbrev Number: \d+ "
                             r"\((DW_TAG_\w+)\)", line)
                if m:
                    cur = {"tag": m.group(2)}
                    dies[int(m.group(1), 16)] = cur
                    continue
                m = re.match(r"\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*: (.*)", line)
                if m and cur is not None:
                    cur[m.group(1)] = m.group(2).strip()
            def die_name(d):
                n = d.get("DW_AT_name", "")
                return n.rsplit("): ", 1)[-1] if "): " in n else n
            def type_of(name):
                for d in dies.values():
                    if die_name(d) == name and "DW_AT_type" in d:
                        ref = re.search(r"<0x([0-9a-f]+)>", d["DW_AT_type"])
                        if ref:
                            return dies.get(int(ref.group(1), 16), {})
                return {}
            def base_ok(name, want_name, want_size, want_enc):
                t = type_of(name)
                return (t.get("tag") == "DW_TAG_base_type" and
                        die_name(t) == want_name and
                        t.get("DW_AT_byte_size") == str(want_size) and
                        t.get("DW_AT_encoding", "").split("\t")[0].strip()
                        == str(want_enc))
            dec_ok = (
                base_ok("d32", "_Decimal32", 4, 15) and
                base_ok("d64", "_Decimal64", 8, 15) and
                base_ok("d128", "_Decimal128", 16, 15) and
                base_ok("td", "_Decimal64", 8, 15) and
                base_ok("g32", "_Decimal32", 4, 15) and
                base_ok("g128", "_Decimal128", 16, 15) and
                base_ok("p32", "_Decimal32", 4, 15) and
                base_ok("p128", "_Decimal128", 16, 15) and
                base_ok("l64", "_Decimal64", 8, 15) and
                base_ok("D64", "_Decimal64", 8, 15))
            check("dwarf-decimal-base-types", dec_ok, pi.stdout)
            arr_t = type_of("arr")
            arr_elem = {}
            if arr_t.get("tag") == "DW_TAG_array_type":
                ref = re.search(r"<0x([0-9a-f]+)>", arr_t.get("DW_AT_type", ""))
                if ref:
                    arr_elem = dies.get(int(ref.group(1), 16), {})
            check("dwarf-decimal-array-member",
                  arr_elem.get("tag") == "DW_TAG_base_type" and
                  die_name(arr_elem) == "_Decimal64" and
                  arr_elem.get("DW_AT_byte_size") == "8",
                  pi.stdout)
            ptr_t = type_of("pp")
            ptr_elem = {}
            if ptr_t.get("tag") == "DW_TAG_pointer_type":
                ref = re.search(r"<0x([0-9a-f]+)>", ptr_t.get("DW_AT_type", ""))
                if ref:
                    ptr_elem = dies.get(int(ref.group(1), 16), {})
            check("dwarf-decimal-pointer",
                  die_name(ptr_elem) == "_Decimal64", pi.stdout)
            def referenced_type(d):
                ref = re.search(r"<0x([0-9a-f]+)>", d.get("DW_AT_type", ""))
                return dies.get(int(ref.group(1), 16), {}) if ref else {}

            def decimal_chain(name, wrappers, width):
                die = type_of(name)
                for wrapper in wrappers:
                    if die.get("tag") != "DW_TAG_" + wrapper:
                        return False
                    die = referenced_type(die)
                return (die.get("tag") == "DW_TAG_base_type" and
                        die_name(die) == f"_Decimal{width}" and
                        die.get("DW_AT_byte_size") == str(width // 8) and
                        die.get("DW_AT_encoding", "").split("\t")[0].strip() == "15")

            check("dwarf-decimal-wrapper-leaves",
                  decimal_chain("direct128", ("pointer_type",), 128) and
                  decimal_chain("nested32", ("pointer_type", "array_type", "array_type"), 32),
                  pi.stdout)
            exotic_ok = (
                base_ok("f128", "_Float128", 16, 4) and
                base_ok("f16", "_Float16", 2, 4) and
                base_ok("bf", "__bf16", 2, 4) and
                base_ok("cx", "complex double", 16, 3) and
                base_ok("gcf", "complex float", 8, 3) and
                base_ok("gcld", "complex long double", 32, 3))
            check("dwarf-exotic-fp-base-types", exotic_ok, pi.stdout)
        else:
            check("dwarf-decimal-base-types", rc == 0, err)

        # 4d. DWARF sibling DIEs (Sprint 536): qualifier wrapping
        # (atomic/const/volatile/restrict), fixed-underlying enum
        # size/encoding/underlying, GNU vector array DIE, typedef'd
        # complex/_Float32 member flavor, function-pointer subroutine
        # DIE, flexible-array subrange without upper bound. gcc shape.
        sib_src = os.path.join(tmp, "dwarf_siblings.c")
        with open(sib_src, "w") as f:
            f.write(
                "typedef int v4si __attribute__((vector_size(16)));\n"
                "typedef _Complex double cdouble;\n"
                "typedef _Float32 f32;\n"
                "enum Small : unsigned char { SA=1, SB=2 };\n"
                "enum Big : long { BA=1, BB=2 };\n"
                "struct SS { _Atomic int ai; _Atomic _Decimal64 ad;\n"
                "            enum Small es; enum Big eb;\n"
                "            const int ci; volatile int vi;\n"
                "            int *restrict rp; int flex[]; };\n"
                "struct SV { v4si v; };\n"
                "struct SC { cdouble cd; f32 f; };\n"
                "_Atomic long g_atomic; enum Small g_es; v4si g_vec;\n"
                "struct SS g_s; struct SV g_sv; struct SC g_sc;\n"
                "int sf(_Atomic int p, enum Small e, v4si v, const int *cp) {\n"
                "    _Atomic int la = p; enum Big lb = BA; v4si lv = v;\n"
                "    const volatile int cv = 3; int (*fp)(int) = 0;\n"
                "    return la + e + lv[0] + cv + (fp!=0) + *cp + lb;\n"
                "}\n"
                "int main(void) { return sf(1, SA, (v4si){1,2,3,4}, &(int){5}); }\n"
            )
        sib_obj = os.path.join(tmp, "dwarf_siblings.o")
        rc, out, err = run_zerocc(["-g", "-c", sib_src, "-o", sib_obj])
        if rc == 0 and readelf:
            pi = subprocess.run([readelf, "-wi", sib_obj],
                                capture_output=True, text=True)
            dies = {}
            cur = None
            for line in pi.stdout.splitlines():
                m = re.match(r"\s*<\d+><([0-9a-f]+)>: Abbrev Number: \d+ "
                             r"\((DW_TAG_\w+)\)", line)
                if m:
                    cur = {"tag": m.group(2)}
                    dies[int(m.group(1), 16)] = cur
                    continue
                m = re.match(r"\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*: (.*)", line)
                if m and cur is not None:
                    cur[m.group(1)] = m.group(2).strip()
            def sname(d):
                n = d.get("DW_AT_name", "")
                return n.rsplit("): ", 1)[-1] if "): " in n else n
            def stype_of(name):
                for d in dies.values():
                    if sname(d) == name and "DW_AT_type" in d:
                        ref = re.search(r"<0x([0-9a-f]+)>", d["DW_AT_type"])
                        if ref:
                            return dies.get(int(ref.group(1), 16), {})
                return {}
            def inner(d):
                ref = re.search(r"<0x([0-9a-f]+)>", d.get("DW_AT_type", ""))
                return dies.get(int(ref.group(1), 16), {}) if ref else {}
            def qual_ok(name, tag, inner_name):
                t = stype_of(name)
                return t.get("tag") == tag and sname(inner(t)) == inner_name
            check("dwarf-atomic-type",
                  qual_ok("ai", "DW_TAG_atomic_type", "int") and
                  qual_ok("ad", "DW_TAG_atomic_type", "_Decimal64") and
                  qual_ok("g_atomic", "DW_TAG_atomic_type", "long int") and
                  qual_ok("p", "DW_TAG_atomic_type", "int") and
                  qual_ok("la", "DW_TAG_atomic_type", "int"),
                  pi.stdout)
            def enum_ok(name, want_name, want_size, want_enc, und_name):
                t = stype_of(name)
                return (t.get("tag") == "DW_TAG_enumeration_type" and
                        sname(t) == want_name and
                        t.get("DW_AT_byte_size") == str(want_size) and
                        t.get("DW_AT_encoding", "").split("\t")[0].strip()
                        == str(want_enc) and
                        sname(inner(t)) == und_name)
            check("dwarf-fixed-enum-type",
                  enum_ok("es", "Small", 1, 7, "unsigned char") and
                  enum_ok("eb", "Big", 8, 5, "long int") and
                  enum_ok("g_es", "Small", 1, 7, "unsigned char") and
                  enum_ok("lb", "Big", 8, 5, "long int"),
                  pi.stdout)
            def vec_ok(name, elem_name):
                t = stype_of(name)
                return (t.get("tag") == "DW_TAG_array_type" and
                        t.get("DW_AT_GNU_vector") == "1" and
                        sname(inner(t)) == elem_name)
            check("dwarf-vector-type",
                  vec_ok("v", "int") and vec_ok("g_vec", "int") and
                  vec_ok("lv", "int") and vec_ok("v4si", "int"),
                  pi.stdout)
            check("dwarf-typedef-member-flavor",
                  sname(stype_of("cd")) == "complex double" and
                  sname(stype_of("f")) == "_Float32",
                  pi.stdout)
            cv_t = stype_of("cv")
            check("dwarf-qualifier-types",
                  qual_ok("ci", "DW_TAG_const_type", "int") and
                  qual_ok("vi", "DW_TAG_volatile_type", "int") and
                  cv_t.get("tag") == "DW_TAG_volatile_type" and
                  inner(cv_t).get("tag") == "DW_TAG_const_type" and
                  stype_of("cp").get("tag") == "DW_TAG_pointer_type" and
                  inner(stype_of("cp")).get("tag") == "DW_TAG_const_type",
                  pi.stdout)
            fp_t = stype_of("fp")
            check("dwarf-fnptr-subroutine",
                  fp_t.get("tag") == "DW_TAG_pointer_type" and
                  inner(fp_t).get("tag") == "DW_TAG_subroutine_type" and
                  sname(inner(inner(fp_t))) == "int",
                  pi.stdout)
            flex_t = stype_of("flex")
            flex_sub = [d for d in dies.values()
                        if d.get("tag") == "DW_TAG_subrange_type"
                        and "DW_AT_upper_bound" not in d
                        and "DW_AT_type" in d]
            check("dwarf-flexible-array",
                  flex_t.get("tag") == "DW_TAG_array_type" and
                  len(flex_sub) >= 1,
                  pi.stdout)
        else:
            check("dwarf-atomic-type", rc == 0, err)

        # 4e. Member base-record lifetime (Sprint 537): the combined
        # shape 536 had to split - two vector typedefs and one struct
        # carrying atomic/decimal/enum/vector/complex/_Float32 members
        # plus a function using them. Member base records point into
        # the type pool; DWARF emission runs after compilation, so a
        # pool freed at compile end described garbage here (enum Big
        # member as a nameless 59-byte enum, vector member as int) or
        # segfaulted the compiler. Resolve every member DIE.
        comb_src = os.path.join(tmp, "dwarf_combined_members.c")
        with open(comb_src, "w") as f:
            f.write(
                "typedef int v4si __attribute__((vector_size(16)));\n"
                "typedef double v2df __attribute__((vector_size(16)));\n"
                "typedef _Complex double cdouble;\n"
                "typedef _Float32 f32;\n"
                "enum Small : unsigned char { SA=1, SB=2 };\n"
                "enum Big : long { BA=1, BB=2 };\n"
                "struct SS { _Atomic int ai; _Atomic _Decimal64 ad;\n"
                "            enum Small es; enum Big eb; v4si v; cdouble cd;\n"
                "            f32 f; const int ci; volatile int vi;\n"
                "            int *restrict rp; int flex[]; };\n"
                "_Atomic long g_atomic; enum Small g_es; v2df g_vec;\n"
                "struct SS g_s;\n"
                "int sf(_Atomic int p, enum Small e, v4si v, const int *cp) {\n"
                "    _Atomic int la = p; enum Big lb = BA; v4si lv = v;\n"
                "    const volatile int cv = 3; int (*fp)(int) = 0;\n"
                "    return la + e + lv[0] + cv + (fp!=0) + *cp + lb;\n"
                "}\n"
                "int main(void) { return sf(1, SA, (v4si){1,2,3,4}, &(int){5}); }\n"
            )
        comb_obj = os.path.join(tmp, "dwarf_combined_members.o")
        rc, out, err = run_zerocc(["-g", "-c", comb_src, "-o", comb_obj])
        if rc == 0 and readelf:
            pi = subprocess.run([readelf, "-wi", comb_obj],
                                capture_output=True, text=True)
            dies = {}
            cur = None
            for line in pi.stdout.splitlines():
                m = re.match(r"\s*<\d+><([0-9a-f]+)>: Abbrev Number: \d+ "
                             r"\((DW_TAG_\w+)\)", line)
                if m:
                    cur = {"tag": m.group(2)}
                    dies[int(m.group(1), 16)] = cur
                    continue
                m = re.match(r"\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*: (.*)", line)
                if m and cur is not None:
                    cur[m.group(1)] = m.group(2).strip()
            def cname(d):
                n = d.get("DW_AT_name", "")
                return n.rsplit("): ", 1)[-1] if "): " in n else n
            def ctype_of(name):
                for d in dies.values():
                    if cname(d) == name and "DW_AT_type" in d:
                        ref = re.search(r"<0x([0-9a-f]+)>", d["DW_AT_type"])
                        if ref:
                            return dies.get(int(ref.group(1), 16), {})
                return {}
            def cinner(d):
                ref = re.search(r"<0x([0-9a-f]+)>", d.get("DW_AT_type", ""))
                return dies.get(int(ref.group(1), 16), {}) if ref else {}
            eb_t = ctype_of("eb")
            es_t = ctype_of("es")
            v_t = ctype_of("v")
            check("dwarf-combined-member-records",
                  eb_t.get("tag") == "DW_TAG_enumeration_type" and
                  cname(eb_t) == "Big" and
                  eb_t.get("DW_AT_byte_size") == "8" and
                  cname(cinner(eb_t)) == "long int" and
                  es_t.get("tag") == "DW_TAG_enumeration_type" and
                  cname(es_t) == "Small" and
                  es_t.get("DW_AT_byte_size") == "1" and
                  v_t.get("tag") == "DW_TAG_array_type" and
                  v_t.get("DW_AT_GNU_vector") == "1" and
                  cname(cinner(v_t)) == "int" and
                  cname(ctype_of("cd")) == "complex double" and
                  cname(ctype_of("f")) == "_Float32" and
                  ctype_of("ai").get("tag") == "DW_TAG_atomic_type" and
                  cname(cinner(ctype_of("g_vec"))) == "double",
                  pi.stdout)
        else:
            check("dwarf-combined-member-records", rc == 0, err)

        # 5. Cross-TU LTO (-flto): cross-TU inlining, IPCP, const globals,
        # dead branch/function/global elimination, and static isolation.
        lto_dir = os.path.join(tmp, "lto")
        os.makedirs(lto_dir, exist_ok=True)

        # 5a. lto_cross_inline
        ci_lib = os.path.join(lto_dir, "ci_lib.c")
        ci_main = os.path.join(lto_dir, "ci_main.c")
        ci_exe = os.path.join(lto_dir, "ci_exe")
        with open(ci_lib, "w") as f:
            f.write(
                "int dead_unused_global = 999;\n"
                "int dead_unused_helper(int x) { return x * 13 + dead_unused_global; }\n"
                "int cross_add_mul(int a, int b) { return a * 3 + b; }\n"
            )
        with open(ci_main, "w") as f:
            f.write(
                "int cross_add_mul(int a, int b);\n"
                "int main(void) { return cross_add_mul(10, 5) == 35 ? 0 : 1; }\n"
            )
        rc, out, err = run_zerocc(["-flto", "-O1", ci_lib, ci_main, "-o", ci_exe])
        if rc == 0:
            erc = run_exe(ci_exe).returncode
            syms_ok = True
            if readelf:
                sp = subprocess.run([readelf, "-s", ci_exe], capture_output=True, text=True)
                syms_ok = ("dead_unused_helper" not in sp.stdout and
                           "dead_unused_global" not in sp.stdout and
                           "cross_add_mul" not in sp.stdout)
            jrc, _, jerr = run_zerocc(["-flto", "-O1", "--run", ci_lib, ci_main])
            check("lto_cross_inline", erc == 0 and syms_ok and jrc == 0,
                  f"erc={erc} syms_ok={syms_ok} jrc={jrc} jerr={jerr!r}")
        else:
            check("lto_cross_inline", False, f"compile failed: {err}")

        # 5b. lto_ipcp_and_const_global (proves dead branches calling undefined symbols are pruned)
        ip_cfg = os.path.join(lto_dir, "ip_cfg.c")
        ip_main = os.path.join(lto_dir, "ip_main.c")
        ip_exe = os.path.join(lto_dir, "ip_exe")
        with open(ip_cfg, "w") as f:
            f.write(
                "const int LTO_FEATURE_FLAG = 1;\n"
                "int lto_cfg_mode = 2;\n"
                "int never_defined_symbol_lto(void);\n"
                "int pure_key(void) { return 40 + lto_cfg_mode; }\n"
                "int ipcp_compute(int x, int selector) {\n"
                "    if (selector == 77) return x + pure_key();\n"
                "    return never_defined_symbol_lto();\n"
                "}\n"
            )
        with open(ip_main, "w") as f:
            f.write(
                "extern const int LTO_FEATURE_FLAG;\n"
                "extern int lto_cfg_mode;\n"
                "int ipcp_compute(int x, int selector);\n"
                "int never_defined_symbol_lto(void);\n"
                "int main(void) {\n"
                "    int a = LTO_FEATURE_FLAG ? ipcp_compute(8, 77) : never_defined_symbol_lto();\n"
                "    if (lto_cfg_mode != 2) return never_defined_symbol_lto();\n"
                "    return a == 50 ? 0 : 1;\n"
                "}\n"
            )
        rc, out, err = run_zerocc(["-flto", "-O2", ip_cfg, ip_main, "-o", ip_exe])
        if rc == 0:
            erc = run_exe(ip_exe).returncode
            jrc, _, jerr = run_zerocc(["-flto", "-O2", "--run", ip_cfg, ip_main])
            check("lto_ipcp_and_const_global", erc == 0 and jrc == 0,
                  f"erc={erc} jrc={jrc} jerr={jerr!r}")
        else:
            check("lto_ipcp_and_const_global", False, f"compile failed: {err}")

        # 5c. lto_static_isolation (identical static symbol names across TUs)
        st_a = os.path.join(lto_dir, "st_a.c")
        st_b = os.path.join(lto_dir, "st_b.c")
        st_main = os.path.join(lto_dir, "st_main.c")
        st_exe = os.path.join(lto_dir, "st_exe")
        with open(st_a, "w") as f:
            f.write(
                "static int secret = 11;\n"
                "static int helper(void) { return secret + 1; }\n"
                "int get_a(void) { secret += 2; return helper(); }\n"
            )
        with open(st_b, "w") as f:
            f.write(
                "static int secret = 100;\n"
                "static int helper(void) { return secret + 5; }\n"
                "int get_b(void) { secret += 10; return helper(); }\n"
            )
        with open(st_main, "w") as f:
            f.write(
                "int get_a(void);\n"
                "int get_b(void);\n"
                "int main(void) { return (get_a() + get_b() == 129) ? 0 : 1; }\n"
            )
        rc, out, err = run_zerocc(["-flto", st_a, st_b, st_main, "-o", st_exe])
        if rc == 0:
            erc = run_exe(st_exe).returncode
            jrc, _, jerr = run_zerocc(["-flto", "--run", st_a, st_b, st_main])
            check("lto_static_isolation", erc == 0 and jrc == 0,
                  f"erc={erc} jrc={jrc} jerr={jerr!r}")
        else:
            check("lto_static_isolation", False, f"compile failed: {err}")
        # -S: local labels emitted for FP ==/!= and sanitizer traps must be
        # unique across functions (they used to restart per function, so a
        # second function reused .Lfp_eq_N and the assembler rejected it).
        lbl_c = os.path.join(tmp, "lbl_dup.c")
        lbl_s = os.path.join(tmp, "lbl_dup.s")
        with open(lbl_c, "w") as f:
            f.write(
                "int f1(double a, double b) { return a == b; }\n"
                "int f2(double a, double b) { return a == b; }\n"
                "int n1(float a, float b) { return a != b; }\n"
                "int n2(float a, float b) { return a != b; }\n"
                "int d1(int a, int b) { return a / b; }\n"
                "int d2(int a, int b) { return a / b; }\n"
            )
        ok_all = True
        for flags in ([], ["-fsanitize=undefined"]):
            rc, out, err = run_zerocc(flags + ["-S", lbl_c, "-o", lbl_s])
            if rc != 0 or not os.path.exists(lbl_s):
                ok_all = False
                break
            defs = [ln.strip() for ln in open(lbl_s)
                    if ln.startswith((".Lfp_", ".Lovf_")) and ln.rstrip().endswith(":")]
            if not defs or len(defs) != len(set(defs)):
                ok_all = False
                break
        check("asm_local_labels_unique", ok_all, "duplicate or missing .Lfp_/.Lovf_ labels")
        # -S: double -> integer must use the 64-bit fcvt.l.d on RV64 (the
        # machine-code emitter does); RV32 has only fcvt.w.d. The text emitter
        # once emitted fcvt.w.d for both, truncating (long)(double) to 32 bits.
        cv_c = os.path.join(tmp, "rv_cvt.c")
        cv_s = os.path.join(tmp, "rv_cvt.s")
        with open(cv_c, "w") as f:
            f.write("long f(double d) { return (long)d; }\n")
        cv_ok = True
        for tgt, want, bad in (("riscv64", "fcvt.l.d", "fcvt.w.d"),
                               ("riscv32", "fcvt.w.d", "fcvt.l.d")):
            rc, out, err = run_zerocc(["--target", tgt, "-S", cv_c, "-o", cv_s])
            txt = open(cv_s).read() if rc == 0 and os.path.exists(cv_s) else ""
            if want not in txt or bad in txt:
                cv_ok = False
        check("riscv_asm_fp_to_int_width", cv_ok, "wrong fcvt form in -S output")
        # -S -O2: SLP must not emit vector instructions for RISC-V without V.
        # qemu's default CPU has V, so running the program cannot catch this.
        nv_c = os.path.join(tmp, "rv_nov.c")
        with open(nv_c, "w") as f:
            f.write("struct S { double x, y; };\n"
                    "struct S tw(struct S s) { s.x += s.x; s.y += s.y; return s; }\n")
        nv_ok = True
        for tgt in ("riscv64", "riscv32"):
            rc, out, err = run_zerocc(["--target", tgt, "-O2", "-S", nv_c, "-o", cv_s])
            if rc != 0 or "vsetivli" in open(cv_s).read():
                nv_ok = False
        check("riscv_slp_needs_v", nv_ok, "vector instructions emitted without V")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    # -msve is a fixed-width fallback: one warning for AArch64 targets, silenced
    # by -Wno-sve-fallback, absent without -msve or on other targets.
    tmp = tempfile.mkdtemp(prefix="zc_sve_warn_")
    try:
        c_file = os.path.join(tmp, "t.c")
        open(c_file, "w").write("int main(void){return 0;}\n")
        o_file = os.path.join(tmp, "t.o")
        def sve_warns(flags):
            rc, _, err = run_zerocc(flags + ["-c", c_file, "-o", o_file])
            return rc == 0, "-Wsve-fallback" in err
        a = sve_warns(["--target", "aarch64", "-msve"])
        b = sve_warns(["--target", "aarch64", "-msve", "-Wno-sve-fallback"])
        c = sve_warns(["--target", "aarch64"])
        d = sve_warns(["-msve"])
        check("sve_fallback_warning",
              a == (True, True) and b == (True, False) and c == (True, False) and d == (True, False),
              f"warn matrix {a} {b} {c} {d}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    # The positive loops must actually lower inline at -O2/-O3. The other
    # targets and the dynamic/scatter/overlap cases must remain scalar.
    with tempfile.TemporaryDirectory(prefix="zc_loop_idiom_") as tmp:
        source = Path(ROOT) / "test" / "isa_qemu" / "62_loop_idiom_proof.c"
        assembly = os.path.join(tmp, "loops.s")
        ok = True
        for target in ("x86-64", "aarch64", "aarch32", "riscv64", "riscv32"):
            for level in ("-O2", "-O3"):
                rc, _, _ = run_zerocc(["--target", target, level, "-S", str(source), "-o", assembly])
                if rc != 0:
                    ok = False
                    break
                with open(assembly) as f:
                    text = f.read()
                expected = 1 if target == "x86-64" else 0
                ok &= text.count("rep stosb") == expected and text.count("rep movsb") == expected
                if target == "aarch64":
                    ok &= text.count("st1\t{v31.16b}") == 2 and text.count("ld1\t{v31.16b}") == 1
                ok &= all(name not in text for name in ("memcpy", "memset"))
        # Sprint 613: the idiom should take priority without turning off
        # unrelated single-load loops (including fixed and runtime copies).
        detail = "missing inline loop idiom or unexpected helper call"
        controls = {
            "f_copy": r"\bmov(?:ups|dqu)\b", "f_rt_copy": r"\bmov(?:ups|dqu)\b",
            "f_scale": r"\bmulps\b", "f_add_const": r"\baddps\b",
            "f_rt_scale": r"\bmulps\b", "d_scale": r"\bmulpd\b",
            "i_scale": r"\b(?:pmulld|pmuludq|pslld|paddd)\b", "i_rt_add": r"\bpaddd\b",
        }
        if ok:
            bounds = Path(tmp) / "byte_copy_bounds.c"
            bounds.write_text(
                "static unsigned char a[256], b[256];\n"
                "void small(void) { for (int i = 0; i < 96; i++) b[i] = a[i]; }\n"
                "void dynamic(int n) { for (int i = 0; i < n; i++) b[i] = a[i]; }\n"
                "void shifted(void) { for (int i = 16; i < 256; i++) b[i] = a[i]; }\n"
                "void nested(int n) { for (int k = 0; k < n; k++) { "
                "for (int i = 0; i < 256; i++) b[i] = a[i]; a[k & 255]++; } }\n"
            )
            byte_controls = dict.fromkeys(("small", "dynamic", "shifted", "nested"), controls["f_copy"])
            single_load = Path(ROOT) / "test" / "isa_qemu" / "77_vec_single_load.c"
            for source, functions in ((single_load, controls), (bounds, byte_controls)):
                for level in ("-O2", "-O3"):
                    rc, _, err = run_zerocc(["--target", "x86-64", level, "-S", str(source), "-o", assembly])
                    if rc != 0:
                        ok, detail = False, f"{source.name} compilation failed at {level}: {err}"
                        break
                    text = Path(assembly).read_text()
                    for name, opcode in functions.items():
                        body = re.search(rf"^{name}:\n(.*?)(?=^[A-Za-z_]\w*:|\Z)", text, re.M | re.S)
                        if not body or not re.search(opcode, body[1]):
                            ok, detail = False, f"{name} lost its vector shape at {level}"
                            break
                    if not ok:
                        break
                if not ok:
                    break
        check("loop_idiom_inline_shape", ok, detail)

    # AArch64 keeps incomplete chunks, both overlap directions and runtime
    # counts on the ordinary path. Only aligned-size (not aligned-address)
    # proved loops are allowed to carry the dedicated byte-lane sequence.
    with tempfile.TemporaryDirectory(prefix="zc_a64_idiom_") as tmp:
        idiom_source = Path(ROOT) / "test" / "isa_qemu" / "116_a64_byte_idiom.c"
        asm = Path(tmp) / "loops.s"
        for level in range(4):
            rc, _, err = run_zerocc(["--target", "aarch64", f"-O{level}", "-S", str(idiom_source), "-o", str(asm)])
            text = asm.read_text() if rc == 0 else ""
            want = {"exact_fill": (0, 1), "exact_copy": (1, 1)} if level >= 2 else {}
            ok = rc == 0
            for fn in ("exact_fill", "exact_copy", "tail_copy", "fixed_forward_overlap",
                       "fixed_reverse_overlap", "variable_copy"):
                body = re.search(rf"^{fn}:\n(.*?)(?=^[A-Za-z_]\w*:|\Z)", text, re.M | re.S)
                ok &= bool(body) and (body[1].count("ld1\t{v31.16b}"),
                                      body[1].count("st1\t{v31.16b}")) == want.get(fn, (0, 0))
            check(f"aarch64_loop_idiom_shape_O{level}", ok, err or "unexpected byte-lane shape")

    # RV64's widened loop uses ordinary integer accesses, not RVV. Stack
    # save/restore also uses ld/sd, so check only zero-offset data operands.
    with tempfile.TemporaryDirectory(prefix="zc_rv64_idiom_") as tmp:
        source = Path(ROOT) / "test" / "isa_qemu" / "122_rv64_byte_idiom.c"
        asm = Path(tmp) / "loops.s"
        for level in range(4):
            rc, _, err = run_zerocc(["--target", "riscv64", f"-O{level}", "-S", str(source), "-o", str(asm)])
            text = asm.read_text() if rc == 0 else ""
            want = {"aligned_fill": (0, 1), "aligned_copy": (1, 1)} if level >= 2 else {}
            ok = rc == 0
            for fn in ("aligned_fill", "aligned_copy", "partial_copy", "forward_overlap",
                       "reverse_overlap", "variable_copy", "unproven_alignment"):
                body = re.search(rf"^{fn}:\n(.*?)(?=^[A-Za-z_]\w*:|\Z)", text, re.M | re.S)
                if not body:
                    ok = False
                    continue
                mem = r"\s+\w+,\s*0\((?!sp\)|s0\)|fp\))\w+\)"
                counts = tuple(len(re.findall(rf"^\s*{op}" + mem, body[1], re.M)) for op in ("ld", "sd"))
                ok &= counts == want.get(fn, (0, 0))
                if fn in want:
                    ok &= bool(re.search(r"^\s*addi\s+\w+,\s*\w+,\s*8\s*$", body[1], re.M))
                    ok &= not re.search(r"^\s+v(?:set|le|se)", body[1], re.M)
            check(f"rv64_loop_idiom_shape_O{level}", ok, err or "unexpected RV64 byte-loop shape")

    # Exercise the same proven idioms through native execution, not just -S.
    source = Path(ROOT) / "test" / "isa_qemu" / "62_loop_idiom_proof.c"
    expected = "4103 | 23 59 23 23\n0 0 1000 | 7 505 | 5 31 7 7 47 8 33\n"
    for level in ("-O2", "-O3"):
        rc, out, err = run_zerocc([level, str(source), "--run"])
        check(f"loop_idiom_jit_{level[1:]}", rc == 0 and out == expected,
              f"rc={rc} out={out!r} err={err!r}")

    # Sprint 775: the late pair branch is visible in IR only at optimized
    # levels and on the two admitted targets. This check needs no cross GCC.
    with tempfile.TemporaryDirectory(prefix="zc_pair_fuse_") as tmp:
        pair_source = Path(ROOT) / "test" / "isa_qemu" / "123_ilp32_i64_cmp_branch.c"
        assembly = Path(tmp) / "pair.s"
        for target in ("aarch32", "riscv32"):
            opt_ok = True
            for level in (0, 2):
                rc, _, ir = run_zerocc(["--target", target, f"-O{level}", "-dump-ir", "-S",
                                         str(pair_source), "-o", str(assembly)])
                marked = bool(re.search(r"(?m)^\s*\d+: JCOND [^\n]*\[w=8\]", ir))
                opt_ok &= rc == 0 and marked == (level == 2)
            check(f"{target}_pair_branch_shape", opt_ok, "unexpected late CMP64 branch shape")

    # Sprint 525: unsigned relational compares fuse to a direct branch on
    # every target - no setb/cset/sltu materialization for the selu shape.
    with tempfile.TemporaryDirectory(prefix="zc_ufuse_") as tmp:
        source = os.path.join(tmp, "ufuse.c")
        open(source, "w").write(
            "__attribute__((noinline)) int f(unsigned a, unsigned b) {\n"
            "    if (a < b) return 1;\n"
            "    if (a <= b) return 2;\n"
            "    if (a > b) return 3;\n"
            "    return 4;\n"
            "}\n")
        assembly = os.path.join(tmp, "ufuse.s")
        # (fused branch mnemonic present, materialization absent)
        shapes = {
            "x86-64": (("jae", "ja", "jbe"), ("setb", "setbe", "seta")),
            "aarch64": (("b.hs", "b.hi", "b.ls"), ("cset",)),
            "aarch32": (("bcs", "bhi", "bls"), ("movcc", "movls", "movhi")),
            "riscv64": (("bleu", "bgeu", "bgtu"), ("sltu",)),
            "riscv32": (("bleu", "bgeu", "bgtu"), ("sltu",)),
        }
        ok = True
        for target, (want, banned) in shapes.items():
            rc, _, _ = run_zerocc(["--target", target, "-O2", "-S", source, "-o", assembly])
            if rc != 0:
                ok = False
                break
            with open(assembly) as fh:
                text = fh.read()
            ok &= all(w in text for w in want)
            ok &= all(b not in text for b in banned)
        check("unsigned_fuse_shape", ok, "unsigned compare not fused to direct branch")

        # Sprint 538 (S-D part 2): single-use constants fold into
        # immediate forms on every target - no movz/li/movw
        # materialization for in-range constants at -O2.
        imm_source = os.path.join(tmp, "immfold.c")
        open(imm_source, "w").write(
            "__attribute__((noinline)) long f(long x) {\n"
            "    long a = x + 100;\n"
            "    long b = a & 255;\n"
            "    long c = b << 3;\n"
            "    long d = c - 7;\n"
            "    if (d < 1000) d += 1;\n"
            "    return d;\n"
            "}\n")
        shapes = {
            "x86-64": (("addq\t$100", "andq\t$255", "cmpq\t$1000"), ()),
            "aarch64": (("#100", "#255", "#1000"), ("movz",)),
            "aarch32": (("#100", "#255", "#1000"), ("movw", "movt")),
            "riscv64": (("addi", ", 100", "andi", ", 255"), ()),
            "riscv32": (("addi", ", 100", "andi", ", 255"), ()),
        }
        ok = True
        for target, (want, banned) in shapes.items():
            rc, _, _ = run_zerocc(["--target", target, "-O2", "-S", imm_source, "-o", assembly])
            if rc != 0:
                ok = False
                break
            with open(assembly) as fh:
                text = fh.read()
            ok &= all(w in text for w in want)
            ok &= all(b not in text for b in banned)
        check("imm_fold_shape", ok, "single-use constant not folded to immediate form")

        # Sprint 563 (S-F): a narrow load already zero-extends, so the
        # unsigned return needs no extend instruction on any target,
        # while the signed return keeps exactly one sign-extension.
        ext_source = os.path.join(tmp, "extend.c")
        open(ext_source, "w").write(
            "static unsigned char uc = 200;\n"
            "static signed char sc = -5;\n"
            "__attribute__((noinline)) unsigned int f_uc(void) { return uc; }\n"
            "__attribute__((noinline)) int f_sc(void) { return sc; }\n")
        shapes = {
            "x86-64": ("movsbq", ("movsbl", "movzbl", "uxtb")),
            "aarch64": ("sxtb", ("uxtb",)),
            "aarch32": ("sxtb", ("uxtb",)),
            "riscv64": ("srai", ("andi",)),
            "riscv32": ("srai", ("andi",)),
        }
        ok = True
        for target, (sign_ext, banned) in shapes.items():
            rc, _, _ = run_zerocc(["--target", target, "-O2", "-S", ext_source, "-o", assembly])
            if rc != 0:
                ok = False
                break
            with open(assembly) as fh:
                text = fh.read()
            ok &= text.count(sign_ext) == 1
            ok &= all(b not in text for b in banned)
        check("extend_elide_shape", ok, "redundant zero-extension not elided or sign-extension lost")

        # Sprint 528: -O0 keeps the faithful shape - the compare
        # materializes through setb and no fused branch appears.
        rc, _, _ = run_zerocc(["--target", "x86-64", "-O0", "-S", source, "-o", assembly])
        ok = rc == 0
        if ok:
            with open(assembly) as fh:
                text = fh.read()
            ok = "setb" in text and all(w not in text for w in ("jae", "ja\t", "jbe"))
        check("o0_no_fuse_shape", ok, "-O0 fused a compare/branch pair")

        # Sprint 636 (M1 slice 4): textual IR backend entry.  fib
        # exercises recursion, rodata, a global load, and an extern
        # call; mixed exercises stack arguments in both streams, an
        # f32 parameter/argument, private symbols, and FMOV_IMM.
        for name, want in (("zir-fib", "fib(20) = 6765"), ("zir-mixed", None)):
            fixture = src(name[4:] + ".zir")
            for opt in ("-O0", "-O2"):
                exe = os.path.join(tmp, name + opt)
                rc, out, err = run_zerocc([opt, fixture, "-o", exe])
                ok = rc == 0
                detail = f"link rc={rc} err={err!r}"
                if ok:
                    r = run_exe(exe)
                    ok = r.returncode == 0 and (want is None or want in r.stdout)
                    detail = f"run rc={r.returncode} out={r.stdout!r}"
                check(name + opt, ok, detail)
        obj = os.path.join(tmp, "fib_zir.o")
        rc, out, err = run_zerocc(["-c", src("fib.zir"), "-o", obj])
        ok = rc == 0 and os.path.exists(obj)
        if ok and shutil.which("nm"):
            nm = subprocess.run(["nm", obj], capture_output=True, text=True)
            ok = " T fib" in nm.stdout and " R msg" in nm.stdout \
                and " D counter" in nm.stdout and " U puts" in nm.stdout
        check("zir-object-symbols", ok, f"rc={rc} err={err!r}")
        asm = os.path.join(tmp, "fib_zir.s")
        rc, out, err = run_zerocc(["-S", src("fib.zir"), "-o", asm])
        ok = rc == 0 and os.path.exists(asm)
        if ok:
            with open(asm) as fh:
                text = fh.read()
            ok = "fib:" in text and "main:" in text
        check("zir-asm", ok, f"rc={rc} err={err!r}")
        # Sprint 702: single-input host .zir JIT runs; multi-input,
        # LTO and cross-target JIT stay refused.
        for opt in ("-O0", "-O2"):
            rc, out, err = run_zerocc([opt, "--run", src("fib.zir")])
            check("zir-jit-fib" + opt, rc == 0 and "fib(20) = 6765" in out,
                  f"rc={rc} out={out!r} err={err!r}")
            rc, out, err = run_zerocc([opt, "--run", src("mixed.zir")])
            check("zir-jit-mixed" + opt, rc == 0, f"rc={rc} err={err!r}")
            # Sprint 707: param !noalias groups seed alias tagging.
            rc, out, err = run_zerocc([opt, "--run", src("noalias.zir")])
            check("zir-noalias" + opt, rc == 0, f"rc={rc} err={err!r}")
        for name, args in (
                ("zir-jit-multi-rejected",
                 ["--run", src("fib.zir"), src("mixed.zir")]),
                ("zir-jit-lto-rejected", ["-flto", "--run", src("fib.zir")]),
                ("zir-jit-cross-rejected",
                 ["--target", "aarch64", "--run", src("fib.zir")]),
                ("zir-preprocess-rejected", ["-E", src("fib.zir")]),
                ("zir-lto-rejected", ["-flto", src("fib.zir"), "-o",
                                      os.path.join(tmp, "zir_lto")]),
                ("zir-32bit-rejected", ["--target", "aarch32", "-c",
                                        src("fib.zir"), "-o",
                                        os.path.join(tmp, "zir32.o")])):
            rc, out, err = run_zerocc(args)
            check(name, rc != 0 and "zir" in err.lower(),
                  f"rc={rc} err={err!r}")
        # Sprint 639: --emit-zir canonicalizes producer text and the
        # canonical form is a fixed point; C input is rejected.
        canon = os.path.join(tmp, "fib_canon.zir")
        canon2 = os.path.join(tmp, "fib_canon2.zir")
        rc, out, err = run_zerocc(["--emit-zir", src("fib.zir"), "-o", canon])
        ok = rc == 0 and os.path.exists(canon)
        if ok:
            rc, out, err = run_zerocc(["--emit-zir", canon, "-o", canon2])
            ok = rc == 0 and open(canon, "rb").read() == open(canon2, "rb").read()
        check("zir-emit-canonical-roundtrip", ok, f"rc={rc} err={err!r}")
        rc, out, err = run_zerocc(["--emit-zir", src("hello_main.c")])
        check("zir-emit-c-rejected", rc != 0 and "zir" in err.lower(),
              f"rc={rc} err={err!r}")
        # Sprint 641: version-compat fixture (zir 1.0 as first shipped,
        # narrow-parameter canonicalization) compiles and runs.
        compat_exe = os.path.join(tmp, "compat_v1")
        rc, out, err = run_zerocc(["-O2", src("compat_v1.zir"),
                                   "-o", compat_exe])
        ok = rc == 0 and os.path.exists(compat_exe)
        if ok:
            r = run_exe(compat_exe)
            ok = r.returncode == 0
        check("zir-compat-v1", ok, f"rc={rc} err={err!r}")
        bad = os.path.join(tmp, "bad.zir")
        open(bad, "w").write("zir 1.0\nfunc @main() -> i32 {\nentry:\n"
                             "  %x = BOGUS 1\n  RET %x\n}\n")
        rc, out, err = run_zerocc(["-c", bad, "-o", os.path.join(tmp, "bad.o")])
        check("zir-invalid-diagnostic", rc != 0 and "BOGUS" in err,
              f"rc={rc} err={err!r}")

    # Sprint 743: the narrow pointer-register tie is not a C assignment rule.
    with tempfile.TemporaryDirectory(prefix="zerocc-asm-tie-") as tmp:
        case = Path(tmp) / "bad.c"
        for name, source, message in (
            ("ordinary-const-discard", "void f(const int *p) { int *q; q = p; }",
             "incompatible types in assignment"),
            ("untied-asm-const-discard",
             'void f(const int *p) { int *q; __asm__("" : "=r" (q) : "r" (p)); }',
             "incompatible types in assignment"),
            ("tied-asm-const-output",
             'void f(const int *p) { int *const q = 0; __asm__("" : "=r" (q) : "0" (p)); }',
             "cannot assign to const-qualified variable"),
            ("tied-asm-different-pointees",
             'void f(const int *p) { short *q; __asm__("" : "=r" (q) : "0" (p)); }',
             "incompatible types in assignment"),
        ):
            case.write_text(source + "\n")
            rc, _, err = run_zerocc(["-fsyntax-only", str(case)])
            check(name, rc == 1 and message in err, f"rc={rc} err={err!r}")

    # Sprint 798: symbolic asm names are resolved before emitter selection.
    with tempfile.TemporaryDirectory(prefix="zerocc-asm-names-") as tmp:
        case = Path(tmp) / "bad.c"
        for name, source, message in (
            ("asm-name-unknown", 'void f(int a) { __asm__("nop # %[missing]" : : "r"(a)); }',
             "unknown asm operand name 'missing'"),
            ("asm-name-duplicate", 'void f(int a) { int b; __asm__("" : [x] "=r"(b) : [x] "r"(a)); }',
             "duplicate asm operand name 'x'"),
            ("asm-name-missing-bracket", 'void f(int a) { __asm__("nop # %[x" : : [x] "r"(a)); }',
             "unclosed named asm operand reference"),
            ("asm-name-private-reference", 'void f(int a) { __asm__("nop # %[10]" : : "r"(a)); }',
             "unknown asm operand name '10'"),
        ):
            case.write_text(source + "\n")
            rc, _, err = run_zerocc(["-S", str(case), "-o", str(case.with_suffix(".s"))])
            check(name, rc == 1 and message in err, f"rc={rc} err={err!r}")
        case.write_text('void f(int a) { int x, y; __asm__("nop # %[last]" : "=r"(x), "=r"(y)'
                        ' : "m"(a), "m"(a), "m"(a), "m"(a), "m"(a), "m"(a), "m"(a), [last] "m"(a)); }\n')
        rc, _, err = run_zerocc(["-S", str(case), "-o", str(case.with_suffix(".s"))])
        check("asm-name-slot-9", rc == 0, f"rc={rc} err={err!r}")
        case.write_text('int f(int a) { int x, y, z; __asm__("nop # %k[m]q" : "=r"(x), "=r"(y), "=r"(z)'
                        ' : "0"(a), "1"(2), "2"(3), "m"(a), "m"(a), "m"(a), "m"(a), [m] "r"(a));'
                        ' return x + y; }\n')
        rc, _, err = run_zerocc(["-S", str(case), "-o", str(case.with_suffix(".s"))])
        text = case.with_suffix(".s").read_text() if rc == 0 else ""
        check("asm-name-slot-10-delimited", rc == 0 and re.search(r"nop # %(?:e[a-z]{2}|r\d+d)q\b", text),
              f"rc={rc} err={err!r}")

    # Oversized requests must fail without touching a live allocation.
    # Select the full allocator explicitly, then keep bundled musl as a control.
    with tempfile.TemporaryDirectory(prefix="zerocc-alloc-size-") as tmp:
        source = src("freestanding_alloc_size.c")
        for mode, flag in (("full", "--zerocc-link"), ("musl", "--bundled-sysroot")):
            exe = os.path.join(tmp, mode)
            for opt in ("-O0", "-O2"):
                rc, out, err = run_zerocc([flag, "-v", opt, source, "-o", exe])
                provider = "Linking zero_rt:" if mode == "full" else "Linking bundled sysroot:"
                result = run_exe(exe).returncode if rc == 0 else None
                check(f"allocator-size-{mode}{opt}", rc == 0 and provider in out and result == 0,
                      f"compile={rc} return={result} stdout={out!r} err={err!r}")

    # Sprint 890: the constructor TU has no main and its static startup
    # functions are otherwise unused. Exercise lifetime, linking and GC.
    with tempfile.TemporaryDirectory(prefix="zerocc-startup-") as tmp:
        inputs = [src("constructor_provider.c"), src("constructor_main.c")]
        rc, _, err = run_zerocc(["--run", "-O2", *inputs])
        check("constructor-multi-jit", rc == 0, f"rc={rc} err={err!r}")
        for mode, flags in (("sys", []), ("own", ["--zerocc-link"]),
                            ("gc", ["--zerocc-link", "-ffunction-sections", "-Wl,--gc-sections"]),
                            ("lto", ["--zerocc-link", "-flto"])):
            exe = os.path.join(tmp, mode)
            rc, _, err = run_zerocc(["-O2", *flags, *inputs, "-o", exe])
            result = run_exe(exe).returncode if rc == 0 else None
            check(f"constructor-multi-{mode}", rc == 0 and result == 0,
                  f"compile={rc} return={result} err={err!r}")

    # Sprint 892: glibc requests the private typedef, then the source may
    # explicitly include stdarg.h. Exercise both orders and the musl control.
    try:
        host_glibc = os.confstr("CS_GNU_LIBC_VERSION")
    except (AttributeError, OSError, ValueError):
        host_glibc = None
    source = src("wchar_header.c")
    with tempfile.TemporaryDirectory(prefix="zerocc-wchar-") as tmp:
        for order, flags in (("wchar-first", []), ("stdarg-first", ["-DSTDARG_FIRST"])):
            if host_glibc:
                rc, _, err = run_zerocc(["--run", "-O2", *flags, source])
                check(f"wchar-glibc-{order}", rc == 0, f"rc={rc} err={err!r}")
            exe = os.path.join(tmp, order)
            rc, _, err = run_zerocc(["--bundled-sysroot", "-O2", *flags, source, "-o", exe])
            result = run_exe(exe).returncode if rc == 0 else None
            check(f"wchar-bundled-{order}", rc == 0 and result == 0,
                  f"compile={rc} return={result} err={err!r}")

    # Sprint 979: a cold tree (compiler binary without its zero_rt
    # archive) must name the missing archive when a link needs a
    # compiler-support helper, on both the system and own linkers,
    # instead of only reporting undefined zc_* references.
    with tempfile.TemporaryDirectory(prefix="zerocc-cold-rt-") as tmp:
        cold_bin = Path(tmp) / "bin"
        cold_bin.mkdir()
        cold_zc = cold_bin / "zerocc"
        shutil.copyfile(BIN, cold_zc)
        cold_zc.chmod(0o755)
        cold_src = Path(tmp) / "bf_shift.c"
        cold_src.write_text(
            "struct S { __int128 a:70; };\n"
            "int main(int argc, char **argv) { (void)argv; struct S s;"
            " s.a = argc; s.a <<= 2; return (int)s.a != 4; }\n")
        for mode, flags in (("sys", []), ("own", ["--zerocc-link"])):
            exe = os.path.join(tmp, f"cold-{mode}")
            env = {k: v for k, v in os.environ.items()
                   if not k.startswith("ZERO_RT")}
            p = subprocess.run([str(cold_zc), "-O2", *flags, str(cold_src),
                                "-o", exe], capture_output=True, text=True,
                               timeout=60, env=env)
            check(f"cold-zero-rt-diagnostic-{mode}",
                  p.returncode != 0 and
                  "zero_rt archive not found" in p.stderr and
                  "zero_rt.a" in p.stderr,
                  f"rc={p.returncode} err={p.stderr!r}")

    # Sprint 1505 (Joint 6.1): ELF symbol binding & visibility parity across
    # C attributes, ZIR declarations, raw -c ELF, and -S text asm.
    readelf = shutil.which("readelf")
    host_cc = shutil.which("gcc") or shutil.which("cc")
    if readelf and host_cc:
        def sym_bind_vis(obj_path):
            out = subprocess.check_output([readelf, "-Ws", str(obj_path)], text=True)
            info = {}
            for line in out.splitlines():
                parts = line.split()
                if len(parts) >= 8 and parts[0].endswith(":"):
                    info[parts[7]] = (parts[4], parts[5])
            return info

        with tempfile.TemporaryDirectory(prefix="zerocc-symvis-") as tmp:
            c_src = Path(tmp) / "vis.c"
            c_src.write_text(
                "__attribute__((visibility(\"hidden\"))) int fn_hid(void) { return 1; }\n"
                "__attribute__((visibility(\"protected\"))) int fn_prot(void) { return 2; }\n"
                "__attribute__((weak, visibility(\"hidden\"))) int fn_wh(void) { return 3; }\n"
                "int fn_proto_hid(void) __attribute__((visibility(\"hidden\")));\n"
                "int fn_proto_hid(void) { return 4; }\n"
                "__attribute__((visibility(\"hidden\"))) int g_hid = 10;\n"
                "__attribute__((weak, visibility(\"protected\"))) int g_wp = 20;\n"
                "static int g_loc = 5;\n"
                "int use_loc(void) { return g_loc; }\n")
            obj_raw = Path(tmp) / "vis_raw.o"
            asm_s = Path(tmp) / "vis.s"
            obj_txt = Path(tmp) / "vis_txt.o"
            rc1, _, e1 = run_zerocc(["-O2", "-c", str(c_src), "-o", str(obj_raw)])
            rc2, _, e2 = run_zerocc(["-O2", "-S", str(c_src), "-o", str(asm_s)])
            rc3 = subprocess.run([host_cc, "-c", str(asm_s), "-o", str(obj_txt)],
                                 capture_output=True, text=True).returncode if rc2 == 0 else 1
            want_c = {
                "fn_hid": ("GLOBAL", "HIDDEN"),
                "fn_prot": ("GLOBAL", "PROTECTED"),
                "fn_wh": ("WEAK", "HIDDEN"),
                "fn_proto_hid": ("GLOBAL", "HIDDEN"),
                "g_hid": ("GLOBAL", "HIDDEN"),
                "g_wp": ("WEAK", "PROTECTED"),
                "g_loc": ("LOCAL", "DEFAULT"),
            }
            for tag, rc_ok, objp, errmsg in (
                ("c-raw", rc1 == 0, obj_raw, e1),
                ("c-asm", rc2 == 0 and rc3 == 0, obj_txt, e2),
            ):
                if rc_ok:
                    got = sym_bind_vis(objp)
                    mism = {k: (got.get(k), v) for k, v in want_c.items() if got.get(k) != v}
                    check(f"sym-bind-vis-{tag}", not mism, f"mism={mism}")
                else:
                    check(f"sym-bind-vis-{tag}", False, f"compile failed: {errmsg!r}")

            bad_src = Path(tmp) / "bad_vis.c"
            bad_src.write_text("__attribute__((visibility(\"bogus\"))) int bad(void) { return 0; }\n")
            rc_b, _, err_b = run_zerocc(["-c", str(bad_src), "-o", str(Path(tmp) / "bad.o")])
            check("sym-vis-unknown-diagnosed", rc_b != 0 and "unknown visibility" in err_b,
                  f"rc={rc_b} err={err_b!r}")

            z_src = Path(tmp) / "vis.zir"
            z_src.write_text(
                "zir 1.0\n"
                "weak protected extern @ext_wp : fn() -> i64\n"
                "hidden global @zg_hid : i64 = 7\n"
                "weak hidden global @zg_wh : i64 = 8\n"
                "hidden func @zf_hid() -> i64 {\n"
                "  %t16 = MOV_IMM 1\n"
                "  RET %t16\n"
                "}\n"
                "weak protected func @zf_wp() -> i64 {\n"
                "  %t16 = CALL @ext_wp()\n"
                "  RET %t16\n"
                "}\n")
            z_raw = Path(tmp) / "z_raw.o"
            z_asm = Path(tmp) / "z.s"
            z_txt = Path(tmp) / "z_txt.o"
            z_emit = Path(tmp) / "z_canon.zir"
            zr1, _, ze1 = run_zerocc(["-c", str(z_src), "-o", str(z_raw)])
            zr2, _, ze2 = run_zerocc(["-S", str(z_src), "-o", str(z_asm)])
            zr3 = subprocess.run([host_cc, "-c", str(z_asm), "-o", str(z_txt)],
                                 capture_output=True, text=True).returncode if zr2 == 0 else 1
            zr4, _, ze4 = run_zerocc(["--emit-zir", str(z_src), "-o", str(z_emit)])
            check("zir-bind-vis-emit-roundtrip",
                  zr4 == 0 and "weak protected extern @ext_wp" in z_emit.read_text() and
                  "weak hidden global @zg_wh" in z_emit.read_text(),
                  f"rc={zr4} err={ze4!r}")
            want_z = {
                "zg_hid": ("GLOBAL", "HIDDEN"),
                "zg_wh": ("WEAK", "HIDDEN"),
                "zf_hid": ("GLOBAL", "HIDDEN"),
                "zf_wp": ("WEAK", "PROTECTED"),
            }
            for tag, rc_ok, objp, errmsg in (
                ("zir-raw", zr1 == 0, z_raw, ze1),
                ("zir-asm", zr2 == 0 and zr3 == 0, z_txt, ze2),
            ):
                if rc_ok:
                    got = sym_bind_vis(objp)
                    mism = {k: (got.get(k), v) for k, v in want_z.items() if got.get(k) != v}
                    check(f"sym-bind-vis-{tag}", not mism, f"mism={mism}")
                else:
                    check(f"sym-bind-vis-{tag}", False, f"compile failed: {errmsg!r}")

    failed = [n for n, ok in RESULTS if not ok]
    print(f"\n{len(RESULTS) - len(failed)}/{len(RESULTS)} driver tests passed")
    if failed:
        print("failed: " + ", ".join(failed))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
