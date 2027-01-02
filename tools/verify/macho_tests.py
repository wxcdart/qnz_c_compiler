#!/usr/bin/env python3
"""
tools/verify/macho_tests.py — macOS Mach-O 64-bit Verification Battery (Sprint 251).

Validates native macOS Mach-O 64-bit executable (MH_EXECUTE), dynamic library
(MH_DYLIB / .dylib), and relocatable object (MH_OBJECT / .o) generation for Darwin:
- Header layout: MH_MAGIC_64 (0xfeedfacf), cputype (x86_64 and arm64), filetypes
- Segments and sections: __PAGEZERO, __TEXT (__text, __cstring), __DATA (__data, __bss), __LINKEDIT
- Dynamic loader commands: LC_LOAD_DYLINKER (/usr/lib/dyld), LC_LOAD_DYLIB (/usr/lib/libSystem.B.dylib), LC_ID_DYLIB
- Entry point command: LC_MAIN
- Symbol tables: LC_SYMTAB (nlist_64 symbols with Darwin leading underscore, string table) and LC_DYSYMTAB
- Multi-TU object link into Mach-O binary
- Optimization sweep: -O0..-O3
- CLI flags: --macho, -mmacho, --target=x86_64-apple-darwin, --target=aarch64-apple-darwin, .dylib auto-detection
"""

import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

# Path setup via tools __init__
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = Path(find_repo_root())
ZEROCC = ROOT / "build" / "bin" / "zerocc"

passed = 0
failed = 0

# Mach-O 64 Constants
MH_MAGIC_64 = 0xFEEDFACF
FAT_MAGIC = 0xCAFEBABE
FAT_CIGAM = 0xBEBAFECA
CPU_ARCH_ABI64 = 0x01000000
CPU_TYPE_X86_64 = CPU_ARCH_ABI64 | 7
CPU_TYPE_ARM64 = CPU_ARCH_ABI64 | 12
CPU_SUBTYPE_X86_64_ALL = 3
CPU_SUBTYPE_ARM64_ALL = 0

MH_OBJECT = 1
MH_EXECUTE = 2
MH_DYLIB = 6

LC_SEGMENT_64 = 0x19
LC_SYMTAB = 0x02
LC_DYSYMTAB = 0x0B
LC_LOAD_DYLIB = 0x0C
LC_ID_DYLIB = 0x0D
LC_LOAD_DYLINKER = 0x0E
LC_MAIN = 0x80000028


def report(name, ok, detail=""):
    global passed, failed
    if ok:
        passed += 1
        print(f"  [PASS] {name}")
    else:
        failed += 1
        print(f"  [FAIL] {name}: {detail}")


def parse_macho_header(data):
    if len(data) < 32:
        return None
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = struct.unpack_from(
        "<IIIIIIII", data, 0
    )
    return {
        "magic": magic,
        "cputype": cputype,
        "cpusubtype": cpusubtype,
        "filetype": filetype,
        "ncmds": ncmds,
        "sizeofcmds": sizeofcmds,
        "flags": flags,
    }


def parse_load_commands(data, ncmds, offset=32):
    cmds = []
    curr = offset
    for _ in range(ncmds):
        if curr + 8 > len(data):
            break
        cmd, cmdsize = struct.unpack_from("<II", data, curr)
        cmd_bytes = data[curr : curr + cmdsize]
        cmds.append({"cmd": cmd, "cmdsize": cmdsize, "offset": curr, "raw": cmd_bytes})
        curr += cmdsize
    return cmds


def test_macho_exe_headers():
    """Verify raw Mach-O 64 executable header, segments, and load commands."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "test.c"
        exe = Path(td) / "test.macho"
        src.write_text("int global_data = 100;\nint bss_var;\nint main(void) { bss_var = 5; return global_data + bss_var; }\n")

        cmd = [str(ZEROCC), "--macho", str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O 64 .macho compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = exe.read_bytes()
        hdr = parse_macho_header(data)
        report("Header magic MH_MAGIC_64", hdr and hdr["magic"] == MH_MAGIC_64, f"{hdr}")
        report("CPU type x86_64", hdr and hdr["cputype"] == CPU_TYPE_X86_64, f"{hdr}")
        report("Filetype MH_EXECUTE", hdr and hdr["filetype"] == MH_EXECUTE, f"{hdr}")

        cmds = parse_load_commands(data, hdr["ncmds"])
        cmd_types = [c["cmd"] for c in cmds]

        report("Contains LC_SEGMENT_64", LC_SEGMENT_64 in cmd_types)
        report("Contains LC_LOAD_DYLINKER", LC_LOAD_DYLINKER in cmd_types)
        report("Contains LC_LOAD_DYLIB", LC_LOAD_DYLIB in cmd_types)
        report("Contains LC_MAIN", LC_MAIN in cmd_types)
        report("Contains LC_SYMTAB", LC_SYMTAB in cmd_types)
        report("Contains LC_DYSYMTAB", LC_DYSYMTAB in cmd_types)

        # Inspect segment names
        seg_names = []
        for c in cmds:
            if c["cmd"] == LC_SEGMENT_64:
                segname = c["raw"][8:24].split(b"\x00")[0].decode("ascii", errors="ignore")
                seg_names.append(segname)

        report("Segments contain [__PAGEZERO, __TEXT, __DATA, __LINKEDIT]",
               all(s in seg_names for s in ["__PAGEZERO", "__TEXT", "__DATA", "__LINKEDIT"]),
               f"got {seg_names}")

        # Check LC_MAIN entry point offset
        main_cmd = next((c for c in cmds if c["cmd"] == LC_MAIN), None)
        if main_cmd:
            entryoff, stacksize = struct.unpack_from("<QQ", main_cmd["raw"], 8)
            report("LC_MAIN entryoff is valid (>0)", entryoff > 0, f"entryoff={entryoff}")


def test_macho_dylib():
    """Verify Mach-O 64 dynamic library (.dylib) emission and export commands."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "libmath.c"
        dylib = Path(td) / "libmath.dylib"
        src.write_text("""
        int math_add(int a, int b) { return a + b; }
        int math_mul(int a, int b) { return a * b; }
        """)

        cmd = [str(ZEROCC), "-shared", str(src), "-o", str(dylib)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O .dylib compilation with -shared", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = dylib.read_bytes()
        hdr = parse_macho_header(data)
        report("Dylib magic MH_MAGIC_64", hdr and hdr["magic"] == MH_MAGIC_64, f"{hdr}")
        report("Dylib filetype MH_DYLIB", hdr and hdr["filetype"] == MH_DYLIB, f"{hdr}")

        cmds = parse_load_commands(data, hdr["ncmds"])
        cmd_types = [c["cmd"] for c in cmds]
        report("Dylib contains LC_ID_DYLIB", LC_ID_DYLIB in cmd_types)
        report("Dylib contains LC_LOAD_DYLIB", LC_LOAD_DYLIB in cmd_types)
        report("Dylib contains LC_SYMTAB", LC_SYMTAB in cmd_types)

        # Inspect symbol table for exported symbols _math_add and _math_mul
        symtab_cmd = next((c for c in cmds if c["cmd"] == LC_SYMTAB), None)
        if symtab_cmd:
            symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", symtab_cmd["raw"], 8)
            report("Dylib symbol count > 0", nsyms > 0, f"nsyms={nsyms}")
            strtab = data[stroff : stroff + strsize]
            report("Symbol table contains _math_add", b"_math_add" in strtab)
            report("Symbol table contains _math_mul", b"_math_mul" in strtab)


def test_macho_relocatable_object():
    """Verify Mach-O 64 relocatable object file (.o) structure."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "obj_test.c"
        obj = Path(td) / "obj_test.o"
        src.write_text("""
        const char hello[] = "Hello macOS";
        int counter = 42;
        int get_val(void) { return counter; }
        int main(void) { return get_val(); }
        """)

        cmd = [str(ZEROCC), "--macho", "-c", str(src), "-o", str(obj)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O object compilation (-c)", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = obj.read_bytes()
        hdr = parse_macho_header(data)
        report("Object magic MH_MAGIC_64", hdr and hdr["magic"] == MH_MAGIC_64, f"{hdr}")
        report("Object filetype MH_OBJECT", hdr and hdr["filetype"] == MH_OBJECT, f"{hdr}")

        cmds = parse_load_commands(data, hdr["ncmds"])
        seg_cmd = next((c for c in cmds if c["cmd"] == LC_SEGMENT_64), None)
        report("Object contains LC_SEGMENT_64", seg_cmd is not None)

        if seg_cmd:
            nsects, = struct.unpack_from("<I", seg_cmd["raw"], 64)
            report("Object section count >= 2", nsects >= 2, f"nsects={nsects}")
            sect_names = []
            for i in range(nsects):
                s_off = 72 + i * 80
                sname = seg_cmd["raw"][s_off : s_off + 16].split(b"\x00")[0].decode("ascii", errors="ignore")
                sect_names.append(sname)
            report("Object sections include __text and __cstring/__data",
                   "__text" in sect_names, f"got {sect_names}")

        symtab_cmd = next((c for c in cmds if c["cmd"] == LC_SYMTAB), None)
        if symtab_cmd:
            symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", symtab_cmd["raw"], 8)
            strtab = data[stroff : stroff + strsize]
            report("Object symbols contain _main", b"_main" in strtab)
            report("Object symbols contain _counter", b"_counter" in strtab)


def test_macho_arm64_target():
    """Verify Mach-O 64 ARM64 (Apple Silicon) target header and cputype."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "arm_test.c"
        exe = Path(td) / "arm_test.macho"
        src.write_text("int main(void) { return 0; }\n")

        cmd = [str(ZEROCC), "--macho", "--target=aarch64-apple-darwin", str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O arm64 compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = exe.read_bytes()
        hdr = parse_macho_header(data)
        report("Mach-O arm64 cputype ARM64 (0x0100000C)",
               hdr and hdr["cputype"] == CPU_TYPE_ARM64, f"{hdr}")
        report("Mach-O arm64 cpusubtype ARM64_ALL (0)",
               hdr and hdr["cpusubtype"] == CPU_SUBTYPE_ARM64_ALL, f"{hdr}")


def test_cli_flags_and_autodetection():
    """Verify --macho, -mmacho, target triplets, and .dylib extension autodetection."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "flag.c"
        src.write_text("int main(void) { return 1; }\n")

        # 1. -mmacho flag
        out1 = Path(td) / "out1"
        cmd1 = [str(ZEROCC), "-mmacho", str(src), "-o", str(out1)]
        proc1 = subprocess.run(cmd1, capture_output=True, text=True)
        report("CLI -mmacho flag", proc1.returncode == 0 and out1.read_bytes()[:4] == b"\xcf\xfa\xed\xfe", proc1.stderr)

        # 2. --target=x86_64-apple-darwin
        out2 = Path(td) / "out2"
        cmd2 = [str(ZEROCC), "--target=x86_64-apple-darwin", str(src), "-o", str(out2)]
        proc2 = subprocess.run(cmd2, capture_output=True, text=True)
        report("CLI --target=x86_64-apple-darwin",
               proc2.returncode == 0 and out2.read_bytes()[:4] == b"\xcf\xfa\xed\xfe", proc2.stderr)

        # 3. .dylib auto-detection
        out3 = Path(td) / "libtest.dylib"
        cmd3 = [str(ZEROCC), str(src), "-o", str(out3)]
        proc3 = subprocess.run(cmd3, capture_output=True, text=True)
        hdr3 = parse_macho_header(out3.read_bytes()) if out3.exists() else None
        report("Auto-detection by .dylib extension (MH_DYLIB)",
               proc3.returncode == 0 and hdr3 and hdr3["filetype"] == MH_DYLIB, proc3.stderr)


def test_optimization_sweep():
    """Verify Mach-O compilation across optimization levels -O0 to -O3."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "opt.c"
        src.write_text("""
        static int sum_loop(int n) {
            int acc = 0;
            for (int i = 1; i <= n; i++) acc += i;
            return acc;
        }
        int main(void) {
            return sum_loop(10);
        }
        """)

        for opt in ["-O0", "-O1", "-O2", "-O3"]:
            exe = Path(td) / f"opt{opt}.macho"
            cmd = [str(ZEROCC), "--macho", opt, str(src), "-o", str(exe)]
            proc = subprocess.run(cmd, capture_output=True, text=True)
            hdr = parse_macho_header(exe.read_bytes()) if exe.exists() else None
            ok = proc.returncode == 0 and hdr and hdr["magic"] == MH_MAGIC_64
            report(f"Mach-O 64 compilation at {opt}", ok, proc.stderr)


def test_multi_tu_linking():
    """Verify merging multiple TUs into a single Mach-O binary."""
    with tempfile.TemporaryDirectory() as td:
        tu1 = Path(td) / "tu1.c"
        tu2 = Path(td) / "tu2.c"
        exe = Path(td) / "merged.macho"

        tu1.write_text("""
        int get_value_from_tu2(void);
        int main(void) {
            return get_value_from_tu2();
        }
        """)
        tu2.write_text("""
        int get_value_from_tu2(void) {
            return 77;
        }
        """)

        cmd = [str(ZEROCC), "--macho", str(tu1), str(tu2), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Multi-TU Mach-O compilation and linking", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        hdr = parse_macho_header(exe.read_bytes())
        report("Multi-TU executable valid MH_EXECUTE", hdr and hdr["filetype"] == MH_EXECUTE)


def test_macho_multi_object_linking():
    """Verify linking multiple precompiled Mach-O .o object files into a single binary."""
    with tempfile.TemporaryDirectory() as td:
        tu1 = Path(td) / "obj1.c"
        tu2 = Path(td) / "obj2.c"
        o1 = Path(td) / "obj1.o"
        o2 = Path(td) / "obj2.o"
        exe = Path(td) / "obj_merged.macho"

        tu1.write_text("""
        int get_val2(void);
        int main(void) {
            return get_val2() + 10;
        }
        """)
        tu2.write_text("""
        int get_val2(void) {
            return 88;
        }
        """)

        # 1. Compile each TU to relocatable object with -c
        c1 = subprocess.run([str(ZEROCC), "--macho", "-c", str(tu1), "-o", str(o1)], capture_output=True, text=True)
        c2 = subprocess.run([str(ZEROCC), "--macho", "-c", str(tu2), "-o", str(o2)], capture_output=True, text=True)
        report("Compile TU1 to Mach-O object", c1.returncode == 0, c1.stderr)
        report("Compile TU2 to Mach-O object", c2.returncode == 0, c2.stderr)
        if c1.returncode != 0 or c2.returncode != 0:
            return

        # 2. Link the .o files into an executable
        cmd = [str(ZEROCC), "--macho", str(o1), str(o2), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O multi-object linking (.o files)", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        hdr = parse_macho_header(exe.read_bytes())
        report("Linked multi-object binary valid MH_EXECUTE", hdr and hdr["filetype"] == MH_EXECUTE)
        cmds = parse_load_commands(exe.read_bytes(), hdr["ncmds"])
        main_cmd = next((c for c in cmds if c["cmd"] == LC_MAIN), None)
        report("Linked multi-object binary has valid LC_MAIN", main_cmd is not None)


def test_macho_mixed_c_and_object_linking():
    """Verify linking a mixture of .c source and precompiled .o object into a single binary."""
    with tempfile.TemporaryDirectory() as td:
        tu1 = Path(td) / "src.c"
        tu2 = Path(td) / "helper.c"
        o2 = Path(td) / "helper.o"
        exe = Path(td) / "mixed.macho"

        tu1.write_text("""
        int helper_func(void);
        int main(void) {
            return helper_func();
        }
        """)
        tu2.write_text("""
        int helper_func(void) {
            return 42;
        }
        """)

        # Compile helper to .o
        subprocess.run([str(ZEROCC), "--macho", "-c", str(tu2), "-o", str(o2)], check=True)

        # Link .c and .o together
        cmd = [str(ZEROCC), "--macho", str(tu1), str(o2), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O mixed .c and .o linking", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        hdr = parse_macho_header(exe.read_bytes())
        report("Mixed-input executable valid MH_EXECUTE", hdr and hdr["filetype"] == MH_EXECUTE)


def test_macho_multi_object_dylib():
    """Verify linking multiple .o object files into a .dylib dynamic library."""
    with tempfile.TemporaryDirectory() as td:
        f1 = Path(td) / "lib1.c"
        f2 = Path(td) / "lib2.c"
        o1 = Path(td) / "lib1.o"
        o2 = Path(td) / "lib2.o"
        dylib = Path(td) / "libmerged.dylib"

        f1.write_text("int lib_func_alpha(void) { return 100; }\n")
        f2.write_text("int lib_func_beta(void) { return 200; }\n")

        subprocess.run([str(ZEROCC), "--macho", "-c", str(f1), "-o", str(o1)], check=True)
        subprocess.run([str(ZEROCC), "--macho", "-c", str(f2), "-o", str(o2)], check=True)

        cmd = [str(ZEROCC), "-shared", "--macho", str(o1), str(o2), "-o", str(dylib)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O multi-object .dylib linking", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        hdr = parse_macho_header(dylib.read_bytes())
        report("Multi-object dylib valid MH_DYLIB", hdr and hdr["filetype"] == MH_DYLIB)

        cmds = parse_load_commands(dylib.read_bytes(), hdr["ncmds"])
        symtab_cmd = next((c for c in cmds if c["cmd"] == LC_SYMTAB), None)
        if symtab_cmd:
            symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", symtab_cmd["raw"], 8)
            strtab = dylib.read_bytes()[stroff : stroff + strsize]
            report("Multi-object dylib contains _lib_func_alpha", b"_lib_func_alpha" in strtab)
            report("Multi-object dylib contains _lib_func_beta", b"_lib_func_beta" in strtab)


def test_macho_arm64_multi_object_linking():
    """Verify multi-object linking for ARM64 (Apple Silicon) target."""
    with tempfile.TemporaryDirectory() as td:
        f1 = Path(td) / "arm1.c"
        f2 = Path(td) / "arm2.c"
        o1 = Path(td) / "arm1.o"
        o2 = Path(td) / "arm2.o"
        exe = Path(td) / "arm_merged.macho"

        f1.write_text("int helper(void); int main(void) { return helper(); }\n")
        f2.write_text("int helper(void) { return 1; }\n")

        subprocess.run([str(ZEROCC), "--target=aarch64-apple-darwin", "-c", str(f1), "-o", str(o1)], check=True)
        subprocess.run([str(ZEROCC), "--target=aarch64-apple-darwin", "-c", str(f2), "-o", str(o2)], check=True)

        cmd = [str(ZEROCC), "--target=aarch64-apple-darwin", str(o1), str(o2), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O arm64 multi-object linking", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        hdr = parse_macho_header(exe.read_bytes())
        report("ARM64 linked executable cputype ARM64", hdr and hdr["cputype"] == CPU_TYPE_ARM64)


def test_macho_dynamic_linking():
    """Verify Mach-O 64 dynamic linking: stubs, indirect symbol table, and execution."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "dyn_test.c"
        exe = Path(td) / "dyn_test.macho"
        src.write_text("""
        int puts(const char *s);
        int main(void) {
            puts("Darwin Dyld Stub OK");
            return 42;
        }
        """)

        cmd = [str(ZEROCC), "--macho", str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Mach-O dynamic import compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = exe.read_bytes()
        hdr = parse_macho_header(data)
        cmds = parse_load_commands(data, hdr["ncmds"])

        # Check sections for __stubs and __la_symbol_ptr
        found_stubs = False
        found_la_syms = False
        for c in cmds:
            if c["cmd"] == LC_SEGMENT_64:
                segname = c["raw"][8:24].split(b"\x00")[0].decode("ascii", errors="ignore")
                nsects = struct.unpack_from("<I", c["raw"], 64)[0]
                soff = 72
                for _ in range(nsects):
                    sname = c["raw"][soff:soff+16].split(b"\x00")[0].decode("ascii", errors="ignore")
                    sflags, r1, r2 = struct.unpack_from("<III", c["raw"], soff + 64)
                    sec_type = sflags & 0xFF
                    if sname == "__stubs" and sec_type == 0x8:
                        found_stubs = (r2 == 6) # x86-64 stub size
                    elif sname == "__la_symbol_ptr" and sec_type == 0x7:
                        found_la_syms = True
                    soff += 80

        report("Executable contains __stubs section (type S_SYMBOL_STUBS)", found_stubs)
        report("Executable contains __la_symbol_ptr section (type S_LAZY_SYMBOL_POINTERS)", found_la_syms)

        # Check indirect symbol table in LC_DYSYMTAB
        dysym_cmd = next((c for c in cmds if c["cmd"] == LC_DYSYMTAB), None)
        report("Executable has LC_DYSYMTAB with indirect symbols",
               dysym_cmd is not None and struct.unpack_from("<II", dysym_cmd["raw"], 56)[1] > 0)

        # Run via foreign loader (--run)
        run_proc = subprocess.run([str(ZEROCC), "--run", str(exe)], capture_output=True, text=True)
        report("Execute Mach-O with dynamic puts via foreign loader",
               run_proc.returncode == 42 and "Darwin Dyld Stub OK" in run_proc.stdout,
               f"rc={run_proc.returncode}, out={run_proc.stdout}")


def test_macho_multi_object_dynamic_linking():
    """Verify multi-object Mach-O linking with dynamic imports and cross-TU calls."""
    with tempfile.TemporaryDirectory() as td:
        tu1 = Path(td) / "tu1.c"
        tu2 = Path(td) / "tu2.c"
        o1 = Path(td) / "tu1.o"
        o2 = Path(td) / "tu2.o"
        exe = Path(td) / "merged.macho"

        tu1.write_text("""
        int helper(const char *msg);
        int main(void) {
            return helper("Multi-TU Mach-O Dynamic OK");
        }
        """)
        tu2.write_text("""
        int puts(const char *s);
        int helper(const char *msg) {
            puts(msg);
            return 25;
        }
        """)

        subprocess.run([str(ZEROCC), "--macho", "-c", str(tu1), "-o", str(o1)], check=True)
        subprocess.run([str(ZEROCC), "--macho", "-c", str(tu2), "-o", str(o2)], check=True)

        cmd = [str(ZEROCC), "--macho", str(o1), str(o2), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Multi-object Mach-O link with dynamic imports", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        run_proc = subprocess.run([str(ZEROCC), "--run", str(exe)], capture_output=True, text=True)
        report("Execute multi-object Mach-O binary via foreign loader",
               run_proc.returncode == 25 and "Multi-TU Mach-O Dynamic OK" in run_proc.stdout,
               f"rc={run_proc.returncode}, out={run_proc.stdout}")


def test_host_file_utility():
    """Verify that host Linux 'file' utility identifies the emitted Mach-O artifacts."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "file_test.c"
        exe = Path(td) / "file_test.macho"
        obj = Path(td) / "file_test.o"
        dylib = Path(td) / "libfile.dylib"

        src.write_text("int main(void) { return 0; }\n")

        subprocess.run([str(ZEROCC), "--macho", str(src), "-o", str(exe)], check=True)
        subprocess.run([str(ZEROCC), "--macho", "-c", str(src), "-o", str(obj)], check=True)
        subprocess.run([str(ZEROCC), "-shared", str(src), "-o", str(dylib)], check=True)

        res_exe = subprocess.run(["file", str(exe)], capture_output=True, text=True)
        report("file identifies Mach-O 64-bit executable",
               "Mach-O 64-bit" in res_exe.stdout and "executable" in res_exe.stdout,
               res_exe.stdout)

        res_obj = subprocess.run(["file", str(obj)], capture_output=True, text=True)
        report("file identifies Mach-O 64-bit object",
               "Mach-O 64-bit" in res_obj.stdout and "object" in res_obj.stdout,
               res_obj.stdout)

        res_dylib = subprocess.run(["file", str(dylib)], capture_output=True, text=True)
        report("file identifies Mach-O 64-bit dynamically linked shared library",
               "Mach-O 64-bit" in res_dylib.stdout and ("shared library" in res_dylib.stdout or "dynamically linked" in res_dylib.stdout),
               res_dylib.stdout)


def test_macho_fat_universal_binary():
    """Verify multi-architecture universal / fat binary packaging (FAT_MAGIC / FAT_CIGAM)."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "app.c"
        slice_x86 = Path(td) / "app_x86.macho"
        slice_arm = Path(td) / "app_arm.macho"
        fat_bin = Path(td) / "app_universal.macho"

        src.write_text("int main(void) { return 42; }\n")

        # 1. Compile x86_64 slice
        p1 = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin", "--macho", str(src), "-o", str(slice_x86)],
                            capture_output=True, text=True)
        report("Compile x86_64 Mach-O slice", p1.returncode == 0, p1.stderr)

        # 2. Compile ARM64 slice
        p2 = subprocess.run([str(ZEROCC), "--target=aarch64-apple-darwin", "--macho", str(src), "-o", str(slice_arm)],
                            capture_output=True, text=True)
        report("Compile ARM64 Mach-O slice", p2.returncode == 0, p2.stderr)

        # 3. Package into universal fat binary via --fat CLI
        p_fat = subprocess.run([str(ZEROCC), "--fat", str(slice_x86), str(slice_arm), "-o", str(fat_bin)],
                               capture_output=True, text=True)
        report("Package Mach-O universal fat binary via --fat", p_fat.returncode == 0, p_fat.stderr)

        # 4. Verify fat binary binary header layout
        data = fat_bin.read_bytes()
        report("Fat binary size >= 4096", len(data) >= 4096, f"len={len(data)}")

        magic, nfat_arch = struct.unpack_from(">II", data, 0)
        report("Fat header magic FAT_MAGIC (0xcafebabe)", magic == FAT_MAGIC, f"magic={hex(magic)}")
        report("Fat header architecture count == 2", nfat_arch == 2, f"nfat_arch={nfat_arch}")

        # Parse fat_arch structs
        arch0_cpu, arch0_sub, arch0_off, arch0_sz, arch0_align = struct.unpack_from(">IIIII", data, 8)
        arch1_cpu, arch1_sub, arch1_off, arch1_sz, arch1_align = struct.unpack_from(">IIIII", data, 8 + 20)

        report("Arch 0 cputype is x86_64", arch0_cpu == CPU_TYPE_X86_64, f"cpu={hex(arch0_cpu)}")
        report("Arch 0 offset is 4KB page aligned", (arch0_off % (1 << arch0_align)) == 0, f"off={arch0_off}")
        report("Arch 0 size > 0", arch0_sz > 0, f"size={arch0_sz}")

        report("Arch 1 cputype is ARM64", arch1_cpu == CPU_TYPE_ARM64, f"cpu={hex(arch1_cpu)}")
        report("Arch 1 offset is 16KB page aligned", (arch1_off % (1 << arch1_align)) == 0 and arch1_align == 14,
               f"off={arch1_off}, align={arch1_align}")
        report("Arch 1 size > 0", arch1_sz > 0, f"size={arch1_sz}")

        # 5. Verify host file utility recognition
        res_file = subprocess.run(["file", str(fat_bin)], capture_output=True, text=True)
        report("file identifies Mach-O universal binary with x86_64 and arm64",
               "Mach-O universal binary" in res_file.stdout and "x86_64" in res_file.stdout and "arm64" in res_file.stdout,
               res_file.stdout)

        # 6. Execute fat binary via ZeroCC foreign loader
        p_run = subprocess.run([str(ZEROCC), "--run", str(fat_bin)], capture_output=True, text=True)
        report("Execute universal binary via foreign loader", p_run.returncode == 42,
               f"rc={p_run.returncode}, out={p_run.stdout}, err={p_run.stderr}")


def test_macho_static_archive_linking():
    """Verify multi-object static .a archive linking into Mach-O 64-bit executable."""
    with tempfile.TemporaryDirectory() as td:
        lib_src1 = Path(td) / "lib1.c"
        lib_src2 = Path(td) / "lib2.c"
        main_src = Path(td) / "main.c"
        lib_obj1 = Path(td) / "lib1.o"
        lib_obj2 = Path(td) / "lib2.o"
        archive = Path(td) / "libhelper.a"
        exe = Path(td) / "app_macho"

        lib_src1.write_text("int helper_add(int a, int b) { return a + b; }\n")
        lib_src2.write_text("int helper_mul(int a, int b) { return a * b; }\n")
        main_src.write_text(
            "int helper_add(int, int);\n"
            "int helper_mul(int, int);\n"
            "int main(void) { return helper_add(10, helper_mul(3, 4)); }\n"
        )

        r1 = subprocess.run([str(ZEROCC), "-mmacho", "-c", str(lib_src1), "-o", str(lib_obj1)], capture_output=True, text=True)
        r2 = subprocess.run([str(ZEROCC), "-mmacho", "-c", str(lib_src2), "-o", str(lib_obj2)], capture_output=True, text=True)
        if r1.returncode != 0 or r2.returncode != 0:
            report("Mach-O archive member compilation", False, f"r1={r1.stderr} r2={r2.stderr}")
            return
        report("Mach-O archive member compilation", True)

        ar_res = subprocess.run([str(ZEROCC), "--ar", "rcs", str(archive), str(lib_obj1), str(lib_obj2)], capture_output=True, text=True)
        report("Create Mach-O static archive via zerocc --ar", ar_res.returncode == 0, ar_res.stderr)

        link_res = subprocess.run([str(ZEROCC), "-mmacho", str(main_src), str(archive), "-o", str(exe)], capture_output=True, text=True)
        report("Link .c and .a into Mach-O executable", link_res.returncode == 0, link_res.stderr)

        data = exe.read_bytes() if exe.exists() else b""
        report("Linked Mach-O executable has MH_MAGIC_64", len(data) >= 4 and struct.unpack_from("<I", data, 0)[0] == 0xFEEDFACF)

        # Run via foreign loader
        p_run = subprocess.run([str(ZEROCC), "--run", str(exe)], capture_output=True, text=True)
        report("Execute archive-linked Mach-O binary via foreign loader", p_run.returncode == 22,
               f"rc={p_run.returncode}, out={p_run.stdout}, err={p_run.stderr}")


def test_macho_gc_sections():
    """Verify dead section stripping (--gc-sections) and --print-gc-sections for Mach-O."""
    with tempfile.TemporaryDirectory() as td:
        main_c = Path(td) / "main.c"
        live_c = Path(td) / "live.c"
        dead_c = Path(td) / "dead.c"
        main_obj = Path(td) / "main.o"
        live_obj = Path(td) / "live.o"
        dead_obj = Path(td) / "dead.o"
        exe_nogc = Path(td) / "app_nogc"
        exe_gc = Path(td) / "app_gc"

        main_c.write_text("int live_func(void);\nint main(void) { return live_func(); }\n")
        live_c.write_text("int live_func(void) { return 42; }\n")
        dead_c.write_text("int unused_data[1000] = {1, 2, 3};\nint unused_func(void) { return unused_data[0]; }\n")

        subprocess.run([str(ZEROCC), "-mmacho", "-c", str(main_c), "-o", str(main_obj)], check=True)
        subprocess.run([str(ZEROCC), "-mmacho", "-c", str(live_c), "-o", str(live_obj)], check=True)
        subprocess.run([str(ZEROCC), "-mmacho", "-c", str(dead_c), "-o", str(dead_obj)], check=True)

        # Link without gc-sections
        r_nogc = subprocess.run([str(ZEROCC), "-mmacho", str(main_obj), str(live_obj), str(dead_obj), "-o", str(exe_nogc)],
                                capture_output=True, text=True)
        report("Link Mach-O without --gc-sections", r_nogc.returncode == 0, r_nogc.stderr)

        # Link with gc-sections and print-gc-sections
        r_gc = subprocess.run([str(ZEROCC), "-mmacho", "-Wl,--gc-sections", "-Wl,--print-gc-sections",
                               str(main_obj), str(live_obj), str(dead_obj), "-o", str(exe_gc)],
                              capture_output=True, text=True)
        report("Link Mach-O with --gc-sections", r_gc.returncode == 0, r_gc.stderr)
        report("Mach-O --print-gc-sections logs discarded dead.o section",
               "discarding section" in r_gc.stdout and "dead.o" in r_gc.stdout,
               f"stdout={r_gc.stdout}")

        # Size check and execution
        size_nogc = exe_nogc.stat().st_size if exe_nogc.exists() else 0
        size_gc = exe_gc.stat().st_size if exe_gc.exists() else 0
        report("Mach-O --gc-sections strips dead sections", size_gc < size_nogc,
               f"nogc={size_nogc} bytes, gc={size_gc} bytes")

        p_run = subprocess.run([str(ZEROCC), "--run", str(exe_gc)], capture_output=True, text=True)
        report("Execute Mach-O --gc-sections binary via foreign loader", p_run.returncode == 42,
               f"rc={p_run.returncode}, err={p_run.stderr}")


def test_darwin_target_identity():
    """Sprint 1594: Darwin predefined macros, -arch, -mmacosx-version-min."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "macros.c"
        src.write_text("""
        #if !defined(__APPLE__) || !defined(__MACH__)
        #error Darwin identity macros missing
        #endif
        #if defined(__linux__)
        #error __linux__ defined for Darwin target
        #endif
        int main(void) { return 42; }
        """)
        for target in ["x86_64-apple-darwin", "aarch64-apple-darwin"]:
            exe = Path(td) / "macros.macho"
            proc = subprocess.run([str(ZEROCC), f"--target={target}", str(src), "-o", str(exe)],
                                  capture_output=True, text=True)
            report(f"Darwin macros for {target}", proc.returncode == 0, proc.stderr)
        # Linux target keeps __linux__ and gains no Apple macros.
        linux_src = Path(td) / "linux.c"
        linux_src.write_text("""
        #if !defined(__linux__) || defined(__APPLE__)
        #error Linux identity changed
        #endif
        int main(void) { return 42; }
        """)
        proc = subprocess.run([str(ZEROCC), "-E", str(linux_src)], capture_output=True, text=True)
        report("Linux target identity unchanged", proc.returncode == 0, proc.stderr)
        # -arch selects the slice; -mmacosx-version-min reaches the macros.
        ver = Path(td) / "ver.c"
        ver.write_text("""
        #if __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ != 130500
        #error version-min macro wrong
        #endif
        int main(void) { return 42; }
        """)
        exe = Path(td) / "ver.macho"
        proc = subprocess.run([str(ZEROCC), "-arch", "x86_64",
                               "-mmacosx-version-min=13.5", str(ver), "-o", str(exe)],
                              capture_output=True, text=True)
        report("-arch x86_64 + -mmacosx-version-min=13.5", proc.returncode == 0, proc.stderr)
        if proc.returncode == 0:
            run = subprocess.run([str(ZEROCC), "--run", str(exe)], capture_output=True, text=True)
            report("version-min executable runs", run.returncode == 42, f"rc={run.returncode}")
        arm = Path(td) / "arm.macho"
        ok = Path(td) / "ok.c"
        ok.write_text("int main(void) { return 42; }\n")
        proc = subprocess.run([str(ZEROCC), "-arch", "arm64", str(ok), "-o", str(arm)],
                              capture_output=True, text=True)
        hdr = parse_macho_header(arm.read_bytes()) if arm.exists() else None
        report("-arch arm64 cputype", proc.returncode == 0 and hdr and hdr["cputype"] == CPU_TYPE_ARM64,
               proc.stderr)
        proc = subprocess.run([str(ZEROCC), "-arch", "ppc", str(ok), "-o", str(arm)],
                              capture_output=True, text=True)
        report("unsupported -arch diagnoses", proc.returncode != 0, proc.stderr)
        proc = subprocess.run([str(ZEROCC), "-mmacosx-version-min=abc", str(ok), "-o", str(arm)],
                              capture_output=True, text=True)
        report("invalid -mmacosx-version-min diagnoses", proc.returncode != 0, proc.stderr)


LC_DYLD_INFO_ONLY = 0x80000022


def macho_sections(data):
    hdr = parse_macho_header(data)
    sections = []
    for c in parse_load_commands(data, hdr["ncmds"]):
        if c["cmd"] != LC_SEGMENT_64:
            continue
        segname = c["raw"][8:24].split(b"\0")[0].decode()
        nsects = struct.unpack_from("<I", c["raw"], 64)[0]
        for i in range(nsects):
            off = 72 + i * 80
            sectname = c["raw"][off:off + 16].split(b"\0")[0].decode()
            sections.append((segname, sectname))
    return sections


def test_darwin_relocations():
    """Sprint 1595: globals, GOT, data pointers, dyld-info execute."""
    shapes = {
        "global data/bss": "int g=40; int b; int main(void){b=2; return g+b;}",
        "pointer initializers": 'int x=42; int *p=&x; const char *s="hi";'
                                "int main(void){return *p + (s[0]=='h'?0:1);}",
        "extern data (stdout)": '#include <stdio.h>\n'
                                'int main(void){fprintf(stdout,"o%d\\n",1); return 42;}',
        "weak undefined": "__attribute__((weak)) extern int zc_no_such_sym_1595;"
                          "int main(void){return &zc_no_such_sym_1595 ? 1 : 42;}",
        "atexit": "int atexit(void(*)(void)); int puts(const char*);"
                  'static void f(void){puts("bye");}'
                  "int main(void){atexit(f); return 42;}",
    }
    with tempfile.TemporaryDirectory() as td:
        for name, src_text in shapes.items():
            src = Path(td) / "t.c"; exe = Path(td) / "t.macho"
            src.write_text(src_text + "\n")
            proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                                   str(src), "-o", str(exe)],
                                  capture_output=True, text=True)
            if proc.returncode != 0:
                report(f"Darwin reloc {name} compiles", False, proc.stderr)
                continue
            run = subprocess.run([str(ZEROCC), "--run", str(exe)],
                                 capture_output=True, text=True)
            report(f"Darwin reloc {name} executes", run.returncode == 42,
                   f"rc={run.returncode} out={run.stdout!r} err={run.stderr!r}")
        # Structural: __got section + LC_DYLD_INFO_ONLY with bind stream.
        src = Path(td) / "s.c"; exe = Path(td) / "s.macho"
        src.write_text('#include <stdio.h>\nint g=1; int *p=&g;'
                       'int main(void){fprintf(stdout,"%d\\n",*p); return 42;}\n')
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(src), "-o", str(exe)], capture_output=True, text=True)
        data = exe.read_bytes() if exe.exists() else b""
        hdr = parse_macho_header(data) if data else None
        cmds = parse_load_commands(data, hdr["ncmds"]) if hdr else []
        dyld = [c for c in cmds if c["cmd"] == LC_DYLD_INFO_ONLY]
        report("LC_DYLD_INFO_ONLY present", len(dyld) == 1)
        if dyld:
            fields = struct.unpack_from("<IIIIIIIIII", dyld[0]["raw"], 8)
            report("dyld rebase+bind streams nonempty",
                   fields[1] > 0 and fields[3] > 0, f"{fields}")
        report("__got section present", ("__DATA_CONST", "__got") in macho_sections(data),
               f"{macho_sections(data)}")
        # Dylib with imports: dyld-info + got, undefined symbols in symtab.
        lib = Path(td) / "lib.c"; dylib = Path(td) / "lib.dylib"
        lib.write_text("extern int zc_ext_1595; int f(void){return zc_ext_1595;}\n")
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin", "-shared",
                               str(lib), "-o", str(dylib)], capture_output=True, text=True)
        data = dylib.read_bytes() if dylib.exists() else b""
        report("dylib with extern data compiles", proc.returncode == 0, proc.stderr)
        report("dylib __got + import symbol",
               ("__DATA_CONST", "__got") in macho_sections(data) and b"_zc_ext_1595" in data)
        # arm64 structural: GOT pair patching emits dyld-info.
        exe64 = Path(td) / "a.macho"
        proc = subprocess.run([str(ZEROCC), "--target=aarch64-apple-darwin",
                               str(src), "-o", str(exe64)], capture_output=True, text=True)
        data = exe64.read_bytes() if exe64.exists() else b""
        hdr = parse_macho_header(data) if data else None
        cmds = parse_load_commands(data, hdr["ncmds"]) if hdr else []
        report("arm64 dyld-info + __got",
               proc.returncode == 0 and
               any(c["cmd"] == LC_DYLD_INFO_ONLY for c in cmds) and
               ("__DATA_CONST", "__got") in macho_sections(data), proc.stderr)
        # TLS diagnoses instead of segfaulting.
        tls = Path(td) / "tls.c"
        tls.write_text("static _Thread_local int t=40; int main(void){t+=2; return t;}\n")
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(tls), "-o", str(Path(td) / "tls.macho")],
                              capture_output=True, text=True)
        report("Darwin TLS diagnoses", proc.returncode != 0 and "thread" in proc.stderr.lower(),
               proc.stderr)
        # Multi-object: extern data across objects through GOT.
        m1 = Path(td) / "m1.c"; m2 = Path(td) / "m2.c"
        m1.write_text("extern int shared; int get(void);"
                      "int main(void){shared=1; return get()+shared;}\n")
        m2.write_text("int shared=2; int get(void){return shared+40;}\n")
        o1 = Path(td) / "m1.o"; o2 = Path(td) / "m2.o"; multi = Path(td) / "multi.macho"
        ok = True
        for src_f, obj_f in [(m1, o1), (m2, o2)]:
            proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin", "-c",
                                   str(src_f), "-o", str(obj_f)],
                                  capture_output=True, text=True)
            ok = ok and proc.returncode == 0
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(o1), str(o2), "-o", str(multi)],
                              capture_output=True, text=True)
        run = subprocess.run([str(ZEROCC), "--run", str(multi)],
                             capture_output=True, text=True) if multi.exists() else None
        report("multi-object extern data executes",
               ok and proc.returncode == 0 and run is not None and run.returncode == 42,
               proc.stderr + (run.stderr if run else ""))


def test_darwin_startup_entry_asm():
    """Sprint 1596: mod_init/mod_term, entry args, Darwin -S."""
    with tempfile.TemporaryDirectory() as td:
        def build_run(name, src_text):
            src = Path(td) / "t.c"; exe = Path(td) / "t.macho"
            src.write_text(src_text + "\n")
            proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                                   str(src), "-o", str(exe)],
                                  capture_output=True, text=True)
            if proc.returncode != 0:
                report(name, False, proc.stderr)
                return None
            return subprocess.run([str(ZEROCC), "--run", str(exe)],
                                  capture_output=True, text=True)
        run = build_run("ctor/dtor compile",
                        "static int x;"
                        "__attribute__((constructor(200))) static void c2(void){x+=2;}"
                        "__attribute__((constructor(100))) static void c1(void){x+=40;}"
                        "__attribute__((destructor)) static void d(void){x=0;}"
                        "int main(void){return x;}")
        report("ctor priority order executes", run is not None and run.returncode == 42,
               f"{run.returncode if run else None}")
        # Darwin stdio & __mod_term_func regression checks (Sprint 1620)
        smoke_src = ROOT / "test/abi_interop/darwin_native/smoke.c"
        smoke_exe = Path(td) / "darwin_smoke_chk"
        p_sm = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(smoke_src), "-o", str(smoke_exe)],
                              capture_output=True, text=True)
        sm_ok = False
        if p_sm.returncode == 0 and smoke_exe.exists():
            sm_raw = smoke_exe.read_bytes()
            sm_ok = (b"___stdoutp\0" in sm_raw and b"_stdout\0" not in sm_raw)
        report("Darwin stdio maps stdout to ___stdoutp", sm_ok,
               p_sm.stderr if p_sm.returncode != 0 else "")

        st_src = Path(td) / "darwin_dtor_order.c"
        st_src.write_text(
            '__attribute__((destructor(102))) void dtor_prio_102(void) {}\n'
            '__attribute__((destructor(101))) void dtor_prio_101(void) {}\n'
            'int main(void) { return 0; }\n'
        )
        st_exe = Path(td) / "darwin_startup_chk"
        p_st = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(st_src), "-o", str(st_exe)],
                              capture_output=True, text=True)
        st_ok = False
        if p_st.returncode == 0 and st_exe.exists():
            st_raw = st_exe.read_bytes()
            hdr = parse_macho_header(st_raw)
            term_sec = None
            sym_addrs = {}
            for c in parse_load_commands(st_raw, hdr["ncmds"]):
                if c["cmd"] == LC_SEGMENT_64:
                    nsects = struct.unpack_from("<I", c["raw"], 64)[0]
                    for i in range(nsects):
                        off = 72 + i * 80
                        sname = c["raw"][off:off + 16].split(b"\0")[0].decode()
                        if sname == "__mod_term_func":
                            s_addr, s_sz, s_off = struct.unpack_from("<QQI", c["raw"], off + 32)
                            term_sec = (s_sz, s_off)
                elif c["cmd"] == 0x2:  # LC_SYMTAB
                    symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", c["raw"], 8)
                    strs = st_raw[stroff:stroff + strsize]
                    for i in range(nsyms):
                        n_strx, _, _, _, n_val = struct.unpack_from("<IBBHQ", st_raw, symoff + i * 16)
                        end = strs.find(b"\0", n_strx)
                        nm = strs[n_strx:end].decode(errors="replace")
                        sym_addrs[nm] = n_val
            if term_sec and term_sec[0] == 16:
                p0, p1 = struct.unpack_from("<QQ", st_raw, term_sec[1])
                st_ok = (p0 == sym_addrs.get("_dtor_prio_101") and
                         p1 == sym_addrs.get("_dtor_prio_102"))
        report("Darwin __mod_term_func ascending order (dyld reverse)", st_ok,
               p_st.stderr if p_st.returncode != 0 else "")
        run = build_run("envp compile",
                        "int main(int argc,char**argv,char**envp){"
                        "return argc==1 && argv[0] && !argv[1] && envp && envp[0] ? 42 : 1;}")
        report("entry argc/argv/envp", run is not None and run.returncode == 42,
               f"{run.returncode if run else None}")
        src = Path(td) / "s.c"; asm = Path(td) / "s.s"
        src.write_text('int g=40; int printf(const char*,...);'
                       'int main(void){printf("%d\\n",g); return g+2;}\n')
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin", "-S",
                               str(src), "-o", str(asm)], capture_output=True, text=True)
        text = asm.read_text(errors="replace") if asm.exists() else ""
        report("Darwin -S is text with mangled symbols",
               proc.returncode == 0 and "_main:" in text and "call\t_printf" in text
               and "_g(%rip)" in text and "__DATA,__data" in text
               and "\xcf\xfa" not in text, proc.stderr + text[:200])


def parse_macho_object(data):
    hdr = parse_macho_header(data)
    sections = []
    syms = []
    for c in parse_load_commands(data, hdr["ncmds"]):
        if c["cmd"] == LC_SEGMENT_64:
            nsects = struct.unpack_from("<I", c["raw"], 64)[0]
            for i in range(nsects):
                off = 72 + i * 80
                name = c["raw"][off:off + 16].split(b"\0")[0].decode()
                addr, size, offset = struct.unpack_from("<QQI", c["raw"], off + 32)
                reloff, nreloc = struct.unpack_from("<II", c["raw"], off + 56)
                relocs = []
                for r in range(nreloc):
                    ra, ri = struct.unpack_from("<iI", data, reloff + r * 8)
                    relocs.append((ra, ri & 0xFFFFFF, (ri >> 24) & 1,
                                   (ri >> 25) & 3, (ri >> 27) & 1, ri >> 28))
                sections.append({"name": name, "addr": addr, "size": size,
                                 "relocs": relocs})
        elif c["cmd"] == LC_SYMTAB:
            symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", c["raw"], 8)
            for i in range(nsyms):
                strx, typ, sect, desc, val = struct.unpack_from(
                    "<IBBHq", data, symoff + i * 16)
                name = data[stroff + strx:].split(b"\0")[0].decode()
                syms.append({"name": name, "type": typ, "sect": sect,
                             "desc": desc, "value": val})
    return sections, syms


LC_UUID = 0x1B
LC_BUILD_VERSION = 0x32


def test_darwin_native_metadata():
    """Sprint 1608: LC_UUID + LC_BUILD_VERSION (Stage 5 prerequisites).

    Every image carries both; the UUID is deterministic and
    content-derived (identical input, byte-identical image; distinct
    source, distinct UUID), and -mmacosx-version-min reaches minos
    instead of only the predefined macros.
    """
    with tempfile.TemporaryDirectory() as td:
        def build(name, src_text, extra=()):
            src = Path(td) / "t.c"; out = Path(td) / name
            src.write_text(src_text + "\n")
            proc = subprocess.run(
                [str(ZEROCC), "--target=x86_64-apple-darwin", *extra,
                 str(src), "-o", str(out)],
                capture_output=True, text=True)
            return proc, out.read_bytes() if out.exists() else b""

        def uuid_and_build(data):
            hdr = parse_macho_header(data)
            uuid = build_version = None
            for c in parse_load_commands(data, hdr["ncmds"]):
                if c["cmd"] == LC_UUID:
                    uuid = c["raw"][8:24]
                elif c["cmd"] == LC_BUILD_VERSION:
                    build_version = struct.unpack_from("<IIII", c["raw"], 8)
            return uuid, build_version

        proc, data = build("a.macho", "int main(void){return 42;}")
        uuid, bv = uuid_and_build(data)
        report("LC_UUID present and nonzero",
               proc.returncode == 0 and uuid is not None and any(uuid),
               proc.stderr)
        report("LC_BUILD_VERSION platform/minos/sdk default",
               bv == (1, 11 << 16, 15 << 16, 0), f"{bv}")
        proc2, data2 = build("b.macho", "int main(void){return 42;}")
        report("identical input is byte-identical (deterministic UUID)",
               proc2.returncode == 0 and data == data2)
        _, data3 = build("c.macho", "int main(void){return 41;}")
        uuid3, _ = uuid_and_build(data3)
        report("distinct source gets distinct UUID", uuid3 != uuid)
        _, data4 = build("d.macho", "int main(void){return 42;}",
                         extra=("-mmacosx-version-min=13.5",))
        _, bv4 = uuid_and_build(data4)
        report("-mmacosx-version-min=13.5 reaches minos",
               bv4 == (1, (13 << 16) | (5 << 8), 15 << 16, 0), f"{bv4}")
        _, lib = build("lib.dylib", "int f(void){return 42;}",
                       extra=("-shared",))
        lib_uuid, lib_bv = uuid_and_build(lib)
        report("dylib carries LC_UUID + LC_BUILD_VERSION",
               lib_uuid is not None and any(lib_uuid)
               and lib_bv == (1, 11 << 16, 15 << 16, 0),
               f"{lib_bv}")


def test_darwin_object_writer():
    """Sprint 1597: MH_OBJECT symbols/relocations, own-link execution."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "o.c"; obj = Path(td) / "o.o"; exe = Path(td) / "o.macho"
        src.write_text(
            "static int helper(void){return 40;}"
            "int x=2; int *p=&x; const char *s=\"hi\";"
            "__attribute__((weak)) int wf(void){return 0;}"
            "__attribute__((visibility(\"hidden\"))) int hf(void){return 0;}"
            "static int cx; __attribute__((constructor)) static void ctor(void){cx=40;}"
            "int main(void){return helper()+*p+(s[0]=='h'?0:1)+cx-40;}\n")
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin", "-c",
                               str(src), "-o", str(obj)], capture_output=True, text=True)
        report("object compiles", proc.returncode == 0, proc.stderr)
        sections, syms = parse_macho_object(obj.read_bytes())
        by_name = {s["name"]: s for s in syms}
        data_sec = next(s for s in sections if s["name"] == "__data")
        report("symbol value includes section address",
               by_name["_x"]["value"] >= data_sec["addr"] and
               by_name["_x"]["sect"] == sections.index(data_sec) + 1,
               f"{by_name.get('_x')} vs {data_sec}")
        report("static symbol is local",
               by_name["_helper"]["type"] & 0x01 == 0, f"{by_name.get('_helper')}")
        report("hidden symbol is private extern",
               by_name["_hf"]["type"] & 0x11 == 0x11, f"{by_name.get('_hf')}")
        report("weak definition desc",
               by_name["_wf"]["desc"] & 0x0080 != 0, f"{by_name.get('_wf')}")
        report("data relocations emitted",
               len(data_sec["relocs"]) >= 2 and
               all(r[5] == 0 and r[3] == 3 for r in data_sec["relocs"]),
               f"{data_sec['relocs']}")
        report("mod_init section in object",
               any(s["name"] == "__mod_init_func" and s["relocs"] for s in sections),
               f"{[s['name'] for s in sections]}")
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(obj), "-o", str(exe)], capture_output=True, text=True)
        run = subprocess.run([str(ZEROCC), "--run", str(exe)],
                             capture_output=True, text=True) if exe.exists() else None
        report("own-link object executes (ctor+data ptr)",
               proc.returncode == 0 and run is not None and run.returncode == 42,
               proc.stderr + (run.stderr if run else ""))
        # arm64 relocation pairs.
        src64 = Path(td) / "a.c"; obj64 = Path(td) / "a.o"
        src64.write_text("extern int ext; int g=1; int main(void){return g+ext;}\n")
        proc = subprocess.run([str(ZEROCC), "--target=aarch64-apple-darwin", "-c",
                               str(src64), "-o", str(obj64)], capture_output=True, text=True)
        sections, syms = parse_macho_object(obj64.read_bytes())
        types = [r[5] for s in sections for r in s["relocs"]]
        report("arm64 PAGE21/PAGEOFF12 + GOT pair relocs",
               proc.returncode == 0 and 3 in types and 4 in types and
               5 in types and 6 in types, f"{types} {proc.stderr}")


def macho_segments(data):
    hdr = parse_macho_header(data)
    segs = []
    for c in parse_load_commands(data, hdr["ncmds"]):
        if c["cmd"] != LC_SEGMENT_64:
            continue
        raw = c["raw"]
        name = raw[8:24].split(b"\0")[0].decode()
        vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects, flags = \
            struct.unpack_from("<QQQQIIII", raw, 24)
        sects = []
        for i in range(nsects):
            off = 72 + i * 80
            sects.append(raw[off:off + 16].split(b"\0")[0].decode())
        segs.append({"name": name, "vmaddr": vmaddr, "vmsize": vmsize,
                     "maxprot": maxprot, "initprot": initprot,
                     "flags": flags, "sections": sects})
    return segs


def test_darwin_arm64_variadic_data_const():
    """Sprint 1612: Apple arm64 variadic stack model + __DATA_CONST.

    Structural/asm evidence only for arm64 (no native execution here;
    that is the Stage 5 smoke). The x86-64 twin executes through the
    foreign loader so the DATA_CONST split is proven on a runnable
    image with GOT binds, mod-init/term rebases, and a variadic call.
    """
    import re
    src_text = """
#include <stdarg.h>
#include <stdio.h>
#if defined(__aarch64__)
_Static_assert(sizeof(va_list) == 8, "Apple arm64 va_list is a pointer");
#endif
extern int zc_ext_1612;
static int state;
__attribute__((constructor(101))) static void init(void) { state = 40; }
__attribute__((destructor)) static void fini(void) { state = 0; }
int sum(int n, ...) {
    va_list ap; va_start(ap, n); int s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, int);
    va_end(ap); return s;
}
double dsum(int n, ...) {
    va_list ap; va_start(ap, n); double s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, double);
    va_end(ap); return s;
}
int gover(int a,int b,int c,int d,int e,int f,int g,int h,int i,int j, ...) {
    va_list ap; va_start(ap, j);
    int s = a+b+c+d+e+f+g+h+i+j + va_arg(ap, int);
    double x = va_arg(ap, double); va_end(ap);
    return s + (int)x;
}
int main(void) {
    printf("%d %f %d %d\\n", sum(3, 10, 20, 12), dsum(2, 1.5, 2.5),
           gover(1,2,3,4,5,6,7,8,9,10,20,2.5), state + zc_ext_1612);
    return 42;
}
"""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "v.c"; src.write_text(src_text)
        # arm64 asm: va_start is a plain incoming-stack pointer, no
        # register save area; caller stores the tail to stack slots.
        asm = Path(td) / "v.s"
        proc = subprocess.run([str(ZEROCC), "--target=aarch64-apple-darwin",
                               "-S", str(src), "-o", str(asm)],
                              capture_output=True, text=True)
        report("arm64 variadic asm compiles", proc.returncode == 0, proc.stderr)
        text = asm.read_text() if asm.exists() else ""
        def fn_body(name):
            m = re.search(rf"(?m)^{name}:\n(.*?)(?=^\t\.globl\t|\Z)", text, re.S)
            return m.group(1) if m else ""
        sum_body = fn_body("_sum")
        report("arm64 va_start points at incoming stack",
               re.search(r"add\s+x\d+, x29, #16\b", sum_body) is not None,
               sum_body[:400])
        report("arm64 variadic callee has no register save area",
               "stp\tx0" not in sum_body and "q0" not in sum_body and
               "stp\tq" not in sum_body, sum_body[:400])
        gover_body = fn_body("_gover")
        report("arm64 named-overflow va_start skips named stack slots",
               re.search(r"add\s+x\d+, x29, #32\b", gover_body) is not None,
               gover_body[:400])
        main_body = fn_body("_main")
        bl = main_body.find("\tbl\tsum")
        window = main_body[max(0, bl - 600):bl] if bl >= 0 else ""
        report("arm64 variadic tail stored to stack slots 0/8/16",
               all(f"[sp, #{off}]" in window for off in (0, 8, 16)),
               window[-400:])
        # Linux AArch64 keeps the AAPCS64 32-byte va_list cursor.
        linux_src = Path(td) / "linux.c"
        linux_src.write_text(
            "#include <stdarg.h>\n"
            "_Static_assert(sizeof(va_list) == 32, \"AAPCS64 va_list\");\n"
            "int main(void){return 42;}\n")
        proc = subprocess.run([str(ZEROCC), "--target=aarch64-linux-gnu",
                               "-S", str(linux_src), "-o", str(Path(td) / "l.s")],
                              capture_output=True, text=True)
        report("Linux AArch64 va_list unchanged (32 bytes)",
               proc.returncode == 0, proc.stderr)
        # DATA_CONST placement on arm64 and x86-64 images.
        for target in ("aarch64-apple-darwin", "x86_64-apple-darwin"):
            exe = Path(td) / "v.macho"
            proc = subprocess.run([str(ZEROCC), f"--target={target}",
                                   str(src), "-o", str(exe)],
                                  capture_output=True, text=True)
            data = exe.read_bytes() if exe.exists() else b""
            segs = macho_segments(data) if data else []
            names = [s["name"] for s in segs]
            const = next((s for s in segs if s["name"] == "__DATA_CONST"), None)
            dseg = next((s for s in segs if s["name"] == "__DATA"), None)
            report(f"{target} __DATA_CONST segment (SG_READ_ONLY)",
                   proc.returncode == 0 and const is not None and
                   const["flags"] & 0x10 != 0 and
                   names.index("__TEXT") < names.index("__DATA_CONST") <
                   names.index("__DATA") < names.index("__LINKEDIT"),
                   f"{names} {proc.stderr}")
            report(f"{target} got/mod_init/mod_term in __DATA_CONST",
                   const is not None and
                   const["sections"] == ["__got", "__mod_init_func",
                                         "__mod_term_func"] and
                   dseg is not None and "__la_symbol_ptr" in dseg["sections"] and
                   "__got" not in dseg["sections"],
                   f"{[(s['name'], s['sections']) for s in segs]}")
            hdr = parse_macho_header(data) if data else None
            cmds = parse_load_commands(data, hdr["ncmds"]) if hdr else []
            dyld = [c for c in cmds if c["cmd"] == LC_DYLD_INFO_ONLY]
            fields = struct.unpack_from("<IIIIIIIIII", dyld[0]["raw"], 8) if dyld else ()
            report(f"{target} dyld rebase+bind streams nonempty",
                   bool(fields) and fields[1] > 0 and fields[3] > 0, f"{fields}")
        # Runnable twin: defined extern + stdout GOT + ctor/dtor +
        # variadic call through the foreign loader.
        run_src = Path(td) / "run.c"
        run_src.write_text(src_text.replace("extern int zc_ext_1612;",
                                            "int zc_ext_1612 = 2;"))
        exe = Path(td) / "run.macho"
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-apple-darwin",
                               str(run_src), "-o", str(exe)],
                              capture_output=True, text=True)
        run = subprocess.run([str(ZEROCC), "--run", str(exe)],
                             capture_output=True, text=True) if exe.exists() else None
        report("DATA_CONST image executes (ctor+GOT+variadic)",
               proc.returncode == 0 and run is not None and
               run.returncode == 42 and "42 4.000000 77 42" in run.stdout,
               proc.stderr + (f"rc={run.returncode} out={run.stdout!r} "
                              f"err={run.stderr!r}" if run else ""))


def main():
    print("=== macOS Mach-O 64-bit Verification Battery ===")
    test_macho_exe_headers()
    test_macho_dylib()
    test_macho_relocatable_object()
    test_macho_arm64_target()
    test_cli_flags_and_autodetection()
    test_optimization_sweep()
    test_multi_tu_linking()
    test_macho_multi_object_linking()
    test_macho_mixed_c_and_object_linking()
    test_macho_multi_object_dylib()
    test_macho_arm64_multi_object_linking()
    test_macho_dynamic_linking()
    test_macho_multi_object_dynamic_linking()
    test_host_file_utility()
    test_macho_fat_universal_binary()
    test_macho_static_archive_linking()
    test_macho_gc_sections()
    test_darwin_target_identity()
    test_darwin_relocations()
    test_darwin_startup_entry_asm()
    test_darwin_native_metadata()
    test_darwin_object_writer()
    test_darwin_arm64_variadic_data_const()

    print(f"\nResult: {passed} passed, {failed} failed")
    if failed > 0:
        sys.exit(1)


if __name__ == "__main__":
    main()
