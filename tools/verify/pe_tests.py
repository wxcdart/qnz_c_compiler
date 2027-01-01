#!/usr/bin/env python3
"""
tools/verify/pe_tests.py — Windows PE/COFF Verification Battery (Sprint 246).

Validates native Windows PE32+ (x86-64) executable (.exe) and relocatable
COFF object (.obj) generation:
- MS-DOS header ("MZ"), stub ("This program cannot be run in DOS mode"), PE signature ("PE\\0\\0")
- COFF File Header (IMAGE_FILE_MACHINE_AMD64 = 0x8664)
- PE32+ Optional Header 64 (magic = 0x020B, subsystem = CUI, image_base = 0x140000000)
- Section tables (.text, .rdata, .data, .idata)
- KERNEL32.dll import table (ExitProcess)
- Relocatable COFF object (.obj) sections, symbols, and relocations
- Host binutils objdump inspection (pei-x86-64, pe-x86-64)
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


def report(name, ok, detail=""):
    global passed, failed
    if ok:
        passed += 1
        print(f"  [PASS] {name}")
    else:
        failed += 1
        print(f"  [FAIL] {name}: {detail}")


def test_pe_exe_headers():
    """Verify raw PE32+ header layout and fields."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "test.c"
        exe = Path(td) / "test.exe"
        src.write_text("int main(void) { return 42; }\n")

        cmd = [str(ZEROCC), str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        if proc.returncode != 0:
            report("PE32+ .exe compilation", False, f"zerocc failed: {proc.stderr}")
            return

        report("PE32+ .exe compilation", True)

        data = exe.read_bytes()
        # 1. DOS Header
        if len(data) < 64:
            report("DOS header size", False, "file too small")
            return
        e_magic, = struct.unpack_from("<H", data, 0)
        e_lfanew, = struct.unpack_from("<I", data, 60)
        report("DOS magic 'MZ' (0x5A4D)", e_magic == 0x5A4D, f"got 0x{e_magic:04X}")
        report("DOS e_lfanew offset", e_lfanew >= 64, f"got {e_lfanew}")

        # 2. PE Signature
        pe_sig, = struct.unpack_from("<I", data, e_lfanew)
        report("PE signature 'PE\\0\\0' (0x00004550)", pe_sig == 0x00004550, f"got 0x{pe_sig:08X}")

        # 3. COFF File Header
        coff_offset = e_lfanew + 4
        machine, num_sec, time_stamp, ptr_sym, num_sym, opt_size, charact = struct.unpack_from(
            "<HHIIIHH", data, coff_offset
        )
        report("COFF Machine AMD64 (0x8664)", machine == 0x8664, f"got 0x{machine:04X}")
        report("COFF section count == 6", num_sec == 6, f"got {num_sec}")
        report("COFF optional header size == 240", opt_size == 240, f"got {opt_size}")

        # 4. Optional Header 64
        opt_offset = coff_offset + 20
        magic, major_link, minor_link, code_sz, init_sz, uninit_sz, entry_rva, base_code = struct.unpack_from(
            "<HBBIIIII", data, opt_offset
        )
        report("PE32+ Magic (0x020B)", magic == 0x020B, f"got 0x{magic:04X}")
        report("Entry point RVA == 0x1000", entry_rva == 0x1000, f"got 0x{entry_rva:08X}")

        img_base, sec_align, file_align = struct.unpack_from("<QII", data, opt_offset + 24)
        report("ImageBase == 0x140000000", img_base == 0x140000000, f"got 0x{img_base:016X}")
        report("SectionAlignment == 0x1000", sec_align == 0x1000, f"got 0x{sec_align:X}")
        report("FileAlignment == 0x200", file_align == 0x200, f"got 0x{file_align:X}")

        subsys, = struct.unpack_from("<H", data, opt_offset + 68)
        report("Subsystem Windows CUI (3)", subsys == 3, f"got {subsys}")

        # 5. Section Headers
        sec_offset = opt_offset + opt_size
        names = []
        for i in range(num_sec):
            name_raw = data[sec_offset + i * 40 : sec_offset + i * 40 + 8]
            name = name_raw.split(b"\x00")[0].decode("ascii", errors="ignore")
            names.append(name)

        report("Section names [.text, .rdata, .data, .pdata, .xdata, .idata]",
               names == [".text", ".rdata", ".data", ".pdata", ".xdata", ".idata"],
               f"got {names}")

        # 6. IDATA Import table check
        idata_raw = data[data.find(b"KERNEL32.dll") :]
        report("Imports KERNEL32.dll", len(idata_raw) > 0)
        report("Imports ExitProcess", b"ExitProcess" in data)


def test_objdump_inspection():
    """Verify that host binutils objdump parses the emitted PE32+ and COFF files."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "hello.c"
        exe = Path(td) / "hello.exe"
        obj = Path(td) / "hello.obj"

        src.write_text("""
        int global_var = 123;
        const char *msg = "Windows PE/COFF test";
        int get_val(void) { return global_var; }
        int main(void) {
            return get_val() + (int)msg[0];
        }
        """)

        # 1. Compile to PE32+ executable
        cmd_exe = [str(ZEROCC), str(src), "-o", str(exe)]
        proc = subprocess.run(cmd_exe, capture_output=True, text=True)
        report("Compile hello.c to hello.exe", proc.returncode == 0, proc.stderr)

        # Inspect with objdump -p (private headers)
        dump_p = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("objdump -p recognises pei-x86-64",
               dump_p.returncode == 0 and "pei-x86-64" in dump_p.stdout,
               dump_p.stderr[:200])

        # Inspect disassembly of entry point
        dump_d = subprocess.run(["objdump", "-d", str(exe)], capture_output=True, text=True)
        report("objdump -d disassembles CRT entry stub",
               dump_d.returncode == 0 and "sub" in dump_d.stdout and "call" in dump_d.stdout,
               dump_d.stderr[:200])

        # 2. Compile to relocatable COFF object (.obj)
        cmd_obj = [str(ZEROCC), "-c", str(src), "-o", str(obj)]
        proc_obj = subprocess.run(cmd_obj, capture_output=True, text=True)
        report("Compile hello.c to hello.obj (-c)", proc_obj.returncode == 0, proc_obj.stderr)

        # Inspect with objdump -x (all headers, symbols)
        dump_x = subprocess.run(["objdump", "-x", str(obj)], capture_output=True, text=True)
        report("objdump -x recognises pe-x86-64 COFF object",
               dump_x.returncode == 0 and "pe-x86-64" in dump_x.stdout,
               dump_x.stderr[:200])
        report("objdump -x contains symbol table",
               "SYMBOL TABLE" in dump_x.stdout and "main" in dump_x.stdout,
               dump_x.stdout[:300])

        # Inspect relocations with objdump -r
        dump_r = subprocess.run(["objdump", "-r", str(obj)], capture_output=True, text=True)
        report("objdump -r contains COFF relocations",
               dump_r.returncode == 0 and "RELOCATION RECORDS" in dump_r.stdout,
               dump_r.stdout[:300])


def test_cli_flags():
    """Verify --pe, -mpe, and --target=x86_64-w64-mingw32 driver options."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "test.c"
        src.write_text("int main(void) { return 0; }\n")

        # --pe flag with default output
        out1 = Path(td) / "out1.exe"
        cmd1 = [str(ZEROCC), "--pe", str(src), "-o", str(out1)]
        proc1 = subprocess.run(cmd1, capture_output=True, text=True)
        report("CLI --pe flag generates valid PE",
               proc1.returncode == 0 and out1.exists() and out1.read_bytes()[:2] == b"MZ",
               proc1.stderr)

        # -mpe flag
        out2 = Path(td) / "out2.exe"
        cmd2 = [str(ZEROCC), "-mpe", str(src), "-o", str(out2)]
        proc2 = subprocess.run(cmd2, capture_output=True, text=True)
        report("CLI -mpe flag generates valid PE",
               proc2.returncode == 0 and out2.exists() and out2.read_bytes()[:2] == b"MZ",
               proc2.stderr)

        # --target=x86_64-w64-mingw32
        out3 = Path(td) / "out3.exe"
        cmd3 = [str(ZEROCC), "--target=x86_64-w64-mingw32", str(src), "-o", str(out3)]
        proc3 = subprocess.run(cmd3, capture_output=True, text=True)
        report("CLI --target=x86_64-w64-mingw32 generates valid PE",
               proc3.returncode == 0 and out3.exists() and out3.read_bytes()[:2] == b"MZ",
               proc3.stderr)

        # --target=pe-x86-64
        out4 = Path(td) / "out4.exe"
        cmd4 = [str(ZEROCC), "--target=pe-x86-64", str(src), "-o", str(out4)]
        proc4 = subprocess.run(cmd4, capture_output=True, text=True)
        report("CLI --target=pe-x86-64 generates valid PE",
               proc4.returncode == 0 and out4.exists() and out4.read_bytes()[:2] == b"MZ",
               proc4.stderr)


def test_optimization_sweep():
    """Verify PE generation across optimization levels -O0 to -O3."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "opt.c"
        src.write_text("""
        static int helper(int a, int b) {
            int sum = 0;
            for (int i = a; i <= b; i++) sum += i;
            return sum;
        }
        int main(void) {
            return helper(1, 10);
        }
        """)

        for opt in ["-O0", "-O1", "-O2", "-O3"]:
            exe = Path(td) / f"opt{opt}.exe"
            cmd = [str(ZEROCC), opt, str(src), "-o", str(exe)]
            proc = subprocess.run(cmd, capture_output=True, text=True)
            ok = proc.returncode == 0 and exe.exists() and exe.read_bytes()[:2] == b"MZ"
            report(f"PE32+ compilation at {opt}", ok, proc.stderr)


def test_dll_exports_and_headers():
    """Verify Windows DLL (.dll) emission with .edata export table (Sprint 249)."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "math.c"
        dll = Path(td) / "math.dll"
        src.write_text("""
        int add(int a, int b) { return a + b; }
        int mul(int a, int b) { return a * b; }
        """)

        cmd = [str(ZEROCC), "-shared", str(src), "-o", str(dll)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("DLL compilation with -shared", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = dll.read_bytes()
        e_lfanew, = struct.unpack_from("<I", data, 60)
        coff_offset = e_lfanew + 4
        machine, num_sec, _, _, _, opt_size, charact = struct.unpack_from("<HHIIIHH", data, coff_offset)

        report("DLL IMAGE_FILE_DLL characteristic (0x2000)", bool(charact & 0x2000), f"charact=0x{charact:04X}")
        report("DLL section count == 7 (with .edata)", num_sec == 7, f"got {num_sec}")

        # Section headers inspection
        sec_offset = coff_offset + 20 + opt_size
        names = []
        for i in range(num_sec):
            name_raw = data[sec_offset + i * 40 : sec_offset + i * 40 + 8]
            names.append(name_raw.split(b"\x00")[0].decode("ascii", errors="ignore"))
        report("Section table contains .edata", ".edata" in names, f"sections={names}")

        # Private headers via objdump -p
        dump_p = subprocess.run(["objdump", "-p", str(dll)], capture_output=True, text=True)
        report("objdump -p recognizes DLL export table",
               "The Export Tables" in dump_p.stdout and "math.dll" in dump_p.stdout,
               dump_p.stdout[:300])
        report("Export table contains 'add' and 'mul'",
               "add" in dump_p.stdout and "mul" in dump_p.stdout,
               dump_p.stdout[:300])


def test_gui_subsystem():
    """Verify -mwindows GUI subsystem flag and WinMain entry point (Sprint 249)."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "gui.c"
        exe = Path(td) / "gui.exe"
        src.write_text("""
        int WinMain(void) {
            return 77;
        }
        """)

        cmd = [str(ZEROCC), "-mwindows", str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("GUI executable compilation (-mwindows)", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        data = exe.read_bytes()
        e_lfanew, = struct.unpack_from("<I", data, 60)
        opt_offset = e_lfanew + 4 + 20
        subsys, = struct.unpack_from("<H", data, opt_offset + 68)
        report("Subsystem Windows GUI == 2", subsys == 2, f"got {subsys}")

        dump_d = subprocess.run(["objdump", "-d", str(exe)], capture_output=True, text=True)
        report("CRT stub disassembles and invokes WinMain",
               dump_d.returncode == 0 and "call" in dump_d.stdout,
               dump_d.stderr[:200])


def test_multi_dll_ucrt_imports():
    """Verify multi-DLL import routing (KERNEL32.dll + ucrtbase.dll) and IAT thunks (Sprints 249, 1586)."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "app.c"
        exe = Path(td) / "app.exe"
        src.write_text("""
        extern int puts(const char *);
        extern void *malloc(unsigned long);
        extern void free(void *);
        int main(void) {
            puts("Hello Windows PE");
            void *p = malloc(64);
            free(p);
            return 0;
        }
        """)

        cmd = [str(ZEROCC), str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Multi-DLL app compilation with CRT calls", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        dump_p = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("Imports KERNEL32.dll (ExitProcess)",
               "KERNEL32.dll" in dump_p.stdout and "ExitProcess" in dump_p.stdout,
               dump_p.stdout[:300])
        report("Imports ucrtbase.dll (puts, malloc, free), no msvcrt.dll",
               "ucrtbase.dll" in dump_p.stdout and "msvcrt.dll" not in dump_p.stdout
               and "puts" in dump_p.stdout and "malloc" in dump_p.stdout,
               dump_p.stdout[:300])

        dump_d = subprocess.run(["objdump", "-d", str(exe)], capture_output=True, text=True)
        report("Disassembly contains IAT indirect jump thunks",
               "jmp" in dump_d.stdout and "(%rip)" in dump_d.stdout,
               dump_d.stdout[:300])


def test_multi_tu_source_linking():
    """Verify multi-TU compilation and native PE linking from multiple .c sources (Sprint 259)."""
    with tempfile.TemporaryDirectory() as td:
        src1 = Path(td) / "main.c"
        src2 = Path(td) / "helper.c"
        exe = Path(td) / "multi.exe"

        src1.write_text("""
        extern int helper(int);
        extern int g_shared_var;
        int main(void) {
            return helper(g_shared_var);
        }
        """)

        src2.write_text("""
        int g_shared_var = 40;
        int helper(int a) {
            return a + 2;
        }
        """)

        cmd = [str(ZEROCC), "-mpe", str(src1), str(src2), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Multi-TU .c source compilation and linking (-mpe)", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        report("Multi-TU executable generated with MZ magic",
               exe.exists() and exe.read_bytes()[:2] == b"MZ")

        dump_p = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("Multi-TU pei-x86-64 recognized by objdump",
               dump_p.returncode == 0 and "pei-x86-64" in dump_p.stdout,
               dump_p.stderr[:200])

        dump_d = subprocess.run(["objdump", "-d", str(exe)], capture_output=True, text=True)
        report("Multi-TU binary disassembles cleanly",
               dump_d.returncode == 0 and "call" in dump_d.stdout,
               dump_d.stderr[:200])


def test_multi_tu_obj_linking():
    """Verify separate compilation to COFF .obj and subsequent PE multi-object linking (Sprint 259)."""
    with tempfile.TemporaryDirectory() as td:
        src1 = Path(td) / "part1.c"
        src2 = Path(td) / "part2.c"
        obj1 = Path(td) / "part1.obj"
        obj2 = Path(td) / "part2.obj"
        exe = Path(td) / "app.exe"

        src1.write_text("""
        extern int compute(int x, int y);
        extern const char *get_greeting(void);
        int main(void) {
            const char *msg = get_greeting();
            return compute(10, 20) + (int)msg[0];
        }
        """)

        src2.write_text("""
        static const char message[] = "Hello Multi-TU COFF";
        const char *get_greeting(void) {
            return message;
        }
        int compute(int x, int y) {
            return x * y + 5;
        }
        """)

        # Compile part1.c -> part1.obj
        cmd1 = [str(ZEROCC), "-mpe", "-c", str(src1), "-o", str(obj1)]
        proc1 = subprocess.run(cmd1, capture_output=True, text=True)
        report("Compile part1.c to part1.obj", proc1.returncode == 0, proc1.stderr)

        # Compile part2.c -> part2.obj
        cmd2 = [str(ZEROCC), "-mpe", "-c", str(src2), "-o", str(obj2)]
        proc2 = subprocess.run(cmd2, capture_output=True, text=True)
        report("Compile part2.c to part2.obj", proc2.returncode == 0, proc2.stderr)

        # Verify .obj inspection with objdump
        dump_x1 = subprocess.run(["objdump", "-x", str(obj1)], capture_output=True, text=True)
        dump_x2 = subprocess.run(["objdump", "-x", str(obj2)], capture_output=True, text=True)
        report("part1.obj has COFF symbol table", "SYMBOL TABLE" in dump_x1.stdout)
        report("part2.obj has COFF symbol table", "SYMBOL TABLE" in dump_x2.stdout)

        # Link part1.obj + part2.obj -> app.exe
        cmd_link = [str(ZEROCC), "-mpe", str(obj1), str(obj2), "-o", str(exe)]
        proc_link = subprocess.run(cmd_link, capture_output=True, text=True)
        report("Link part1.obj + part2.obj to app.exe", proc_link.returncode == 0, proc_link.stderr)
        if proc_link.returncode != 0:
            return

        report("Linked app.exe has MZ magic and size > 1KB",
               exe.exists() and exe.stat().st_size > 1024 and exe.read_bytes()[:2] == b"MZ")

        dump_p = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("Linked app.exe imports KERNEL32.dll ExitProcess",
               "KERNEL32.dll" in dump_p.stdout and "ExitProcess" in dump_p.stdout,
               dump_p.stdout[:300])


def test_mixed_c_and_obj_linking():
    """Verify mixed compilation and linking (.c + .obj) in a single driver invocation (Sprint 259)."""
    with tempfile.TemporaryDirectory() as td:
        src1 = Path(td) / "driver.c"
        src2 = Path(td) / "module.c"
        obj2 = Path(td) / "module.obj"
        exe = Path(td) / "mixed.exe"

        src1.write_text("""
        extern int module_fn(void);
        int main(void) {
            return module_fn();
        }
        """)

        src2.write_text("""
        int module_fn(void) {
            return 99;
        }
        """)

        # Compile module.c to module.obj
        cmd_obj = [str(ZEROCC), "-mpe", "-c", str(src2), "-o", str(obj2)]
        proc_obj = subprocess.run(cmd_obj, capture_output=True, text=True)
        report("Compile module.c to module.obj", proc_obj.returncode == 0, proc_obj.stderr)

        # Compile driver.c + module.obj in one step
        cmd_mixed = [str(ZEROCC), "-mpe", str(src1), str(obj2), "-o", str(exe)]
        proc_mixed = subprocess.run(cmd_mixed, capture_output=True, text=True)
        report("Mixed .c and .obj linking in single invocation", proc_mixed.returncode == 0, proc_mixed.stderr)
        if proc_mixed.returncode != 0:
            return

        report("Mixed .exe has MZ header",
               exe.exists() and exe.read_bytes()[:2] == b"MZ")


def test_pe_dllimport_dllexport():
    """Verify __declspec(dllexport) and __declspec(dllimport) handling."""
    with tempfile.TemporaryDirectory() as td:
        lib_c = Path(td) / "lib.c"
        lib_dll = Path(td) / "lib.dll"
        app_c = Path(td) / "app.c"
        app_exe = Path(td) / "app.exe"

        lib_c.write_text("""
        __declspec(dllexport) int export_var = 123;
        __declspec(dllexport) int export_func(int x) {
            return x + 5;
        }
        """)

        cmd_dll = [str(ZEROCC), "-shared", "-mpe", str(lib_c), "-o", str(lib_dll)]
        proc_dll = subprocess.run(cmd_dll, capture_output=True, text=True)
        report("Compile DLL with __declspec(dllexport)", proc_dll.returncode == 0, proc_dll.stderr)

        if lib_dll.exists():
            proc_dump = subprocess.run(["objdump", "-p", str(lib_dll)], capture_output=True, text=True)
            report("Export table contains export_func", "export_func" in proc_dump.stdout)
            report("Export table contains export_var", "export_var" in proc_dump.stdout)

        app_c.write_text("""
        __declspec(dllimport) extern int export_var;
        __declspec(dllimport) int export_func(int x);
        int main(void) {
            return export_func(10);
        }
        """)

        cmd_app = [str(ZEROCC), "-mpe", str(app_c), "-o", str(app_exe)]
        proc_app = subprocess.run(cmd_app, capture_output=True, text=True)
        report("Compile app with __declspec(dllimport)", proc_app.returncode == 0, proc_app.stderr)
        if app_exe.exists():
            proc_app_dump = subprocess.run(["objdump", "-p", str(app_exe)], capture_output=True, text=True)
            report("Import table contains export_func", "export_func" in proc_app_dump.stdout)


def test_pe_seh_unwind_tables():
    """Verify Windows x64 SEH .pdata and .xdata unwind table generation (Sprint 274)."""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "seh.c"
        exe = Path(td) / "seh.exe"

        src.write_text("""
        int helper_frameless(int a) {
            return a + 5;
        }

        int helper_alloc(int x) {
            char buf[64];
            buf[0] = (char)x;
            return buf[0] * 2;
        }

        int main(void) {
            return helper_frameless(10) + helper_alloc(20);
        }
        """)

        # Sprint 1360: unwind tables are the PE default and can be refused.
        for flags, want in (([], True), (["-fno-unwind-tables"], False),
                            (["-fno-exceptions"], True), (["-fno-seh"], False)):
            proc = subprocess.run([str(ZEROCC), "-mpe", *flags, str(src), "-o", str(exe)],
                                  capture_output=True, text=True)
            got = proc.returncode == 0 and b".pdata" in exe.read_bytes()[:1024]
            report(f"PE .pdata with {flags or 'default flags'} == {want}",
                   proc.returncode == 0 and got == want, proc.stderr[:200])

        # 1. Compile with -fseh
        cmd = [str(ZEROCC), "-mpe", "-fseh", str(src), "-o", str(exe)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        report("Compile PE with -fseh", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return

        # 2. Inspect with objdump -p (private headers)
        dump_p = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("objdump -p recognizes Exception Directory [.pdata]",
               dump_p.returncode == 0 and "Exception Directory [.pdata]" in dump_p.stdout,
               dump_p.stderr[:200])
        report("objdump -p parses Function Table (.pdata contents)",
               "The Function Table (interpreted .pdata section contents)" in dump_p.stdout)
        # Binutils 2.38 can mis-decode valid .xdata. Compare its actual bytes
        # against instruction effects, not an objdump version's wording.
        from tools.verify.pe_unwind_prologue import compare
        errors = compare(exe, "objdump")
        report(".xdata describes the emitted prologues", not errors, "; ".join(errors))

        # 3. Parse PE file raw headers
        data = exe.read_bytes()
        e_lfanew, = struct.unpack_from("<I", data, 60)
        coff_offset = e_lfanew + 4
        machine, num_sec, _, _, _, opt_size, _ = struct.unpack_from("<HHIIIHH", data, coff_offset)
        report("COFF section count == 6 (with .pdata and .xdata)", num_sec == 6, f"got {num_sec}")

        opt_offset = coff_offset + 20
        # Exception Directory is entry 3 (at offset 112 in DataDirectory array)
        data_dirs_off = opt_offset + 112
        exc_rva, exc_sz = struct.unpack_from("<II", data, data_dirs_off + 3 * 8)
        report("Exception Directory RVA > 0", exc_rva > 0, f"got 0x{exc_rva:08X}")
        report("Exception Directory size == 36 (3 functions x 12 bytes)", exc_sz == 36, f"got {exc_sz}")

        # Parse sections
        sec_offset = opt_offset + opt_size
        sec_map = {}
        for i in range(num_sec):
            name_raw = data[sec_offset + i * 40 : sec_offset + i * 40 + 8]
            name = name_raw.split(b"\x00")[0].decode("ascii", errors="ignore")
            vsz, vrva, rsz, roff = struct.unpack_from("<IIII", data, sec_offset + i * 40 + 8)
            sec_map[name] = {"vsz": vsz, "rva": vrva, "rsz": rsz, "roff": roff}

        report(".pdata and .xdata sections present",
               ".pdata" in sec_map and ".xdata" in sec_map)
        report(".pdata section matches Exception Directory RVA",
               sec_map[".pdata"]["rva"] == exc_rva)

        # Check .pdata sorted order
        pdata_off = sec_map[".pdata"]["roff"]
        num_rf = exc_sz // 12
        last_begin = 0
        sorted_ok = True
        for i in range(num_rf):
            b_rva, e_rva, u_rva = struct.unpack_from("<III", data, pdata_off + i * 12)
            if b_rva <= last_begin or e_rva <= b_rva:
                sorted_ok = False
            last_begin = b_rva
            # Unwind info RVA must be within .xdata
            xdata_rva = sec_map[".xdata"]["rva"]
            xdata_sz = sec_map[".xdata"]["vsz"]
            if not (xdata_rva <= u_rva < xdata_rva + sec_map[".xdata"]["rsz"]):
                sorted_ok = False

        report(".pdata entries sorted and reference valid .xdata RVAs", sorted_ok)



def parse_coff_obj(path):
    """Sections, symbols and relocations of a COFF relocatable object."""
    data = Path(path).read_bytes()
    machine, num_sec, _, ptr_sym, num_sym, opt_size, _ = struct.unpack_from(
        "<HHIIIHH", data, 0)
    sections = []
    for i in range(num_sec):
        off = 20 + opt_size + i * 40
        name = data[off:off + 8].split(b"\x00")[0].decode("ascii", errors="ignore")
        vsz, vrva, rsz, roff, rel_off, _, nrel, _, chars = struct.unpack_from(
            "<IIIIIIHHI", data, off + 8)
        relocs = []
        for r in range(nrel):
            va, sym_idx, rtype = struct.unpack_from("<IIH", data, rel_off + r * 10)
            relocs.append({"offset": va, "symbol": sym_idx, "type": rtype})
        sections.append({"name": name, "size": rsz, "raw_off": roff,
                         "relocs": relocs, "chars": chars})
    strtab_off = ptr_sym + num_sym * 18
    symbols = []
    for i in range(num_sym):
        off = ptr_sym + i * 18
        zeroes, str_off = struct.unpack_from("<II", data, off)
        if zeroes == 0:
            end = data.index(b"\x00", strtab_off + str_off)
            name = data[strtab_off + str_off:end].decode("ascii", errors="ignore")
        else:
            name = data[off:off + 8].split(b"\x00")[0].decode("ascii", errors="ignore")
        value, sec_num, sym_type = struct.unpack_from("<IhH", data, off + 8)
        symbols.append({"name": name, "value": value, "section": sec_num,
                        "type": sym_type, "class": data[off + 16]})
    return {"machine": machine, "sections": sections, "symbols": symbols,
            "data": data}


def parse_pe_image(path):
    """Section map, exception directory and .pdata entries of a PE image."""
    data = Path(path).read_bytes()
    e_lfanew, = struct.unpack_from("<I", data, 60)
    coff_off = e_lfanew + 4
    _, num_sec, _, _, _, opt_size, _ = struct.unpack_from("<HHIIIHH", data, coff_off)
    opt_off = coff_off + 20
    exc_rva, exc_sz = struct.unpack_from("<II", data, opt_off + 112 + 3 * 8)
    sections = {}
    order = []
    for i in range(num_sec):
        off = opt_off + opt_size + i * 40
        name = data[off:off + 8].split(b"\x00")[0].decode("ascii", errors="ignore")
        vsz, vrva, rsz, roff = struct.unpack_from("<IIII", data, off + 8)
        sections[name] = {"vsz": vsz, "rva": vrva, "rsz": rsz, "roff": roff}
        order.append(name)
    entries = []
    if ".pdata" in sections:
        base = sections[".pdata"]["roff"]
        for i in range(exc_sz // 12):
            entries.append(struct.unpack_from("<III", data, base + i * 12))
    return {"sections": sections, "order": order, "exc_rva": exc_rva,
            "exc_sz": exc_sz, "entries": entries, "data": data}


def pdata_entries_valid(img):
    """Sorted, non-overlapping, inside .text, unwind info inside .xdata."""
    text = img["sections"][".text"]
    xdata = img["sections"][".xdata"]
    prev_end = 0
    for begin, end, unwind in img["entries"]:
        if not (text["rva"] <= begin < end <= text["rva"] + text["vsz"]):
            return False
        if begin < prev_end:
            return False
        if not (xdata["rva"] <= unwind < xdata["rva"] + xdata["vsz"]):
            return False
        if unwind % 4 != 0:
            return False
        prev_end = end
    return True


def test_pe_coff_unwind_tables():
    """Sprint 1419: .pdata/.xdata in COFF -c objects and multi-file links."""
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        lib = td / "lib.c"
        main_src = td / "main.c"
        lib.write_text("""
        static int helper_static(int x) {
            char buf[48];
            buf[0] = (char)x;
            return buf[0] + 1;
        }
        int helper_alloc(int x) {
            char buf[64];
            buf[0] = (char)x;
            return helper_static(buf[0]) * 2;
        }
        int helper_frameless(int a) { return a + 5; }
        """)
        main_src.write_text("""
        int helper_alloc(int);
        int helper_frameless(int);
        int main(void) { return helper_alloc(3) + helper_frameless(4); }
        """)

        # -c default: .pdata/.xdata sections with ADDR32NB relocations.
        lib_obj = td / "lib.obj"
        proc = subprocess.run([str(ZEROCC), "-mpe", "-O0", "-c", str(lib),
                               "-o", str(lib_obj)], capture_output=True, text=True)
        report("Compile lib.c to COFF object with unwind tables",
               proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return
        obj = parse_coff_obj(lib_obj)
        sec_names = [sec["name"] for sec in obj["sections"]]
        report("COFF object sections end [.pdata, .xdata]",
               sec_names == [".text", ".data", ".rdata", ".bss", ".pdata", ".xdata"],
               f"got {sec_names}")
        by_name = {sec["name"]: sec for sec in obj["sections"]}
        text_size = by_name[".text"]["size"]
        pdata = by_name[".pdata"]
        xdata = by_name[".xdata"]
        func_syms = [sym for sym in obj["symbols"]
                     if sym["section"] == 1 and sym["type"] == 0x20]
        n_entries = pdata["size"] // 12
        report(".pdata has one entry per defined function",
               pdata["size"] % 12 == 0 and n_entries == len(func_syms) and n_entries >= 3,
               f"pdata {pdata['size']} bytes, {len(func_syms)} function symbols")
        # Each entry: begin/end addends relocated against .text, unwind
        # addend against .xdata, all IMAGE_REL_AMD64_ADDR32NB (3) so a
        # linker (GNU ld/MinGW or zerocc) can place the table.
        relocs_ok = len(pdata["relocs"]) == 3 * n_entries
        entries_ok = True
        prev_begin = -1
        for i in range(n_entries):
            begin, end, unwind = struct.unpack_from(
                "<III", obj["data"], pdata["raw_off"] + i * 12)
            if not (0 <= begin < end <= text_size and begin > prev_begin):
                entries_ok = False
            if not (0 <= unwind < xdata["size"] and unwind % 4 == 0):
                entries_ok = False
            # UNWIND_INFO version 1, no flags.
            if obj["data"][xdata["raw_off"] + unwind] != 1:
                entries_ok = False
            prev_begin = begin
            for field, want_sec in ((0, 1), (4, 1), (8, 6)):
                match = [r for r in pdata["relocs"] if r["offset"] == i * 12 + field]
                if len(match) != 1 or match[0]["type"] != 3:
                    relocs_ok = False
                elif obj["symbols"][match[0]["symbol"]]["section"] != want_sec:
                    relocs_ok = False
        report(".pdata entries sorted, in .text, unwind in .xdata", entries_ok)
        report(".pdata ADDR32NB relocs against .text/.xdata section symbols",
               relocs_ok, f"relocs={pdata['relocs']}")
        report(".pdata/.xdata are read-only initialized data, 4-byte aligned",
               all(by_name[n]["chars"] & 0x40000040 == 0x40000040 and
                   by_name[n]["chars"] & 0x00F00000 == 0x00300000
                   for n in (".pdata", ".xdata")))
        dump_r = subprocess.run(["objdump", "-r", str(lib_obj)],
                                capture_output=True, text=True)
        report("objdump -r shows .pdata ADDR32NB relocations",
               "RELOCATION RECORDS FOR [.pdata]" in dump_r.stdout and
               dump_r.stdout.count("IMAGE_REL_AMD64_ADDR32NB") == 3 * n_entries,
               dump_r.stdout[:300])

        # Opt-outs at compile time, and ELF objects stay unwind-free.
        for flags in (["-fno-seh"], ["-fno-unwind-tables"]):
            out_obj = td / "optout.obj"
            proc = subprocess.run([str(ZEROCC), "-mpe", *flags, "-c", str(lib),
                                   "-o", str(out_obj)], capture_output=True, text=True)
            names = [sec["name"] for sec in parse_coff_obj(out_obj)["sections"]] \
                if proc.returncode == 0 else []
            report(f"COFF object with {flags} has no .pdata/.xdata",
                   proc.returncode == 0 and ".pdata" not in names and
                   ".xdata" not in names, f"got {names} {proc.stderr[:200]}")
        elf_obj = td / "lib_elf.o"
        proc = subprocess.run([str(ZEROCC), "-O0", "-c", str(lib), "-o", str(elf_obj)],
                              capture_output=True, text=True)
        report("ELF -c object unchanged (no .pdata)",
               proc.returncode == 0 and elf_obj.read_bytes()[:4] == b"\x7fELF" and
               b".pdata" not in elf_obj.read_bytes()[:512], proc.stderr[:200])

        # Multi-file source link: merged, sorted, valid exception table.
        main_obj = td / "main.obj"
        subprocess.run([str(ZEROCC), "-mpe", "-O0", "-c", str(main_src),
                        "-o", str(main_obj)], check=True, capture_output=True)
        main_entries = parse_coff_obj(main_obj)["sections"][4]["size"] // 12
        total_entries = n_entries + main_entries
        for label, cmd in (
                ("multi-source", [str(ZEROCC), "-mpe", "-O0", str(main_src),
                                  str(lib), "-o", str(td / "multi.exe")]),
                ("multi-object", [str(ZEROCC), "-mpe", str(main_obj),
                                  str(lib_obj), "-o", str(td / "multi.exe")])):
            proc = subprocess.run(cmd, capture_output=True, text=True)
            img = parse_pe_image(td / "multi.exe") if proc.returncode == 0 else None
            report(f"{label} PE link carries merged .pdata/.xdata",
                   img is not None and
                   img["order"] == [".text", ".rdata", ".data", ".pdata",
                                    ".xdata", ".idata"] and
                   img["exc_rva"] == img["sections"][".pdata"]["rva"] and
                   img["exc_sz"] == 12 * total_entries and
                   len(img["entries"]) == total_entries,
                   proc.stderr[:200] if img is None else
                   f"order={img['order']} exc_sz={img['exc_sz']}")
            report(f"{label} .pdata sorted and valid",
                   img is not None and pdata_entries_valid(img))
        dump_p = subprocess.run(["objdump", "-p", str(td / "multi.exe")],
                                capture_output=True, text=True)
        report("objdump parses multi-file Function Table",
               "The Function Table (interpreted .pdata section contents)"
               in dump_p.stdout)
        from tools.verify.pe_unwind_prologue import compare
        errors = compare(td / "multi.exe", "objdump")
        report("multi-file .xdata describes the emitted prologues",
               not errors, "; ".join(errors))

        # Opt-out at link time drops the table, sources or objects alike.
        for label, cmd in (
                ("multi-source -fno-seh",
                 [str(ZEROCC), "-mpe", "-fno-seh", str(main_src), str(lib),
                  "-o", str(td / "noseh.exe")]),
                ("multi-object -fno-unwind-tables",
                 [str(ZEROCC), "-mpe", "-fno-unwind-tables", str(main_obj),
                  str(lib_obj), "-o", str(td / "noseh.exe")])):
            proc = subprocess.run(cmd, capture_output=True, text=True)
            img = parse_pe_image(td / "noseh.exe") if proc.returncode == 0 else None
            report(f"{label} has no .pdata or exception directory",
                   img is not None and ".pdata" not in img["sections"] and
                   img["exc_rva"] == 0 and img["exc_sz"] == 0,
                   proc.stderr[:200])

        # --gc-sections: a discarded unit's entries go with its text.
        dead = td / "dead.c"
        dead_obj = td / "dead.obj"
        dead.write_text("int dead_func(void) { char b[32]; b[0] = 1; return b[0]; }\n")
        subprocess.run([str(ZEROCC), "-mpe", "-O0", "-c", str(dead),
                        "-o", str(dead_obj)], check=True, capture_output=True)
        proc = subprocess.run([str(ZEROCC), "-mpe", "-Wl,--gc-sections",
                               str(main_obj), str(lib_obj), str(dead_obj),
                               "-o", str(td / "gc.exe")],
                              capture_output=True, text=True)
        img = parse_pe_image(td / "gc.exe") if proc.returncode == 0 else None
        report("--gc-sections link keeps live units' unwind entries only",
               img is not None and len(img["entries"]) == total_entries and
               pdata_entries_valid(img),
               proc.stderr[:200] if img is None else
               f"entries={len(img['entries'])} want {total_entries}")


def test_pe_static_archive_linking():
    """Verify multi-object static .a archive linking into PE32+."""
    with tempfile.TemporaryDirectory() as td:
        lib_src1 = Path(td) / "lib1.c"
        lib_src2 = Path(td) / "lib2.c"
        main_src = Path(td) / "main.c"
        lib_obj1 = Path(td) / "lib1.obj"
        lib_obj2 = Path(td) / "lib2.obj"
        archive = Path(td) / "libhelper.a"
        exe = Path(td) / "app.exe"

        lib_src1.write_text("int helper_add(int a, int b) { return a + b; }\n")
        lib_src2.write_text("int helper_mul(int a, int b) { return a * b; }\n")
        main_src.write_text(
            "int helper_add(int, int);\n"
            "int helper_mul(int, int);\n"
            "int main(void) { return helper_add(10, helper_mul(3, 4)); }\n"
        )

        r1 = subprocess.run([str(ZEROCC), "-mpe", "-c", str(lib_src1), "-o", str(lib_obj1)], capture_output=True, text=True)
        r2 = subprocess.run([str(ZEROCC), "-mpe", "-c", str(lib_src2), "-o", str(lib_obj2)], capture_output=True, text=True)
        if r1.returncode != 0 or r2.returncode != 0:
            report("PE archive member compilation", False, f"r1={r1.stderr} r2={r2.stderr}")
            return
        report("PE archive member compilation", True)

        ar_res = subprocess.run([str(ZEROCC), "--ar", "rcs", str(archive), str(lib_obj1), str(lib_obj2)], capture_output=True, text=True)
        report("Create static archive via zerocc --ar", ar_res.returncode == 0, ar_res.stderr)

        link_res = subprocess.run([str(ZEROCC), "-mpe", str(main_src), str(archive), "-o", str(exe)], capture_output=True, text=True)
        report("Link .c and .a into PE executable", link_res.returncode == 0, link_res.stderr)

        data = exe.read_bytes() if exe.exists() else b""
        report("Linked PE with archive has MZ magic", len(data) >= 2 and data[:2] == b"MZ")


def test_pe_gc_sections():
    """Verify dead section stripping (--gc-sections) and --print-gc-sections for PE."""
    with tempfile.TemporaryDirectory() as td:
        main_c = Path(td) / "main.c"
        live_c = Path(td) / "live.c"
        dead_c = Path(td) / "dead.c"
        main_obj = Path(td) / "main.obj"
        live_obj = Path(td) / "live.obj"
        dead_obj = Path(td) / "dead.obj"
        exe_nogc = Path(td) / "app_nogc.exe"
        exe_gc = Path(td) / "app_gc.exe"

        main_c.write_text("int live_func(void);\nint main(void) { return live_func(); }\n")
        live_c.write_text("int live_func(void) { return 42; }\n")
        dead_c.write_text("int unused_data[1000] = {1, 2, 3};\nint unused_func(void) { return unused_data[0]; }\n")

        subprocess.run([str(ZEROCC), "-mpe", "-c", str(main_c), "-o", str(main_obj)], check=True)
        subprocess.run([str(ZEROCC), "-mpe", "-c", str(live_c), "-o", str(live_obj)], check=True)
        subprocess.run([str(ZEROCC), "-mpe", "-c", str(dead_c), "-o", str(dead_obj)], check=True)

        # Link without gc-sections
        r_nogc = subprocess.run([str(ZEROCC), "-mpe", str(main_obj), str(live_obj), str(dead_obj), "-o", str(exe_nogc)],
                                capture_output=True, text=True)
        report("Link PE without --gc-sections", r_nogc.returncode == 0, r_nogc.stderr)

        # Link with gc-sections and print-gc-sections
        r_gc = subprocess.run([str(ZEROCC), "-mpe", "-Wl,--gc-sections", "-Wl,--print-gc-sections",
                               str(main_obj), str(live_obj), str(dead_obj), "-o", str(exe_gc)],
                              capture_output=True, text=True)
        report("Link PE with --gc-sections", r_gc.returncode == 0, r_gc.stderr)
        report("PE --print-gc-sections logs discarded dead.obj section",
               "discarding section" in r_gc.stdout and "dead.obj" in r_gc.stdout,
               f"stdout={r_gc.stdout}")

        # Size check and execution
        size_nogc = exe_nogc.stat().st_size if exe_nogc.exists() else 0
        size_gc = exe_gc.stat().st_size if exe_gc.exists() else 0
        report("PE --gc-sections strips dead sections", size_gc < size_nogc,
               f"nogc={size_nogc} bytes, gc={size_gc} bytes")

        p_run = subprocess.run([str(ZEROCC), "--run", str(exe_gc)], capture_output=True, text=True)
        report("Execute PE --gc-sections binary via foreign loader", p_run.returncode == 42,
               f"rc={p_run.returncode}, err={p_run.stderr}")


def test_pe_llp64_data_model():
    """Windows target is LLP64: 4-byte long, 2-byte wchar_t, _WIN32 (Sprint 1583)."""
    src_text = """
#include <stddef.h>
#include <wchar.h>
struct S { char c; long l; void *p; wchar_t w; long long ll; };
int main(void) {
    int bad = 0;
    if (sizeof(long) != 4) bad |= 1;
    if (sizeof(unsigned long) != 4) bad |= 2;
    if (sizeof(wchar_t) != 2) bad |= 4;
    if (sizeof(void *) != 8 || sizeof(size_t) != 8 || sizeof(ptrdiff_t) != 8) bad |= 8;
    if (sizeof(struct S) != 32 || offsetof(struct S, l) != 4 || offsetof(struct S, p) != 8) bad |= 16;
    if (sizeof(L"abc") != 8 || sizeof(L'x') != 2) bad |= 32;
    if (sizeof(1L) != 4 || sizeof(0xFFFFFFFFUL) != 4) bad |= 64;
    if (sizeof(2147483648L) != 8) bad |= 128;
    wchar_t ws[] = L"hi";
    if (ws[0] != 'h' || ws[1] != 'i' || ws[2] != 0) bad |= 256;
#ifndef _WIN32
    bad |= 512;
#endif
#ifndef _WIN64
    bad |= 1024;
#endif
#ifdef __linux__
    bad |= 2048;
#endif
#ifdef __LP64__
    bad |= 4096;
#endif
    return bad == 0 ? 42 : 1;
}
"""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "llp64.c"; exe = Path(td) / "llp64.exe"
        src.write_text(src_text)
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-w64-mingw32", str(src), "-o", str(exe)],
                              capture_output=True, text=True)
        report("LLP64 PE compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode == 0:
            run = subprocess.run([str(ZEROCC), "--run-pe", str(exe)], capture_output=True, text=True)
            report("LLP64 sizes/macros/layout via foreign loader", run.returncode == 42,
                   f"rc={run.returncode}, err={run.stderr}")
        dm = subprocess.run([str(ZEROCC), "--target=x86_64-w64-mingw32", "-E", "-dM", str(src)],
                            capture_output=True, text=True)
        report("LLP64 predefined macros",
               "#define _WIN32 1" in dm.stdout and "#define __SIZEOF_LONG__ 4" in dm.stdout
               and "#define __SIZEOF_WCHAR_T__ 2" in dm.stdout and "__LP64__" not in dm.stdout,
               dm.stdout[:300])
        # -mabi=ms on the Linux target keeps LP64.
        dm2 = subprocess.run([str(ZEROCC), "-mabi=ms", "-E", "-dM", str(src)],
                             capture_output=True, text=True)
        report("-mabi=ms keeps LP64 macros",
               "#define __SIZEOF_LONG__ 8" in dm2.stdout and "_WIN32" not in dm2.stdout,
               dm2.stdout[:300])


def test_pe_entry_argc_argv():
    """Entry stub parses GetCommandLineA into argc/argv (Sprint 1585)."""
    main_src = """
int printf(const char *, ...);
int main(int argc, char **argv) {
    printf("argc=%d", argc);
    for (int i = 0; i < argc; i++) printf(" [%s]", argv[i]);
    printf(" null=%d\n", argv[argc] == 0);
    return argc;
}
"""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "args.c"; exe = Path(td) / "args.exe"
        src.write_text(main_src)
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-w64-mingw32", str(src), "-o", str(exe)],
                              capture_output=True, text=True)
        report("argc/argv PE compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return
        dump = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("Entry stub imports GetCommandLineA", "GetCommandLineA" in dump.stdout,
               dump.stdout[:300])
        run = subprocess.run([str(ZEROCC), "--run-pe", str(exe), "--", "hello", "two words",
                              'quote"inside', "back\\slash", "", "end"],
                             capture_output=True, text=True)
        report("argc/argv via foreign loader (quotes, empty arg)",
               run.returncode == 7 and "argc=7" in run.stdout and "[hello]" in run.stdout
               and "[two words]" in run.stdout and '[quote"inside]' in run.stdout
               and "[]" in run.stdout and "null=1" in run.stdout,
               f"rc={run.returncode} out={run.stdout!r} err={run.stderr}")
        # Multi-TU link path has its own entry stub.
        src2 = Path(td) / "helper.c"; exe2 = Path(td) / "args_multi.exe"
        src.write_text("int helper(int, char **);\n"
                       "int main(int argc, char **argv) { return helper(argc, argv); }\n")
        src2.write_text(main_src.replace("int main", "int helper"))
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-w64-mingw32", str(src), str(src2),
                               "-o", str(exe2)], capture_output=True, text=True)
        report("argc/argv multi-TU PE compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode == 0:
            run = subprocess.run([str(ZEROCC), "--run-pe", str(exe2), "--", "one", "two 2"],
                                 capture_output=True, text=True)
            report("argc/argv multi-TU via foreign loader",
                   run.returncode == 3 and "argc=3" in run.stdout and "[two 2]" in run.stdout,
                   f"rc={run.returncode} out={run.stdout!r} err={run.stderr}")


def test_pe_ucrt_stdio():
    """UCRT import routing + stdio wrappers (Sprint 1586).

    ucrtbase.dll exports neither printf/scanf nor stdin/stdout/stderr;
    the virtual <stdio.h> wraps them over __stdio_common_* and
    __acrt_iob_func, and <stdarg.h> va_list is the ms_abi cursor.
    """
    src_text = """
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
static double vsum(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, double);
    va_end(ap);
    return s;
}
int main(int argc, char **argv) {
    char buf[64];
    int n = snprintf(buf, sizeof buf, "argc=%d arg1=%s", argc, argc > 1 ? argv[1] : "-");
    printf("%s n=%d\n", buf, n);
    fprintf(stderr, "err %d %f\n", 42, 1.5);
    int x = 0; double d = 0;
    int r = sscanf("17 2.5", "%d %lf", &x, &d);
    printf("scan r=%d x=%d d=%f len=%d vsum=%f\n", r, x, d, (int)strlen(buf), vsum(3, 1.0, 2.0, 3.5));
    void *p = malloc(32); free(p);
    puts("done");
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "ucrt.c"; exe = Path(td) / "ucrt.exe"
        src.write_text(src_text)
        proc = subprocess.run([str(ZEROCC), "--target=x86_64-w64-mingw32", str(src), "-o", str(exe)],
                              capture_output=True, text=True)
        report("UCRT stdio PE compilation", proc.returncode == 0, proc.stderr)
        if proc.returncode != 0:
            return
        dump = subprocess.run(["objdump", "-p", str(exe)], capture_output=True, text=True)
        report("Imports ucrtbase.dll, no msvcrt.dll",
               "ucrtbase.dll" in dump.stdout and "msvcrt.dll" not in dump.stdout,
               dump.stdout[:400])
        report("Imports __stdio_common_vfprintf + __acrt_iob_func",
               "__stdio_common_vfprintf" in dump.stdout and "__acrt_iob_func" in dump.stdout,
               dump.stdout[:400])
        run = subprocess.run([str(ZEROCC), "--run-pe", str(exe), "--", "hello"],
                             capture_output=True, text=True)
        report("UCRT stdio via foreign loader (printf/scanf/%f/va_arg)",
               run.returncode == 0 and "argc=2 arg1=hello n=17" in run.stdout
               and "scan r=2 x=17 d=2.500000 len=17 vsum=6.500000" in run.stdout
               and "done" in run.stdout and "err 42 1.500000" in run.stderr,
               f"rc={run.returncode} out={run.stdout!r} err={run.stderr!r}")


def main():
    if not ZEROCC.exists():
        print(f"Error: {ZEROCC} not found. Run make first.", file=sys.stderr)
        sys.exit(1)

    print("=== ZeroCC Windows PE/COFF Verification Battery ===")
    test_pe_exe_headers()
    test_objdump_inspection()
    test_cli_flags()
    test_optimization_sweep()
    test_dll_exports_and_headers()
    test_gui_subsystem()
    test_multi_dll_ucrt_imports()
    test_multi_tu_source_linking()
    test_multi_tu_obj_linking()
    test_mixed_c_and_obj_linking()
    test_pe_dllimport_dllexport()
    test_pe_seh_unwind_tables()
    test_pe_coff_unwind_tables()
    proc = subprocess.run([sys.executable, str(ROOT / "tools/verify/pe_unwind_prologue.py"),
                           "--zerocc", str(ZEROCC), "--run-rc", "155",
                           str(ROOT / "test/abi_interop/win64_unwind/prologue.c")],
                          text=True, capture_output=True)
    report("Win64 prologue matrix matches unwind metadata", proc.returncode == 0,
           (proc.stdout + proc.stderr).strip())
    test_pe_static_archive_linking()
    test_pe_gc_sections()
    test_pe_llp64_data_model()
    test_pe_entry_argc_argv()
    test_pe_ucrt_stdio()

    total = passed + failed
    print(f"\nResults: {passed}/{total} passed, {failed} failed.")
    sys.exit(0 if failed == 0 else 1)


if __name__ == "__main__":
    main()
