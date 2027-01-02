#!/usr/bin/env python3
"""baremetal_test.py - Verification suite for ZeroCC baremetal CPU support.

Tests:
1. Linker script parsing (MEMORY regions with ORIGIN/LENGTH, ENTRY, stack_top)
2. LMA vs VMA separation in ELF Program Headers (PT_LOAD)
3. Boundary symbols (_sidata, _sdata, _edata, _sbss, _ebss, _stack_top)
4. Freestanding macros (__STDC_HOSTED__=0, __BAREMETAL__=1, undef __linux__)
5. Memory region capacity overflow error reporting
6. Multi-ISA baremetal support (x86-64, aarch64, aarch32, riscv32, riscv64)
"""

import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = Path(find_repo_root())
ZEROCC = ROOT / "build" / "bin" / "zerocc"

def parse_elf(path):
    with open(path, "rb") as f:
        data = f.read()

    assert data[:4] == b"\x7fELF", "Not an ELF file"
    is_32 = data[4] == 1

    if is_32:
        (e_type, e_machine, e_version, e_entry, e_phoff, e_shoff,
         e_flags, e_ehsize, e_phentsize, e_phnum,
         e_shentsize, e_shnum, e_shstrndx) = struct.unpack_from("<HHIIIIIHHHHHH", data, 16)
    else:
        (e_type, e_machine, e_version, e_entry, e_phoff, e_shoff,
         e_flags, e_ehsize, e_phentsize, e_phnum,
         e_shentsize, e_shnum, e_shstrndx) = struct.unpack_from("<HHIQQQIHHHHHH", data, 16)

    phdrs = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        if is_32:
            p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align = struct.unpack_from("<IIIIIIII", data, off)
        else:
            p_type, p_flags, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = struct.unpack_from("<IIQQQQQQ", data, off)
        phdrs.append({
            "type": p_type,
            "flags": p_flags,
            "offset": p_offset,
            "vaddr": p_vaddr,
            "paddr": p_paddr,
            "filesz": p_filesz,
            "memsz": p_memsz,
            "align": p_align
        })

    # Read section headers
    shdrs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        if is_32:
            sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize = struct.unpack_from("<IIIIIIIIII", data, off)
        else:
            sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize = struct.unpack_from("<IIQQQQIIQQ", data, off)
        shdrs.append({
            "name_idx": sh_name,
            "type": sh_type,
            "flags": sh_flags,
            "addr": sh_addr,
            "offset": sh_offset,
            "size": sh_size,
            "link": sh_link,
            "info": sh_info,
            "entsize": sh_entsize
        })

    # Get section names from shstrtab
    shstrtab = b""
    if e_shstrndx < len(shdrs):
        s = shdrs[e_shstrndx]
        shstrtab = data[s["offset"]:s["offset"] + s["size"]]

    for s in shdrs:
        name_end = shstrtab.find(b"\0", s["name_idx"])
        s["name"] = shstrtab[s["name_idx"]:name_end].decode("ascii", errors="replace") if name_end >= 0 else ""

    # Find symtab & strtab
    syms = {}
    symtab_sec = next((s for s in shdrs if s["type"] == 2), None) # SHT_SYMTAB
    if symtab_sec:
        strtab_sec = shdrs[symtab_sec["link"]]
        strtab = data[strtab_sec["offset"]:strtab_sec["offset"] + strtab_sec["size"]]
        sym_entsize = symtab_sec["entsize"]
        sym_count = symtab_sec["size"] // sym_entsize
        for i in range(sym_count):
            off = symtab_sec["offset"] + i * sym_entsize
            if is_32:
                st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from("<IIIBBH", data, off)
            else:
                st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", data, off)
            st_type = st_info & 0xf
            if st_type == 3: # SHT_SECTION / STT_SECTION
                continue
            name_end = strtab.find(b"\0", st_name)
            sym_name = strtab[st_name:name_end].decode("ascii", errors="replace") if name_end >= 0 else ""
            if sym_name:
                syms[sym_name] = {"value": st_value, "size": st_size, "shndx": st_shndx, "other": st_other}

    return {
        "is_32": is_32,
        "entry": e_entry,
        "phdrs": phdrs,
        "shdrs": shdrs,
        "syms": syms
    }

def test_baremetal_pipeline(isa):
    test_src = ROOT / "test" / "baremetal" / "test_baremetal.c"
    ld_script = ROOT / "test" / "baremetal" / "flash_ram.ld"

    with tempfile.TemporaryDirectory() as tmpdir:
        out_elf = Path(tmpdir) / f"baremetal_{isa}.elf"
        cmd = [
            str(ZEROCC),
            str(test_src),
            "--target", isa,
            "-T", str(ld_script),
            "-o", str(out_elf)
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed for {isa}: {res.stderr}\n{res.stdout}"
        assert out_elf.exists(), f"Output binary {out_elf} not found"

        elf = parse_elf(out_elf)

        # 1. Check entry point
        assert "Reset_Handler" in elf["syms"], f"Reset_Handler not in symtab for {isa}"
        reset_addr = elf["syms"]["Reset_Handler"]["value"]
        assert elf["entry"] == reset_addr, f"ELF entry 0x{elf['entry']:x} != Reset_Handler 0x{reset_addr:x} on {isa}"
        assert 0x08000000 <= elf["entry"] < 0x08000000 + 128 * 1024, f"Entry 0x{elf['entry']:x} not in Flash region on {isa}"

        # 2. Check PT_LOAD segments: RX (Flash) and RW (RAM with Flash LMA)
        pt_loads = [p for p in elf["phdrs"] if p["type"] == 1]
        assert len(pt_loads) >= 2, f"Expected at least 2 PT_LOAD segments on {isa}, got {len(pt_loads)}"

        rx = pt_loads[0]
        rw = pt_loads[1]

        # RX segment (Flash)
        assert rx["vaddr"] == 0x08000000, f"RX vaddr 0x{rx['vaddr']:x} != 0x08000000 on {isa}"
        assert rx["paddr"] == 0x08000000, f"RX paddr (LMA) 0x{rx['paddr']:x} != 0x08000000 on {isa}"

        # RW segment (RAM VMA, Flash LMA)
        assert rw["vaddr"] == 0x20000000, f"RW vaddr 0x{rw['vaddr']:x} != 0x20000000 on {isa}"
        assert rw["paddr"] >= 0x08000000 and rw["paddr"] < 0x08020000, f"RW paddr (LMA) 0x{rw['paddr']:x} not in Flash on {isa}"
        assert rw["paddr"] != rw["vaddr"], f"RW paddr (LMA) 0x{rw['paddr']:x} should NOT equal vaddr 0x{rw['vaddr']:x} on {isa}"

        # 3. Check boundary symbols
        syms = elf["syms"]
        for sym_name in ("_sidata", "_sdata", "_edata", "_sbss", "_ebss", "_stack_top"):
            assert sym_name in syms, f"Required boundary symbol {sym_name} missing on {isa}"

        sidata = syms["_sidata"]["value"]
        sdata = syms["_sdata"]["value"]
        edata = syms["_edata"]["value"]
        sbss = syms["_sbss"]["value"]
        ebss = syms["_ebss"]["value"]
        stack_top = syms["_stack_top"]["value"]

        # _sidata must match RW paddr (LMA in Flash)
        assert sidata == rw["paddr"], f"_sidata (0x{sidata:x}) != RW paddr (0x{rw['paddr']:x}) on {isa}"

        # _sdata must match RW vaddr (0x20000000)
        assert sdata == 0x20000000, f"_sdata (0x{sdata:x}) != 0x20000000 on {isa}"

        # _edata must be sdata + data size
        assert edata > sdata, f"_edata (0x{edata:x}) should be > _sdata (0x{sdata:x}) on {isa}"
        assert edata - sdata == rw["filesz"], f"_edata - _sdata ({edata - sdata}) != rw filesz ({rw['filesz']}) on {isa}"

        # _sbss and _ebss
        assert sbss >= edata, f"_sbss (0x{sbss:x}) should be >= _edata (0x{edata:x}) on {isa}"
        assert ebss >= sbss, f"_ebss (0x{ebss:x}) should be >= _sbss (0x{sbss:x}) on {isa}"

        # _stack_top must match ORIGIN(RAM) + LENGTH(RAM) = 0x20000000 + 32K = 0x20008000
        assert stack_top == 0x20008000, f"_stack_top (0x{stack_top:x}) != 0x20008000 on {isa}"

        print(f"ok   {isa:8s} entry=0x{elf['entry']:x} Flash(LMA)=0x{sidata:x} RAM(VMA)=0x{sdata:x}..0x{ebss:x} stack_top=0x{stack_top:x}")

def test_overflow_check():
    test_src = ROOT / "test" / "baremetal" / "test_baremetal.c"
    with tempfile.TemporaryDirectory() as tmpdir:
        tiny_ld = Path(tmpdir) / "tiny.ld"
        tiny_ld.write_text("""
MEMORY {
    FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 16
    RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 16
}
""")
        cmd = [
            str(ZEROCC),
            str(test_src),
            "-T", str(tiny_ld),
            "-o", str(Path(tmpdir) / "overflow.elf")
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        assert res.returncode != 0, "Expected link to fail on region overflow"
        assert "region FLASH overflowed" in res.stderr, f"Expected overflow message in stderr, got: {res.stderr}"
        print("ok   region capacity overflow check")

def test_extended_linker_script():
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        ld_path = tmp / "firmware.ld"
        ld_path.write_text("""
MEMORY {
    ROM (rx)     : ORIGIN = 0x08000000, LENGTH = 256K
    RAM (rwx)    : ORIGIN = 0x20000000, LENGTH = 64K
    CCMRAM (rw)  : ORIGIN = 0x10000000, LENGTH = 16K
}

ENTRY(Reset_Handler)

SECTIONS {
    .text : ALIGN(8) {
        _stext = .;
        KEEP(*(.isr_vector))
        *(.text*)
        _etext = .;
    } > ROM

    .rodata : ALIGN(8) {
        *(.rodata*)
    } > ROM

    .data : ALIGN(8) {
        _sdata = .;
        *(.data*)
        _edata = .;
    } > RAM AT> ROM

    .bss (NOLOAD) : ALIGN(8) {
        _sbss = .;
        *(.bss*)
        _snoinit = .;
        *(.noinit*)
        _enoinit = .;
        _ebss = .;
    } > RAM

    _sidata = LOADADDR(.data);
    _stack_top = ORIGIN(RAM) + LENGTH(RAM);

    PROVIDE(prov_sym = 0x1234);
    PROVIDE_HIDDEN(prov_hidden_sym = 0x5678);
}
""")
        c_path = tmp / "main.c"
        c_path.write_text("""
extern int prov_sym;
extern int prov_hidden_sym;
__attribute__((section(".noinit"))) int uninit_buf[16];
int my_data = 42;
int my_bss;

void Reset_Handler(void) {
    uninit_buf[0] = prov_sym + prov_hidden_sym + my_data + my_bss;
}
""")
        out_elf = tmp / "firmware.elf"
        cmd = [
            str(ZEROCC),
            str(c_path),
            "-T", str(ld_path),
            "-o", str(out_elf)
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed: {res.stderr}\n{res.stdout}"
        assert out_elf.exists(), f"Output binary {out_elf} not found"

        elf = parse_elf(out_elf)

        # 1. Check entry point
        assert "Reset_Handler" in elf["syms"], "Reset_Handler missing"
        assert elf["entry"] == elf["syms"]["Reset_Handler"]["value"]
        assert 0x08000000 <= elf["entry"] < 0x08040000, "Reset_Handler not in ROM"

        # 2. Check PROVIDE and PROVIDE_HIDDEN symbols
        assert "prov_sym" in elf["syms"], "prov_sym missing"
        assert elf["syms"]["prov_sym"]["value"] == 0x1234, f"prov_sym value != 0x1234"
        assert (elf["syms"]["prov_sym"]["other"] & 3) == 0, "prov_sym should have STV_DEFAULT visibility"

        assert "prov_hidden_sym" in elf["syms"], "prov_hidden_sym missing"
        assert elf["syms"]["prov_hidden_sym"]["value"] == 0x5678, f"prov_hidden_sym value != 0x5678"
        assert (elf["syms"]["prov_hidden_sym"]["other"] & 3) == 2, "prov_hidden_sym should have STV_HIDDEN visibility (st_other=2)"

        # 3. Check stack top
        assert "_stack_top" in elf["syms"], "_stack_top missing"
        assert elf["syms"]["_stack_top"]["value"] == 0x20010000, f"_stack_top != 0x20010000"

        # 4. Check boundaries and LMA/VMA
        assert "_sidata" in elf["syms"]
        assert "_sdata" in elf["syms"]
        assert elf["syms"]["_sdata"]["value"] == 0x20000000

        # 5. Check multi-region overflow check on CCMRAM
        ld_tiny_ccm = tmp / "tiny_ccm.ld"
        ld_tiny_ccm.write_text("""
MEMORY {
    ROM (rx)     : ORIGIN = 0x08000000, LENGTH = 256K
    RAM (rwx)    : ORIGIN = 0x20000000, LENGTH = 64K
    CCMRAM (rw)  : ORIGIN = 0x10000000, LENGTH = 4
}
ENTRY(Reset_Handler)
SECTIONS {
    .text : { *(.text*) } > ROM
    .data : { *(.data*) } > RAM AT> ROM
    .bss (NOLOAD) : { *(.bss*) } > CCMRAM
    PROVIDE(prov_sym = 0);
    PROVIDE_HIDDEN(prov_hidden_sym = 0);
}
""")
        cmd2 = [
            str(ZEROCC),
            str(c_path),
            "-T", str(ld_tiny_ccm),
            "-o", str(tmp / "overflow_ccm.elf")
        ]
        res2 = subprocess.run(cmd2, capture_output=True, text=True)
        assert res2.returncode != 0, "Expected link failure on CCMRAM overflow"
        assert "region CCMRAM overflowed" in res2.stderr, f"Expected CCMRAM overflow message, got: {res2.stderr}"

        print("ok   extended linker script (MEMORY, > REGION AT> LMA, NOLOAD, PROVIDE/PROVIDE_HIDDEN, ALIGN)")

def test_linker_script_expressions():
    """Sprint 977: script symbol expressions evaluate (never silent 0);
    location-counter advance inside a section is diagnosed by name."""
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        c_path = tmp / "main.c"
        c_path.write_text("""
extern int prov_sym;
int my_data = 42;
int my_bss;
void Reset_Handler(void) { my_bss = prov_sym + my_data; }
""")
        head = """
MEMORY { ROM (rx) : ORIGIN = 0x08000000, LENGTH = 256K
         RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K }
ENTRY(Reset_Handler)
"""
        ld = tmp / "expr.ld"
        ld.write_text(head + """
SECTIONS {
    .text : { _stext = .; *(.text*) _etext = .; } > ROM
    .data : { *(.data*) } > RAM
    .bss : { *(.bss*) } > RAM
    PROVIDE(prov_sym = 1);
    _sz = _etext - _stext;
    _abs = ABSOLUTE(_etext);
    _addr = ADDR(.text);
    _sizeof = SIZEOF(.text);
    _mx = MAX(3, 7);
    _mn = MIN(3, 7);
}
""")
        out = tmp / "expr.elf"
        res = subprocess.run([str(ZEROCC), "--target", "aarch32", "--baremetal",
                              "-T", str(ld), str(c_path), "-o", str(out)],
                             capture_output=True, text=True)
        assert res.returncode == 0, f"expr link failed: {res.stderr}"
        syms = parse_elf(out)["syms"]
        size = syms["_etext"]["value"] - syms["_stext"]["value"]
        assert size > 0
        assert syms["_sz"]["value"] == size, syms["_sz"]
        assert syms["_abs"]["value"] == syms["_etext"]["value"]
        assert syms["_addr"]["value"] == 0x08000000
        assert syms["_sizeof"]["value"] == size
        assert syms["_mx"]["value"] == 7
        assert syms["_mn"]["value"] == 3
        for name, body in [
            ("align", ".text : { *(.text*) . = ALIGN(256); _a = .; } > ROM"),
            ("advance", ".text : { *(.text*) . += 0x100; _a = .; } > ROM"),
        ]:
            bad = tmp / f"{name}.ld"
            bad.write_text(head + "SECTIONS { " + body +
                           " .data : { *(.data*) } > RAM"
                           " .bss : { *(.bss*) } > RAM PROVIDE(prov_sym = 1); }")
            res = subprocess.run([str(ZEROCC), "--target", "aarch32",
                                  "--baremetal", "-T", str(bad),
                                  str(c_path), "-o", str(tmp / f"{name}.elf")],
                                 capture_output=True, text=True)
            assert res.returncode != 0, f"{name}: expected diagnostic"
            assert "unsupported linker script construct" in res.stderr, res.stderr
        print("ok   linker script expressions (977)")


def test_missing_startup_is_an_error():
    # Sprint 1659: no AArch64/RV64 bare-metal runtime is built, so an image
    # that would enter at main is refused; -nostdlib keeps the old behavior.
    with tempfile.TemporaryDirectory() as tmpdir:
        src = Path(tmpdir) / "r.c"
        src.write_text("int main(void) { return 3; }\n")
        out = Path(tmpdir) / "r.elf"
        for target in ("aarch64-none-elf", "riscv64-unknown-elf"):
            cmd = [str(ZEROCC), "--target", target, str(src), "-o", str(out)]
            res = subprocess.run(cmd, capture_output=True, text=True)
            assert res.returncode != 0, f"{target}: linked with no startup"
            assert "no bare-metal startup code" in res.stderr, res.stderr
            res = subprocess.run(cmd + ["-nostdlib"], capture_output=True, text=True)
            assert res.returncode == 0, f"{target} -nostdlib: {res.stderr}"
        res = subprocess.run([str(ZEROCC), "-E", "--target=arm-eabi", str(src)],
                             capture_output=True, text=True)
        assert res.returncode == 0, res.stderr
        res = subprocess.run([str(ZEROCC), "--target=arm-eabi", str(src), "-o", str(out)],
                             capture_output=True, text=True)
        assert res.returncode == 0, res.stderr
        assert "Reset_Handler" in parse_elf(out)["syms"], "arm-eabi is bare metal"
        print("ok   missing bare-metal startup and arm-eabi")

def test_baremetal_preproc():
    # Test __STDC_HOSTED__=0 and __BAREMETAL__=1 in --baremetal mode
    with tempfile.NamedTemporaryFile("w", suffix=".c") as f:
        f.write("""
#if __STDC_HOSTED__ != 0
#error "__STDC_HOSTED__ should be 0"
#endif
#ifndef __BAREMETAL__
#error "__BAREMETAL__ should be defined"
#endif
#ifdef __linux__
#error "__linux__ should not be defined in baremetal mode"
#endif
int baremetal_ok = 1;
""")
        f.flush()
        cmd = [
            str(ZEROCC),
            "-E",
            "--baremetal",
            f.name
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        assert res.returncode == 0, f"Preprocessor failed for baremetal macros: {res.stderr}"
        assert "baremetal_ok" in res.stdout
        print("ok   freestanding macro environment (__STDC_HOSTED__=0, __BAREMETAL__=1)")
    # -ffreestanding alone keeps the Linux target Linux, as GCC does.
    with tempfile.NamedTemporaryFile("w", suffix=".c") as f:
        f.write("""
#if __STDC_HOSTED__ != 0
#error "__STDC_HOSTED__ should be 0"
#endif
#ifdef __BAREMETAL__
#error "__BAREMETAL__ needs a board"
#endif
#if !defined(__linux__) || !defined(__unix__)
#error "a Linux target stays Linux"
#endif
int freestanding_linux_ok = 1;
""")
        f.flush()
        for extra in ([], ["--target=aarch64"], ["--target=riscv32"],
                      ["--target=arm-linux-gnueabihf"]):
            res = subprocess.run([str(ZEROCC), "-E", "-ffreestanding", *extra, f.name],
                                 capture_output=True, text=True)
            assert res.returncode == 0, f"{extra}: {res.stderr}"
            assert "freestanding_linux_ok" in res.stdout
        print("ok   -ffreestanding keeps Linux")

def test_interrupt_handlers():
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        c_file = tmp / "isr.c"
        c_file.write_text("""
volatile int g_flag;

__attribute__((interrupt)) void isr_default(void) {
    g_flag = 1;
}

__attribute__((interrupt("supervisor"))) void isr_sup(void) {
    g_flag = 2;
}

__attribute__((interrupt("user"))) void isr_usr(void) {
    g_flag = 3;
}

__attribute__((interrupt("IRQ"))) void isr_arm_irq(void) {
    g_flag = 4;
}
""")

        # 1. RISC-V 32 ASM & ELF
        s_rv32 = tmp / "isr_rv32.s"
        res = subprocess.run([str(ZEROCC), "-S", "--target=riscv32", str(c_file), "-o", str(s_rv32)], capture_output=True, text=True)
        assert res.returncode == 0, f"RISC-V 32 asm emission failed: {res.stderr}"
        txt = s_rv32.read_text()
        assert "mret" in txt, "Expected mret in RISC-V 32 ISR"
        assert "sret" in txt, "Expected sret in RISC-V 32 supervisor ISR"
        assert "uret" in txt, "Expected uret in RISC-V 32 user ISR"
        assert "addi\tsp, sp, -64" in txt, "Expected caller-saved stack allocation in RISC-V 32 ISR"

        obj_rv32 = tmp / "isr_rv32.o"
        res = subprocess.run([str(ZEROCC), "-c", "--target=riscv32", str(c_file), "-o", str(obj_rv32)], capture_output=True, text=True)
        assert res.returncode == 0, f"RISC-V 32 object emission failed: {res.stderr}"
        data_rv32 = obj_rv32.read_bytes()
        assert b"\x73\x00\x20\x30" in data_rv32, "mret opcode 0x30200073 not found in RISC-V 32 binary"
        assert b"\x73\x00\x20\x10" in data_rv32, "sret opcode 0x10200073 not found in RISC-V 32 binary"

        # 2. RISC-V 64 ASM & ELF
        s_rv64 = tmp / "isr_rv64.s"
        res = subprocess.run([str(ZEROCC), "-S", "--target=riscv64", str(c_file), "-o", str(s_rv64)], capture_output=True, text=True)
        assert res.returncode == 0, f"RISC-V 64 asm emission failed: {res.stderr}"
        txt = s_rv64.read_text()
        assert "mret" in txt, "Expected mret in RISC-V 64 ISR"
        assert "sret" in txt, "Expected sret in RISC-V 64 supervisor ISR"
        assert "uret" in txt, "Expected uret in RISC-V 64 user ISR"
        assert "addi\tsp, sp, -128" in txt, "Expected caller-saved stack allocation in RISC-V 64 ISR"

        obj_rv64 = tmp / "isr_rv64.o"
        res = subprocess.run([str(ZEROCC), "-c", "--target=riscv64", str(c_file), "-o", str(obj_rv64)], capture_output=True, text=True)
        assert res.returncode == 0, f"RISC-V 64 object emission failed: {res.stderr}"
        data_rv64 = obj_rv64.read_bytes()
        assert b"\x73\x00\x20\x30" in data_rv64, "mret opcode not found in RISC-V 64 binary"

        # 3. ARM (AArch32) ASM & ELF
        s_arm = tmp / "isr_arm.s"
        res = subprocess.run([str(ZEROCC), "-S", "--target=arm", str(c_file), "-o", str(s_arm)], capture_output=True, text=True)
        assert res.returncode == 0, f"ARM asm emission failed: {res.stderr}"
        txt = s_arm.read_text()
        assert "subs\tpc, lr, #4" in txt, "Expected subs pc, lr, #4 in ARM ISR"
        assert "push\t{r0, r1, r2, r3, r12}" in txt, "Expected push {r0..r3, r12} in ARM ISR"
        assert "pop\t{r0, r1, r2, r3, r12}" in txt, "Expected pop {r0..r3, r12} in ARM ISR"

        obj_arm = tmp / "isr_arm.o"
        res = subprocess.run([str(ZEROCC), "-c", "--target=arm", str(c_file), "-o", str(obj_arm)], capture_output=True, text=True)
        assert res.returncode == 0, f"ARM object emission failed: {res.stderr}"
        data_arm = obj_arm.read_bytes()
        assert b"\x04\xf0\x5e\xe2" in data_arm, "subs pc, lr, #4 opcode not found in ARM binary"
        assert b"\x0f\x10\x2d\xe9" in data_arm, "push {r0-r3, r12} opcode not found in ARM binary"

        print("ok   interrupt handlers & ISR prologues/epilogues (__attribute__((interrupt)) rv32/rv64/arm)")

def test_baremetal_execution():
    test_src = """
int puts(const char *s);
void *malloc(unsigned long sz);
void free(void *p);
char *strcpy(char *dst, const char *src);

int g_init = 12345;
int g_bss;

int main(void) {
    if (g_init != 12345) return 1;
    if (g_bss != 0) return 2;
    puts("HELLO BAREMETAL FROM PUTS");
    char *p = malloc(32);
    if (!p) return 3;
    strcpy(p, "MALLOC_OK");
    puts(p);
    free(p);
    return 42;
}
"""
    ld_script = ROOT / "test" / "baremetal" / "flash_ram.ld"
    with tempfile.TemporaryDirectory() as tmpdir:
        src_file = Path(tmpdir) / "prog.c"
        src_file.write_text(test_src)
        out_elf = Path(tmpdir) / "prog.elf"
        cmd = [
            str(ZEROCC),
            "--target", "riscv32",
            "-T", str(ld_script),
            str(src_file),
            "-o", str(out_elf)
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        assert res.returncode == 0, f"Baremetal compile failed: {res.stderr}\n{res.stdout}"
        assert out_elf.exists(), f"Output binary {out_elf} not found"

        sim = run_rv32_sim(out_elf)
        assert sim["exit_code"] == 42, f"Expected exit_code 42, got {sim['exit_code']}"
        assert "HELLO BAREMETAL FROM PUTS\n" in sim["uart_output"]
        assert "MALLOC_OK\n" in sim["uart_output"]
        print(f"ok   baremetal runtime execution & MMIO UART output (exit=42, cycles={sim['cycles']})")

def run_rv32_sim(elf_path, max_cycles=1000000):
    with open(elf_path, "rb") as f:
        elf = f.read()

    entry = struct.unpack_from("<I", elf, 24)[0]
    phoff = struct.unpack_from("<I", elf, 28)[0]
    phentsize = struct.unpack_from("<H", elf, 42)[0]
    phnum = struct.unpack_from("<H", elf, 44)[0]

    flash = bytearray(128 * 1024)
    ram = bytearray(32 * 1024)
    FLASH_BASE = 0x08000000
    RAM_BASE = 0x20000000

    for i in range(phnum):
        off = phoff + i * phentsize
        p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align = struct.unpack_from("<IIIIIIII", elf, off)
        data = elf[p_offset:p_offset + p_filesz]
        if FLASH_BASE <= p_paddr < FLASH_BASE + len(flash):
            idx = p_paddr - FLASH_BASE
            flash[idx:idx + p_filesz] = data
        elif RAM_BASE <= p_paddr < RAM_BASE + len(ram):
            idx = p_paddr - RAM_BASE
            ram[idx:idx + p_filesz] = data

    uart_tx = []

    def read8(addr):
        if FLASH_BASE <= addr < FLASH_BASE + len(flash):
            return flash[addr - FLASH_BASE]
        elif RAM_BASE <= addr < RAM_BASE + len(ram):
            return ram[addr - RAM_BASE]
        return 0

    def read16(addr):
        return read8(addr) | (read8(addr + 1) << 8)

    def read32(addr):
        return read8(addr) | (read8(addr + 1) << 8) | (read8(addr + 2) << 16) | (read8(addr + 3) << 24)

    def write8(addr, val):
        val &= 0xff
        if addr == 0x10000000:
            uart_tx.append(chr(val))
            return
        if RAM_BASE <= addr < RAM_BASE + len(ram):
            ram[addr - RAM_BASE] = val

    def write16(addr, val):
        write8(addr, val & 0xff)
        write8(addr + 1, (val >> 8) & 0xff)

    def write32(addr, val):
        write8(addr, val & 0xff)
        write8(addr + 1, (val >> 8) & 0xff)
        write8(addr + 2, (val >> 16) & 0xff)
        write8(addr + 3, (val >> 24) & 0xff)

    regs = [0] * 32
    regs[2] = 0x20008000
    pc = entry

    def to_signed(v):
        v &= 0xffffffff
        return v if v < 0x80000000 else v - 0x100000000

    def to_unsigned(v):
        return v & 0xffffffff

    cycles = 0
    while cycles < max_cycles:
        cycles += 1
        regs[0] = 0
        insn = read32(pc)
        opcode = insn & 0x7f
        rd = (insn >> 7) & 0x1f
        funct3 = (insn >> 12) & 0x7
        rs1 = (insn >> 15) & 0x1f
        rs2 = (insn >> 20) & 0x1f
        funct7 = (insn >> 25) & 0x7f

        next_pc = pc + 4

        if opcode == 0x37: # LUI
            imm = (insn >> 12) << 12
            if rd: regs[rd] = to_unsigned(imm)
        elif opcode == 0x17: # AUIPC
            imm = (insn >> 12) << 12
            if rd: regs[rd] = to_unsigned(pc + imm)
        elif opcode == 0x6f: # JAL
            imm = ((insn >> 31) << 20) | (((insn >> 21) & 0x3ff) << 1) | (((insn >> 20) & 1) << 11) | (((insn >> 12) & 0xff) << 12)
            if imm & (1 << 20): imm -= (1 << 21)
            if rd: regs[rd] = next_pc
            next_pc = to_unsigned(pc + imm)
        elif opcode == 0x67: # JALR
            imm = insn >> 20
            if imm & (1 << 11): imm -= (1 << 12)
            t = next_pc
            next_pc = (regs[rs1] + imm) & ~1
            if rd: regs[rd] = t
        elif opcode == 0x63: # Branch
            imm = ((insn >> 31) << 12) | (((insn >> 25) & 0x3f) << 5) | (((insn >> 8) & 0xf) << 1) | (((insn >> 7) & 1) << 11)
            if imm & (1 << 12): imm -= (1 << 13)
            taken = False
            s1, s2 = to_signed(regs[rs1]), to_signed(regs[rs2])
            u1, u2 = to_unsigned(regs[rs1]), to_unsigned(regs[rs2])
            if funct3 == 0: taken = (s1 == s2)
            elif funct3 == 1: taken = (s1 != s2)
            elif funct3 == 4: taken = (s1 < s2)
            elif funct3 == 5: taken = (s1 >= s2)
            elif funct3 == 6: taken = (u1 < u2)
            elif funct3 == 7: taken = (u1 >= u2)
            if taken: next_pc = to_unsigned(pc + imm)
        elif opcode == 0x03: # Load
            imm = insn >> 20
            if imm & (1 << 11): imm -= (1 << 12)
            addr = to_unsigned(regs[rs1] + imm)
            if funct3 == 0: v = read8(addr); v = v if v < 0x80 else v - 0x100
            elif funct3 == 1: v = read16(addr); v = v if v < 0x8000 else v - 0x10000
            elif funct3 == 2: v = read32(addr)
            elif funct3 == 4: v = read8(addr)
            elif funct3 == 5: v = read16(addr)
            else: v = 0
            if rd: regs[rd] = to_unsigned(v)
        elif opcode == 0x23: # Store
            imm = ((insn >> 25) << 5) | ((insn >> 7) & 0x1f)
            if imm & (1 << 11): imm -= (1 << 12)
            addr = to_unsigned(regs[rs1] + imm)
            val = regs[rs2]
            if funct3 == 0: write8(addr, val)
            elif funct3 == 1: write16(addr, val)
            elif funct3 == 2: write32(addr, val)
        elif opcode == 0x13: # OP-IMM
            imm = insn >> 20
            if imm & (1 << 11): imm -= (1 << 12)
            s1 = to_signed(regs[rs1])
            u1 = to_unsigned(regs[rs1])
            shamt = (insn >> 20) & 0x1f
            if funct3 == 0: res = s1 + imm
            elif funct3 == 1: res = u1 << shamt
            elif funct3 == 2: res = 1 if s1 < imm else 0
            elif funct3 == 3: res = 1 if u1 < to_unsigned(imm) else 0
            elif funct3 == 4: res = u1 ^ to_unsigned(imm)
            elif funct3 == 5:
                if (insn >> 30) & 1: res = s1 >> shamt
                else: res = u1 >> shamt
            elif funct3 == 6: res = u1 | to_unsigned(imm)
            elif funct3 == 7: res = u1 & to_unsigned(imm)
            if rd: regs[rd] = to_unsigned(res)
        elif opcode == 0x33: # OP
            s1, s2 = to_signed(regs[rs1]), to_signed(regs[rs2])
            u1, u2 = to_unsigned(regs[rs1]), to_unsigned(regs[rs2])
            if funct7 == 1:
                if funct3 == 0: res = (s1 * s2) & 0xffffffff
                elif funct3 == 1: res = (s1 * s2) >> 32
                elif funct3 == 2: res = (s1 * u2) >> 32
                elif funct3 == 3: res = (u1 * u2) >> 32
                elif funct3 == 4: res = s1 // s2 if s2 != 0 else -1
                elif funct3 == 5: res = u1 // u2 if u2 != 0 else 0xffffffff
                elif funct3 == 6: res = s1 % s2 if s2 != 0 else s1
                elif funct3 == 7: res = u1 % u2 if u2 != 0 else u1
            elif funct7 == 0:
                if funct3 == 0: res = s1 + s2
                elif funct3 == 1: res = u1 << (u2 & 0x1f)
                elif funct3 == 2: res = 1 if s1 < s2 else 0
                elif funct3 == 3: res = 1 if u1 < u2 else 0
                elif funct3 == 4: res = u1 ^ u2
                elif funct3 == 5: res = u1 >> (u2 & 0x1f)
                elif funct3 == 6: res = u1 | u2
                elif funct3 == 7: res = u1 & u2
            elif funct7 == 0x20:
                if funct3 == 0: res = s1 - s2
                elif funct3 == 5: res = s1 >> (u2 & 0x1f)
                else: res = 0
            else:
                res = 0
            if rd: regs[rd] = to_unsigned(res)
        elif opcode == 0x2f: # AMO
            funct5 = insn >> 27
            addr = regs[rs1]
            if funct5 == 2: # LR.W
                val = read32(addr)
                if rd: regs[rd] = to_unsigned(val)
            elif funct5 == 3: # SC.W
                write32(addr, regs[rs2])
                if rd: regs[rd] = 0
            elif funct5 == 1: # AMOSWAP.W
                val = read32(addr)
                write32(addr, regs[rs2])
                if rd: regs[rd] = to_unsigned(val)
            elif funct5 == 0: # AMOADD.W
                val = read32(addr)
                write32(addr, to_unsigned(val + regs[rs2]))
                if rd: regs[rd] = to_unsigned(val)
        elif opcode == 0x73:
            if insn == 0x00100073 and read32(pc - 4) == 0x01f01013 and read32(pc + 4) == 0x40705013:
                # Standard RISC-V Semihosting sequence
                op = regs[10]
                arg_ptr = regs[11]
                if op == 0x05: # SYS_WRITE
                    fd = read32(arg_ptr)
                    buf = read32(arg_ptr + 4)
                    cnt = read32(arg_ptr + 8)
                    for k in range(cnt):
                        uart_tx.append(chr(read8(buf + k)))
                    regs[10] = 0
                elif op in (0x18, 0x20): # SYS_EXIT, SYS_EXIT_EXTENDED
                    break
                next_pc = pc + 8
            elif insn == 0x10500073 or insn == 0x00000073 or insn == 0x00100073:
                break

        if next_pc == pc:
            break
        pc = next_pc

    parsed = parse_elf(elf_path)
    exit_code_addr = parsed["syms"].get("g_baremetal_exit_code", {}).get("value", 0)
    exit_code = read32(exit_code_addr) if exit_code_addr else None

    return {
        "cycles": cycles,
        "pc": pc,
        "exit_code": exit_code,
        "uart_output": "".join(uart_tx)
    }

def test_board_triples():
    """A board triple links the bare-metal runtime, with or without --baremetal.

    It used to link a Linux program, or (with --baremetal) no startup code, so
    a Thumb reset vector was the default handler loop and main never ran.
    """
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        src = tmp / "board.c"
        src.write_text("int main(void) { return 0; }\n")
        for triple in ("thumbv7m-none-eabi", "arm-none-eabi", "riscv32-unknown-elf"):
            for extra in ([], ["--baremetal"]):
                out = tmp / "board.elf"
                res = subprocess.run([str(ZEROCC), f"--target={triple}", *extra, str(src),
                                      "-o", str(out)], capture_output=True, text=True)
                assert res.returncode == 0, f"{triple} {extra}: {res.stderr}"
                elf = parse_elf(out)
                syms = elf["syms"]
                assert "__libc_start_main" not in syms, f"{triple} {extra}: Linux libc linked"
                assert "_start" in syms and "Reset_Handler" in syms, f"{triple} {extra}: no startup"
                if triple.startswith("thumb"):
                    reset = syms["Reset_Handler"]["value"] | 1
                    assert reset != (syms["Default_Handler"]["value"] | 1), \
                        f"{triple} {extra}: reset vector is the default handler"
                    data = out.read_bytes()
                    text = next(p for p in elf["phdrs"] if p["type"] == 1 and p["vaddr"] == 0x08000000)
                    vector = struct.unpack_from("<I", data, text["offset"] + 4)[0]
                    assert vector == reset, f"reset vector 0x{vector:x} != 0x{reset:x}"
    print("ok   board triples link bare-metal startup")


def test_cortex_m_vector_table():
    ld_script = ROOT / "test" / "baremetal" / "flash_ram.ld"
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)

        # 1. Automatic vector table synthesis
        c_src1 = tmp / "cm_auto.c"
        c_src1.write_text("""
extern unsigned char _estack;
int val = 42;
void Reset_Handler(void) {
    val++;
}
""")
        elf1_path = tmp / "cm_auto.elf"
        cmd = [
            str(ZEROCC),
            str(c_src1),
            "--target", "thumb",
            "-T", str(ld_script),
            "-o", str(elf1_path)
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed: {res.stderr}\n{res.stdout}"

        elf1 = parse_elf(elf1_path)
        with open(elf1_path, "rb") as f:
            elf_data = f.read()

        rx_ph = next(p for p in elf1["phdrs"] if p["type"] == 1 and p["vaddr"] == 0x08000000)
        table_raw = elf_data[rx_ph["offset"]:rx_ph["offset"] + 68]
        words = struct.unpack("<16I", table_raw[:64])

        assert "_estack" in elf1["syms"], "_estack symbol missing"
        estack_val = elf1["syms"]["_estack"]["value"]
        assert words[0] == estack_val, f"Word 0 (SP) 0x{words[0]:x} != _estack 0x{estack_val:x}"
        assert words[0] == 0x20008000, f"Word 0 (SP) 0x{words[0]:x} != 0x20008000"

        reset_val = elf1["syms"]["Reset_Handler"]["value"]
        assert (reset_val & 1) == 1, "Reset_Handler must have Thumb LSB bit set"
        assert words[1] == reset_val, f"Word 1 (Reset) 0x{words[1]:x} != Reset_Handler 0x{reset_val:x}"
        assert elf1["entry"] == reset_val, f"e_entry 0x{elf1['entry']:x} != Reset_Handler 0x{reset_val:x}"

        # Default handler stub check
        assert "Default_Handler" in elf1["syms"], "Default_Handler symbol missing"
        dh_val = elf1["syms"]["Default_Handler"]["value"]
        assert (dh_val & 1) == 1, "Default_Handler must have Thumb bit set"
        assert words[2] == dh_val, f"Word 2 (NMI) 0x{words[2]:x} != Default_Handler 0x{dh_val:x}"
        assert words[3] == dh_val, f"Word 3 (HardFault) 0x{words[3]:x} != Default_Handler 0x{dh_val:x}"
        assert words[7] == 0 and words[8] == 0 and words[9] == 0 and words[10] == 0, "Reserved vectors must be 0"
        assert words[11] == dh_val, f"Word 11 (SVC) 0x{words[11]:x} != Default_Handler"
        assert words[12] == dh_val, f"Word 12 (DebugMon) 0x{words[12]:x} != Default_Handler"
        assert words[13] == 0, "Word 13 must be 0"
        assert words[14] == dh_val, f"Word 14 (PendSV) 0x{words[14]:x} != Default_Handler"
        assert words[15] == dh_val, f"Word 15 (SysTick) 0x{words[15]:x} != Default_Handler"

        # Default_Handler stub instructions: b . (0xE7FE) and nop (0xBF00)
        stub_bytes = table_raw[64:68]
        assert stub_bytes == b"\xfe\xe7\x00\xbf", f"Default_Handler stub mismatch: {stub_bytes.hex()}"

        # 2. Custom user exception handlers
        c_src2 = tmp / "cm_custom.c"
        c_src2.write_text("""
void Reset_Handler(void) { }
void HardFault_Handler(void) { }
void SysTick_Handler(void) { }
""")
        elf2_path = tmp / "cm_custom.elf"
        res = subprocess.run([str(ZEROCC), str(c_src2), "--target", "thumb", "-T", str(ld_script), "-o", str(elf2_path)],
                             capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed: {res.stderr}\n{res.stdout}"

        elf2 = parse_elf(elf2_path)
        with open(elf2_path, "rb") as f:
            elf_data2 = f.read()

        rx_ph2 = next(p for p in elf2["phdrs"] if p["type"] == 1 and p["vaddr"] == 0x08000000)
        words2 = struct.unpack("<16I", elf_data2[rx_ph2["offset"]:rx_ph2["offset"] + 64])

        hf_val = elf2["syms"]["HardFault_Handler"]["value"]
        st_val = elf2["syms"]["SysTick_Handler"]["value"]
        assert words2[3] == hf_val, f"Word 3 (HardFault) 0x{words2[3]:x} != HardFault_Handler 0x{hf_val:x}"
        assert words2[15] == st_val, f"Word 15 (SysTick) 0x{words2[15]:x} != SysTick_Handler 0x{st_val:x}"

        # 3. Explicit .isr_vector section prioritization
        c_src3 = tmp / "cm_explicit.c"
        c_src3.write_text("""
void Reset_Handler(void) { }
__attribute__((section(".isr_vector"))) const unsigned int custom_vectors[4] = {
    0x20008000, 0x08000011, 0x11223344, 0x55667788
};
""")
        elf3_path = tmp / "cm_explicit.elf"
        res = subprocess.run([str(ZEROCC), str(c_src3), "--target", "thumb", "-T", str(ld_script), "-o", str(elf3_path)],
                             capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed: {res.stderr}\n{res.stdout}"

        elf3 = parse_elf(elf3_path)
        with open(elf3_path, "rb") as f:
            elf_data3 = f.read()

        rx_ph3 = next(p for p in elf3["phdrs"] if p["type"] == 1 and p["vaddr"] == 0x08000000)
        words3 = struct.unpack("<4I", elf_data3[rx_ph3["offset"]:rx_ph3["offset"] + 16])
        assert words3[0] == 0x20008000
        assert words3[1] == 0x08000011
        assert words3[2] == 0x11223344
        assert words3[3] == 0x55667788

        # 4. Default Cortex-M memory map without linker script (-T)
        c_src4 = tmp / "cm_default_map.c"
        c_src4.write_text("""
int my_data = 100;
int my_bss;
void Reset_Handler(void) {
    my_data += 1;
    my_bss = 2;
}
""")
        elf4_path = tmp / "cm_default_map.elf"
        res = subprocess.run([str(ZEROCC), str(c_src4), "--target", "thumb", "--baremetal", "-o", str(elf4_path)],
                             capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed: {res.stderr}\n{res.stdout}"

        elf4 = parse_elf(elf4_path)
        rx4 = next(p for p in elf4["phdrs"] if p["type"] == 1 and (p["flags"] & 1))
        rw4 = next(p for p in elf4["phdrs"] if p["type"] == 1 and (p["flags"] & 2))
        assert rx4["vaddr"] == 0x08000000, f"Default Flash base 0x{rx4['vaddr']:x} != 0x08000000"
        assert rw4["vaddr"] == 0x20000000, f"Default RAM base 0x{rw4['vaddr']:x} != 0x20000000"
        assert "_estack" in elf4["syms"], "Default _estack missing"
        assert elf4["syms"]["_estack"]["value"] == 0x20010000, f"_estack != 0x20010000"

        print("ok   cortex-m vector table generation (-mthumb Phase 2, initial SP, Reset_Handler, ISR stubs)")

def test_baremetal_semihosting():
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        ld_script = tmp / "bm_semi.ld"
        ld_script.write_text("""
ENTRY(Reset_Handler)
MEMORY {
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 64K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}
SECTIONS {
    .text : { *(.text*) } > FLASH
    .rodata : { *(.rodata*) } > FLASH
    .data : { *(.data*) } > RAM
    .bss  : { *(.bss*) } > RAM
}
""")

        # 1. RISC-V 32 Semihosting
        c_src_rv = tmp / "semi_rv32.c"
        c_src_rv.write_text("""
extern int zeroc_rt_write(int fd, const void *buf, unsigned long count);
int val = 10;
void Reset_Handler(void) {
    const char msg[] = "RISCV_SEMI_OK";
    zeroc_rt_write(1, msg, sizeof(msg) - 1);
    val = 42;
}
""")
        elf_rv = tmp / "semi_rv32.elf"
        cmd_rv = [
            str(ZEROCC),
            str(c_src_rv),
            "--target", "riscv32",
            "--semihosting",
            "-T", str(ld_script),
            "-o", str(elf_rv)
        ]
        res = subprocess.run(cmd_rv, capture_output=True, text=True)
        assert res.returncode == 0, f"Compilation failed: {res.stderr}\n{res.stdout}"

        sim_res = run_rv32_sim(elf_rv, max_cycles=10000)
        assert "RISCV_SEMI_OK" in sim_res["uart_output"], f"Semihosting output mismatch: '{sim_res['uart_output']}'"
        print("ok   baremetal semihosting execution (RISC-V 32 slli/ebreak/srai SYS_WRITE sequence)")

        # 2. Cortex-M Thumb Semihosting
        c_src_thumb = tmp / "semi_thumb.c"
        c_src_thumb.write_text("""
extern int zeroc_rt_write(int fd, const void *buf, unsigned long count);
void Reset_Handler(void) {
    const char msg[] = "THUMB_SEMI_OK";
    zeroc_rt_write(1, msg, sizeof(msg) - 1);
}
""")
        elf_thumb = tmp / "semi_thumb.elf"
        cmd_thumb = [
            str(ZEROCC),
            str(c_src_thumb),
            "--target", "thumb",
            "--semihosting",
            "-o", str(elf_thumb)
        ]
        res2 = subprocess.run(cmd_thumb, capture_output=True, text=True)
        assert res2.returncode == 0, f"Compilation failed: {res2.stderr}\n{res2.stdout}"

        with open(elf_thumb, "rb") as f:
            data = f.read()
        # Assert bkpt 0xab (0xbeab) is present in the binary
        assert b"\xab\xbe" in data, "bkpt #0xab (0xbeab) instruction missing in Thumb semihosting ELF"
        print("ok   baremetal semihosting emission (ARM Thumb-2 bkpt #0xab instruction)")

def test_unknown_region_diagnostic():
    # Sprint 935: a script section assigned to a nonexistent region must
    # fail loudly instead of silently landing at VMA 0.
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        ld_path = tmp / "bad_region.ld"
        ld_path.write_text("""
MEMORY {
    ROM (rx)  : ORIGIN = 0x08000000, LENGTH = 256K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}
ENTRY(Reset_Handler)
SECTIONS {
    .text : { *(.text*) } > ROM
    .data : { *(.data*) } > NOSUCH AT> ROM
    .bss (NOLOAD) : { *(.bss*) } > RAM
}
""")
        c_path = tmp / "main.c"
        c_path.write_text("int my_data = 42;\nvoid Reset_Handler(void) { my_data++; }\n")
        res = subprocess.run([str(ZEROCC), str(c_path), "-T", str(ld_path),
                              "-o", str(tmp / "bad.elf")],
                             capture_output=True, text=True)
        assert res.returncode != 0, "Expected link to fail on unknown region"
        assert "unknown memory region NOSUCH" in res.stderr, \
            f"Expected unknown-region diagnostic, got: {res.stderr}"
        print("ok   unknown memory region diagnostic")


def test_explicit_vma():
    # Sprint 936: explicit section address honored; following region
    # section must not overlap it.
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        ld_path = tmp / "explicit.ld"
        ld_path.write_text("""
MEMORY {
    ROM (rx)  : ORIGIN = 0x08000000, LENGTH = 256K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}
ENTRY(Reset_Handler)
SECTIONS {
    .text 0x08001000 : { *(.text*) } > ROM
    .rodata : { *(.rodata*) } > ROM
    .data : { *(.data*) } > RAM AT> ROM
    .bss (NOLOAD) : { *(.bss*) } > RAM
}
""")
        c_path = tmp / "main.c"
        c_path.write_text(
            '__attribute__((section(".rodata"))) const int ro = 7;\n'
            "int my_data = 42; int my_bss;\n"
            "void Reset_Handler(void) { my_bss = my_data + ro; }\n")
        out = tmp / "explicit.elf"
        res = subprocess.run([str(ZEROCC), str(c_path), "-T", str(ld_path),
                              "-o", str(out)], capture_output=True, text=True)
        assert res.returncode == 0, f"link failed: {res.stderr}"
        elf = parse_elf(out)
        assert elf["syms"]["Reset_Handler"]["value"] == 0x08001000, \
            f"explicit VMA ignored: {elf['syms']['Reset_Handler']['value']:#x}"
        assert elf["syms"]["ro"]["value"] >= 0x08001000, \
            f"rodata overlaps explicit .text: {elf['syms']['ro']['value']:#x}"
        print("ok   explicit section VMA honored, region cursor advanced")


def test_noload_canonical_data():
    # Sprint 937: .data (NOLOAD) extent (incl. ARM GOT reserve) must be
    # accounted as memsz: _edata past _sdata, .bss must not overlap.
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        ld_path = tmp / "noload.ld"
        ld_path.write_text("""
MEMORY {
    ROM (rx)  : ORIGIN = 0x08000000, LENGTH = 256K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}
ENTRY(Reset_Handler)
SECTIONS {
    .text : { *(.text*) } > ROM
    .rodata : { *(.rodata*) } > ROM
    .data (NOLOAD) : { _sdata = .; *(.data*) _edata = .; } > RAM
    .bss (NOLOAD) : { _sbss = .; *(.bss*) _ebss = .; } > RAM
}
""")
        c_path = tmp / "main.c"
        c_path.write_text(
            "int my_data = 42; int my_bss;\n"
            "void Reset_Handler(void) { my_bss = my_data; }\n")
        out = tmp / "noload.elf"
        res = subprocess.run([str(ZEROCC), "--target", "thumb", str(c_path),
                              "-T", str(ld_path), "-o", str(out)],
                             capture_output=True, text=True)
        assert res.returncode == 0, f"link failed: {res.stderr}"
        elf = parse_elf(out)
        s = elf["syms"]
        assert s["_edata"]["value"] > s["_sdata"]["value"], \
            f"_edata not past _sdata: {s['_sdata']['value']:#x}..{s['_edata']['value']:#x}"
        assert s["_sbss"]["value"] >= s["_edata"]["value"], \
            f".bss overlaps NOLOAD .data: sbss {s['_sbss']['value']:#x} edata {s['_edata']['value']:#x}"
        # Sprint 1443: .data inputs stay in the NOLOAD .data extent
        # (zerocc emits zero-init my_bss as .data); before, NOLOAD
        # routing folded them into .bss past _edata.
        assert s["_sdata"]["value"] <= s["my_data"]["value"] < s["_edata"]["value"]
        assert s["_sdata"]["value"] <= s["my_bss"]["value"] < s["_edata"]["value"]
        print("ok   NOLOAD canonical .data extent accounted, .bss after _edata")


def test_noload_canonical_sections():
    # Sprint 1443: (NOLOAD) on canonical .text/.rodata/.data routes
    # to that output section as SHT_NOBITS with memsz accounted.
    # Before: .text (NOLOAD) segfaulted zerocc, .rodata (NOLOAD)
    # silently folded into .bss (value 0, RAM address), and .data
    # (NOLOAD) contents likewise landed in .bss.
    mem = """
MEMORY {
    ROM (rx)  : ORIGIN = 0x08000000, LENGTH = 256K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}
ENTRY(Reset_Handler)
"""
    body = {
        ".text": ".text (NOLOAD) : { *(.text*) } > ROM\n"
                 "    .rodata : { *(.rodata*) } > ROM\n"
                 "    .data : { *(.data*) } > RAM AT> ROM\n"
                 "    .bss : { *(.bss*) } > RAM\n",
        ".rodata": ".text : { *(.text*) } > ROM\n"
                   "    .rodata (NOLOAD) : { *(.rodata*) } > ROM\n"
                   "    .data : { *(.data*) } > RAM AT> ROM\n"
                   "    .bss : { *(.bss*) } > RAM\n",
        ".data": ".text : { *(.text*) } > ROM\n"
                 "    .rodata : { *(.rodata*) } > ROM\n"
                 "    .data (NOLOAD) : { *(.data*) } > RAM\n"
                 "    .bss : { *(.bss*) } > RAM\n",
    }
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        c_path = tmp / "main.c"
        c_path.write_text(
            '__attribute__((section(".rodata"))) const int ro = 7;\n'
            "int dat = 42; int bssv;\n"
            "void Reset_Handler(void) { bssv = dat + ro; }\n")
        for sec_name, sections in body.items():
            ld_path = tmp / "noload.ld"
            ld_path.write_text(mem + "SECTIONS {\n    " + sections + "}\n")
            out = tmp / "noload.elf"
            res = subprocess.run([str(ZEROCC), "--target", "thumb",
                                  str(c_path), "-T", str(ld_path),
                                  "-o", str(out)],
                                 capture_output=True, text=True, timeout=10)
            assert res.returncode == 0, \
                f"{sec_name} (NOLOAD) link failed rc={res.returncode}: {res.stderr}"
            elf = parse_elf(out)
            secs = {s["name"]: s for s in elf["shdrs"] if s["name"]}
            assert sec_name in secs, f"{sec_name} section missing: {list(secs)}"
            sec = secs[sec_name]
            assert sec["type"] == 8, \
                f"{sec_name} (NOLOAD) type {sec['type']} != SHT_NOBITS"
            assert sec["size"] > 0, f"{sec_name} (NOLOAD) memsz is 0"
            syms = elf["syms"]
            # Symbols stay in their canonical region/section.
            assert 0x08000000 <= syms["ro"]["value"] < 0x08040000, \
                f"ro outside ROM: {syms['ro']['value']:#x}"
            assert syms["dat"]["value"] >= 0x20000000, \
                f"dat outside RAM: {syms['dat']['value']:#x}"
            assert syms["Reset_Handler"]["value"] & ~1 >= 0x08000000
        # Non-canonical NOLOAD cannot be honored: diagnose, not ignore.
        ld_path = tmp / "bad_noload.ld"
        ld_path.write_text(
            mem + "SECTIONS {\n"
            "    .text : { *(.text*) } > ROM\n"
            "    .mysec (NOLOAD) : { *(.rodata*) } > ROM\n"
            "    .data : { *(.data*) } > RAM AT> ROM\n"
            "    .bss : { *(.bss*) } > RAM\n}\n")
        res = subprocess.run([str(ZEROCC), "--target", "thumb",
                              str(c_path), "-T", str(ld_path),
                              "-o", str(tmp / "bad.elf")],
                             capture_output=True, text=True, timeout=10)
        assert res.returncode != 0 and ".mysec" in res.stderr, \
            f"non-canonical NOLOAD not diagnosed: rc={res.returncode} {res.stderr}"
        print("ok   NOLOAD canonical .text/.rodata/.data, non-canonical diagnosed")


def test_overlay_diagnostic_no_hang():
    # Sprint 948: OVERLAY must diagnose, not hang. Its nested braces
    # used to leave a stray '}' that the top-level token skip never
    # advanced past (infinite loop). Timeout guards the regression.
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        c_path = tmp / "main.c"
        c_path.write_text("int my_data = 42;\nvoid Reset_Handler(void) { my_data++; }\n")
        for name, script, needle in (
            ("overlay", """
MEMORY { RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K }
ENTRY(Reset_Handler)
SECTIONS { OVERLAY 0x20000000 : { .ov1 { *(.text) } } > RAM }
""", "OVERLAY"),
            ("stray_brace", """
MEMORY { RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K }
ENTRY(Reset_Handler)
SECTIONS { .text : { *(.text) } > RAM } }
""", "unexpected"),
        ):
            ld_path = tmp / (name + ".ld")
            ld_path.write_text(script)
            try:
                res = subprocess.run([str(ZEROCC), str(c_path), "--target", "thumb",
                                      "-T", str(ld_path), "-o", str(tmp / (name + ".elf"))],
                                     capture_output=True, text=True, timeout=10)
            except subprocess.TimeoutExpired:
                raise AssertionError(f"{name}: linker script parse hung (Sprint 948)")
            assert res.returncode != 0, f"{name}: expected link to fail, got rc=0"
            assert needle in res.stderr, \
                f"{name}: expected diagnostic naming {needle}, got: {res.stderr}"
        print("ok   OVERLAY / stray-brace linker script diagnostic (no hang)")


def test_unsupported_script_constructs():
    # Sprint 950: unsupported GNU linker-script constructs must
    # diagnose + fail, never silently ignore. Canonical patterns
    # (*(.text*) etc.) and /DISCARD/ of note sections stay accepted.
    mem = "MEMORY { RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K }\nENTRY(Reset_Handler)\n"
    cases = [
        ("phdrs", "PHDRS { text PT_LOAD; }\n" + mem +
         "SECTIONS { .text : { *(.text) } > RAM :text }", "PHDRS"),
        ("sort", mem + "SECTIONS { .text : { SORT_BY_NAME(*(.text)) } > RAM }",
         "SORT_BY_NAME"),
        ("keep_sort", mem +
         "SECTIONS { .text : { KEEP(SORT_BY_NAME(*(.text))) } > RAM }", "SORT"),
        ("wildcard_noncanon", mem +
         "SECTIONS { .text : { *(.zzz*) } > RAM }", ".zzz*"),
        ("file_pattern", mem +
         "SECTIONS { .text : { main.o(.text) } > RAM }", "main.o"),
        ("assert", mem +
         "SECTIONS { .text : { *(.text) } > RAM ASSERT(0, \"boom\") }", "ASSERT"),
        ("input", "INPUT(main.o)\n" + mem +
         "SECTIONS { .text : { *(.text) } > RAM }", "INPUT"),
        ("group", "GROUP(main.o)\n" + mem +
         "SECTIONS { .text : { *(.text) } > RAM }", "GROUP"),
        ("create_obj", "CREATE_OBJECT_SYMBOLS\n" + mem +
         "SECTIONS { .text : { *(.text) } > RAM }", "CREATE_OBJECT_SYMBOLS"),
        ("long_data", mem +
         "SECTIONS { .text : { *(.text) LONG(0x12345678) } > RAM }", "LONG"),
        ("quad_data", mem +
         "SECTIONS { .text : { *(.text) QUAD(1) } > RAM }", "QUAD"),
        ("fill", mem + "SECTIONS { .text : { *(.text) } > RAM =0xff }", "=fill"),
        ("fill_expr", mem +
         "SECTIONS { .text : { *(.text) FILL(0xff) } > RAM }", "FILL"),
        ("output_format", "OUTPUT_FORMAT(elf32-littlearm)\n" + mem +
         "SECTIONS { .text : { *(.text) } > RAM }", "OUTPUT_FORMAT"),
        ("type_attr", mem +
         "SECTIONS { .text (TYPE = SHT_PROGBITS) : { *(.text) } > RAM }", "TYPE"),
        ("exclude", mem +
         "SECTIONS { .text : { EXCLUDE_FILE(main.o) *(.text) } > RAM }",
         "EXCLUDE_FILE"),
        ("loc_counter", mem +
         "SECTIONS { .text : { *(.text) . = . + 16; } > RAM }", "location counter"),
        ("top_assign", "__heap_size = 0x400;\n" + mem +
         "SECTIONS { .text : { *(.text) } > RAM }", "__heap_size"),
    ]
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        c_path = tmp / "main.c"
        c_path.write_text("int my_data = 42;\nvoid Reset_Handler(void) { my_data++; }\n")
        for name, script, needle in cases:
            ld_path = tmp / (name + ".ld")
            ld_path.write_text(script + "\n")
            try:
                res = subprocess.run([str(ZEROCC), str(c_path), "--target", "thumb",
                                      "-T", str(ld_path), "-o", str(tmp / (name + ".elf"))],
                                     capture_output=True, text=True, timeout=10)
            except subprocess.TimeoutExpired:
                raise AssertionError(f"{name}: linker script parse hung")
            assert res.returncode != 0, f"{name}: expected failure, got rc=0"
            assert needle in res.stderr, \
                f"{name}: expected diagnostic naming {needle}, got: {res.stderr}"
        # Positive control: canonical patterns + /DISCARD/ notes accepted.
        ld_path = tmp / "ok.ld"
        ld_path.write_text(mem + "SECTIONS { .text : { *(.text*) } > RAM "
                           "/DISCARD/ : { *(.note*) *(.eh_frame*) } }\n")
        res = subprocess.run([str(ZEROCC), str(c_path), "--target", "thumb",
                              "-T", str(ld_path), "-o", str(tmp / "ok.elf")],
                             capture_output=True, text=True, timeout=10)
        assert res.returncode == 0, f"canonical script rejected: {res.stderr}"
        print("ok   unsupported linker-script constructs diagnosed")

def test_script_validation_1464():
    # Sprint 1464: script constructs honored or diagnosed -- overlap,
    # outside-region, unknown AT> on nobits, custom sections, explicit
    # address without MEMORY, reversed order, parser crashes.
    mem = ("MEMORY { ROM (rx) : ORIGIN = 0x08000000, LENGTH = 256K\n"
           "         RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K }\n"
           "ENTRY(Reset_Handler)\n")
    cases = [
        ("overlap_vma", mem + "SECTIONS { .text 0x08000000 : { *(.text*) } > ROM\n"
         " .rodata 0x08000000 : { *(.rodata*) } > ROM }", "overlap"),
        ("overlap_lma", mem + "SECTIONS { .text : { *(.text*) } > ROM\n"
         " .data : AT(0x08000000) { *(.data*) } > RAM AT > ROM }", "load image"),
        ("outside_region", mem + "SECTIONS { .text 0x07fff000 : { *(.text*) } > ROM }",
         "outside its memory region"),
        ("unknown_at_bss", mem + "SECTIONS { .text : { *(.text*) } > ROM\n"
         " .bss (NOLOAD) : { *(.bss*) } > RAM AT> NOPE }", "unknown memory region NOPE"),
        ("custom_section", mem + "SECTIONS { .text : { *(.text*) } > ROM\n"
         " .mydata 0x20001000 : { *(.data*) } > RAM }", "unsupported"),
        ("explicit_no_memory", "SECTIONS { .text 0x08001000 : { *(.text*) } }",
         "no MEMORY"),
        ("reversed_rx", mem + "SECTIONS { .text 0x08001000 : { *(.text*) } > ROM\n"
         " .rodata 0x08000000 : { *(.rodata*) } > ROM }", "reversed RX"),
        ("at_symbol_expr", mem + "SECTIONS { .text : { *(.text*) } > ROM\n"
         " .data : AT(_sidata) { *(.data*) } > RAM }", "invalid AT expression"),
        ("origin_unknown", mem + "SECTIONS { .text ORIGIN(NOPE) : { *(.text*) } > ROM }",
         "invalid address expression"),
        ("duplicate_section", mem + "SECTIONS { .text : { *(.text*) } > ROM\n"
         " .text : { *(.text*) } > ROM }", "duplicate section"),
        ("subalign_nonpow2", mem + "SECTIONS { .text : SUBALIGN(3) { *(.text*) } > ROM }",
         "SUBALIGN 3"),
        ("common_in_text", mem + "SECTIONS { .text : { *(.text*) *(COMMON) } > ROM }",
         "*(COMMON)"),
    ]
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        c_path = tmp / "main.c"
        c_path.write_text(
            '__attribute__((section(".rodata"))) const int ro = 7;\n'
            "int my_data = 42; int my_bss;\n"
            "void Reset_Handler(void) { my_bss = my_data + ro; }\n")
        for name, script, needle in cases:
            ld_path = tmp / f"{name}.ld"
            ld_path.write_text(script + "\n")
            res = subprocess.run([str(ZEROCC), str(c_path), "-T", str(ld_path),
                                  "-o", str(tmp / f"{name}.elf")],
                                 capture_output=True, text=True, timeout=30)
            assert res.returncode != 0, f"{name}: expected link failure"
            assert needle in res.stderr, \
                f"{name}: expected {needle!r} in stderr, got: {res.stderr}"
        print("ok   script validation diagnostics (1464)")


def main():
    print("=== ZeroCC Baremetal CPU Scope Verification ===")
    assert ZEROCC.exists(), f"Compiler binary {ZEROCC} does not exist"

    test_baremetal_preproc()
    test_interrupt_handlers()
    test_cortex_m_vector_table()
    test_board_triples()
    test_baremetal_semihosting()
    test_overflow_check()
    test_extended_linker_script()
    test_linker_script_expressions()
    test_unknown_region_diagnostic()
    test_explicit_vma()
    test_noload_canonical_data()
    test_noload_canonical_sections()
    test_overlay_diagnostic_no_hang()
    test_unsupported_script_constructs()
    test_script_validation_1464()

    for isa in ("x86-64", "aarch64", "aarch32", "thumb", "riscv32", "riscv64"):
        test_baremetal_pipeline(isa)

    test_baremetal_execution()
    test_missing_startup_is_an_error()

    print("\nAll baremetal CPU scope verification tests PASSED.")

if __name__ == "__main__":
    main()
