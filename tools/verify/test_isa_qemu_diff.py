#!/usr/bin/env python3
"""Sprint 986 fixture: isa_qemu_diff shard merge determinism.

Worker results arriving in any completion order must merge into the
exact serial output: ISA sections in request order, fixtures sorted,
counts per ISA. Run directly or via make check-claims.
"""
import os
import random
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools.verify import isa_qemu_diff as sweep
from tools.verify.isa_qemu_diff import merge_results

ISAS = ["aarch64", "riscv64"]
TESTS = ["01_a.c", "02_b.c", "03_c.c"]
RESULTS = [
    ("aarch64", "01_a.c", "ok", "  ok         01_a.c rc=0"),
    ("aarch64", "02_b.c", "mismatch", "  MISMATCH   02_b.c zc=<1> ref=<0>"),
    ("aarch64", "03_c.c", "skip", "  skip(isa)  03_c.c"),
    ("riscv64", "01_a.c", "timeout", "  TIMEOUT    01_a.c"),
    ("riscv64", "02_b.c", "build-fail", "  BUILD-FAIL 02_b.c (boom)"),
    ("riscv64", "03_c.c", "ok", "  ok         03_c.c rc=0"),
]


def check_reference_modes():
    cfg = sweep.ISAS["riscv32"]
    probe = Path("probe.c")
    with patch.object(sweep, "run", return_value=SimpleNamespace(
            returncode=0, stdout="#define __SIZEOF_INT128__ 16\n")):
        assert sweep.reference_has_int128(cfg, probe)
    with patch.object(sweep, "run", return_value=SimpleNamespace(
            returncode=0, stdout="#define __SIZEOF_POINTER__ 4\n")):
        assert not sweep.reference_has_int128(cfg, probe)
    with patch.object(sweep, "run", return_value=None):
        try:
            sweep.reference_has_int128(cfg, probe)
        except sweep.QemuSmokeError:
            pass
        else:
            raise AssertionError("a failed capability probe must not select an oracle")
    with patch.object(sweep, "run") as run:
        src = Path("166_atomic_ll_ilp32.c")
        sweep.build_ref("riscv32", cfg, src, Path("test"))
        assert run.call_args.args[0][-2:] == ["-lc", "-latomic"]
        sweep.build_ref("aarch32", sweep.ISAS["aarch32"], src, Path("test"))
        assert "-latomic" not in run.call_args.args[0]
        sweep.build_ref("riscv32", cfg, Path("07_float.c"), Path("test"))
        assert "-latomic" not in run.call_args.args[0]


def check_stock_rv32_wrapper():
    setup = (sweep.REPO / "tools/toolchain/setup_musl_cross.sh").read_text()
    template = setup.split("<<'RVEOF'\n", 1)[1].split("\nRVEOF\n", 1)[0]
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        gcc = root / "riscv64-linux-gnu-gcc"
        gcc.write_text("#!/bin/sh\n"
                       "printf '%s\\n' \"$*\" >> \"$ARGS_LOG\"\n"
                       "if [ \"$1\" = -march=rv32gc ] && [ \"$2\" = -mabi=ilp32d ]; then exit 0; fi\n"
                       "exit 99\n")
        gcc.chmod(0o755)
        archive = root / "libatomic.a"
        wrapper = root / "musl-gcc-riscv32"
        wrapper.write_text(template.replace("__PREFIX__", tmp).replace("__GCCINC__", tmp)
                           .replace("__LIBATOMIC__", str(archive)))
        probe = root / "probe.c"
        probe.touch()
        log = root / "gcc-args"
        env = {**os.environ, "PATH": tmp + os.pathsep + os.environ["PATH"],
               "ARGS_LOG": str(log)}
        command = ["bash", str(wrapper)]
        result = subprocess.run([*command, "-dM", "-E", "-x", "c", str(probe)],
                                env=env, check=False, capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        calls = log.read_text().splitlines()
        assert len(calls) == 1 and "-dM -E -x c" in calls[0], calls
        assert " -c " not in calls[0] and "/Scrt1.o" not in calls[0], calls

        # Exercise the generated wrapper, not only the Python runner arguments.
        readelf = root / "readelf"
        readelf.write_text("#!/bin/sh\n"
                           "[ -f \"$2\" ] || exit 1\n"
                           "cat \"$2\"\n")
        readelf.chmod(0o755)
        args = [*command, "-static", str(probe), "-o", str(root / "output"), "-lc"]
        for header in ("", "Class: ELF64\nMachine: RISC-V\nFlags: double-float ABI\n"):
            if header:
                archive.write_text(header)
            result = subprocess.run([*args, "-latomic"], env=env,
                                    check=False, capture_output=True, text=True)
            assert result.returncode == 2 and "expected an ELF32" in result.stderr, result
        assert log.read_text().splitlines() == calls
        archive.write_text("Class: ELF32\nMachine: RISC-V\nFlags: 0x5, RVC, double-float ABI\n")
        subprocess.run([*args, "-latomic"], env=env, check=True)
        compile_call, link_call = log.read_text().splitlines()[1:]
        assert " -c " in compile_call and "atomic" not in compile_call, compile_call
        assert f" {archive} {root}/lib/libc.a " in link_call, link_call
        subprocess.run(args, env=env, check=True)
        assert "libatomic" not in log.read_text().splitlines()[-1]


def check_oracle_comparison():
    name = "167_overflow128.c"
    success = SimpleNamespace(returncode=0)
    with TemporaryDirectory() as tmp, patch.object(sweep, "TEST_DIR", Path(tmp)):
        expected = Path(tmp) / "167_overflow128.ilp32.stdout"
        expected.write_bytes(b"42\n")
        job = ("riscv32", name, tmp, "2", 2, True, False)
        with patch.object(sweep, "build_zerocc", return_value=success), \
                patch.object(sweep, "build_ref", return_value=None) as ref, \
                patch.object(sweep, "run_exe") as run:
            run.return_value = b"42\n", 0, False
            _, _, kind, line = sweep.run_one((*job, True))
            assert kind == "ok" and "ILP32 output oracle" in line
            run.return_value = b"41\n", 0, False
            assert sweep.run_one((*job, True))[2] == "mismatch"
            run.return_value = b"42\n", 1, False
            assert sweep.run_one((*job, True))[2] == "mismatch"
            run.return_value = b"42\n", 0, True
            assert sweep.run_one((*job, True))[2] == "timeout"
            expected.unlink()
            assert sweep.run_one((*job, True))[2] == "build-fail"
            ref.assert_not_called()
            assert sweep.run_one((*job, False))[2] == "build-fail"
            ref.assert_called_once()


def main():
    check_reference_modes()
    check_stock_rv32_wrapper()
    check_oracle_comparison()
    print("test_isa_qemu_diff: reference capability, scoped atomic link and ILP32 oracle checks ok")
    lines, counts = merge_results(ISAS, TESTS, RESULTS)
    assert counts["aarch64"] == {"ok": 1, "mismatch": 1, "timeout": 0,
                                  "build-fail": 0}, counts
    assert counts["riscv64"] == {"ok": 1, "mismatch": 0, "timeout": 1,
                                  "build-fail": 1}, counts
    body = [l for l in lines if l.startswith("  ") and "tests)" not in l]
    assert body == [r[3] for r in RESULTS], body
    # Any completion order merges identically.
    for seed in range(20):
        shuffled = RESULTS[:]
        random.Random(seed).shuffle(shuffled)
        lines2, counts2 = merge_results(ISAS, TESTS, shuffled)
        assert lines2 == lines and counts2 == counts, seed
    print("test_isa_qemu_diff: merge determinism ok (21 orders)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
