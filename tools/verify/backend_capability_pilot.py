#!/usr/bin/env python3
"""Strict, bounded RV64 VSETVLI proof for one manifest operation, not all RVV."""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root
from tools.verify import backend_matrix


def require_tool(*names):
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    raise ValueError(f"missing prerequisite: {' or '.join(names)}; execution unverified")


def run(*args):
    return subprocess.run(args, check=True, text=True, stdout=subprocess.PIPE,
                          timeout=25).stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zerocc", type=Path, required=True)
    args = parser.parse_args()
    repo = find_repo_root()
    try:
        profiles, _, capabilities = backend_matrix.load_support(repo)
        raw = capabilities["linux-riscv64", "rvv-vsetvli", "raw"]
        text = capabilities["linux-riscv64", "rvv-vsetvli", "text"]
        target = profiles[raw["profile"]]["backend"]
        qemu = require_tool("qemu-riscv64", "qemu-riscv64-static")
        gcc = require_tool("riscv64-linux-gnu-gcc")
        objdump = require_tool("riscv64-linux-gnu-objdump")
        fixture = repo / "test/rvv_qemu/rvv_vsetvl.c"
        zc = args.zerocc.resolve()
        with tempfile.TemporaryDirectory(prefix="zerocc-vsetvli-") as tmp:
            root = Path(tmp)
            for opt in ("-O0", "-O3"):
                obj, binary, asm, assembled = (root / name for name in ("raw.o", "raw", "text.s", "text"))
                run(zc, "--target", target, raw["flag"], opt, "-c", fixture, "-o", obj)
                run(zc, "--target", target, raw["flag"], opt, fixture, "-o", binary)
                # Some binutils print an RVV word as .4byte when the raw ELF
                # lacks a V attribute. Read the disassembler's instruction
                # words in the fixture object, which cannot include libc.
                instructions = run(objdump, "-d", obj)
                words = re.findall(r"(?m)^\s*[0-9a-f]+:\s+([0-9a-f]{8})\s+", instructions)
                # VSETVLI: bit 31=0, funct3=111, opcode=1010111. This
                # excludes VSETIVLI and VSETVL.
                if not any(int(word, 16) & 0x8000707F == 0x7057 for word in words):
                    raise ValueError(f"{opt}: raw fixture object has no VSETVLI instruction word")
                run(zc, "--target", target, text["flag"], opt, "-S", fixture, "-o", asm)
                if not re.search(r"(?m)^\s*vsetvli\s", asm.read_text()):
                    raise ValueError(f"{opt}: text emission has no VSETVLI")
                run(gcc, "-march=rv64gcv", "-mabi=lp64d", "-static", "-no-pie", asm, "-o", assembled)
                for mode, output in (("raw", binary), ("text", assembled)):
                    run(qemu, "-cpu", "rv64,v=true,vlen=128,vext_spec=v1.0", output)
                    print(f"VSETVLI {target} {opt} {mode}: codegen and QEMU execution passed")
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        print(f"backend_capability_pilot: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
