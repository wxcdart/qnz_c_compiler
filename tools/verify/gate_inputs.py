"""Audited input closures for the eight structural opcode-table commands.

These commands inspect C and test data as text; they do not compile it. C
execution gates stay uncached in shared mode until their generated build
products, actual depfile membership and runtime dependencies can be proved.
"""
from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import sysconfig

VERIFY = "tools/verify/"
COMMON = ("Makefile", "tools/__init__.py", "tools/verify/gate_cache.py",
          "tools/verify/gate_inputs.py", "tools/verify/gate_tickets.py",
          "tools/verify/__init__.py")
IR = "src/zero_cc/ir/"
OPCODE = tuple(IR + name for name in ("ir.h", "ir_opcode_names.h", "ir_opcode_sig.h",
                                     "ir_opcode_class.h", "zir_print.c", "zir_ops.h"))
OPCODE += ("README.md", "docs/ir_text_format.md", "test/unit/zir_print_test.c",
           "test/driver/fib.zir", "test/driver/mixed.zir", "test/zir_parity/int_ops.zir",
           "test/zir_parity/fp_ops.zir")
OPCODE += tuple(VERIFY + name for name in ("readme_ir_counts.py", "opcode_table_check.py",
                "hosted_ir_registry_check.py", "opcode_names_baseline.txt", "hosted_v1_ops.txt",
                "hosted_ir_registry.tsv"))
NATIVE_LEDGER = ("README.md", VERIFY + "readme_result_ledger.py")
CONTRACT = (IR + "ir.h", IR + "ir.c", IR + "ir_verify.c", VERIFY + "ir_contract_check.py")
BACKEND = ("README.md", "docs/okf/isa-backends.md", VERIFY + "backend_support.json",
           VERIFY + "backend_matrix.py")
BACKEND += tuple("src/zero_cc/isa/" + f for f in (
    "backend_registry.c", "x86/x86_64.c", "aarch64/aarch64.c", "aarch32/aarch32.c",
    "riscv/riscv64.c", "riscv/riscv32.c"))


@dataclass(frozen=True)
class Spec:
    gate: str
    script: str
    files: tuple
    args: tuple = ()
    prefixes: tuple = ()

    def recipe(self):
        return " ".join(("python3", VERIFY + self.script, *self.args))


SPECS = (
    Spec("readme-ir", "readme_ir_counts.py", OPCODE, ("--check",)),
    Spec("readme-ir-fixture", "test_readme_ir_counts.py", OPCODE),
    Spec("readme-results", "readme_result_ledger.py", NATIVE_LEDGER, ("--check",),
         ("docs/results/native/",)),
    Spec("readme-results-fixture", "test_readme_result_ledger.py", NATIVE_LEDGER),
    Spec("ir-contract", "ir_contract_check.py", CONTRACT),
    Spec("ir-contract-fixture", "test_ir_contract_check.py", CONTRACT),
    Spec("backend-support", "backend_matrix.py", BACKEND, ("--check",)),
    Spec("backend-support-fixture", "test_backend_matrix.py", BACKEND),
)


class Unproven(ValueError):
    """Inputs were not independently established: run without ticket reuse."""


def feed(digest, data):
    digest.update(len(data).to_bytes(8, "big"))
    digest.update(data)


def digest_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.digest()


def tool_identity(env):
    """Bind interpreter, stdlib, loaded native libraries and recipe evaluator."""
    make_bin = shutil.which("make", path=env["PATH"])
    if sys.platform != "linux" or not make_bin:
        raise Unproven("unreviewed host toolchain")
    python = Path(sys.executable).resolve(strict=True)
    make = Path(make_bin).resolve(strict=True)
    store = Path(sysconfig.get_path("stdlib"))
    digest = hashlib.sha256()
    for value in ("zc-structural-tools-v1", sys.version, platform.machine(),
                  platform.release(), platform.libc_ver()[1], repr(sorted(env.items()))):
        feed(digest, value.encode())
    extensions = sorted((store / "lib-dynload").glob("*.so"))
    if not extensions:
        raise Unproven("dynamic standard library not identified")
    seen_libs = set()
    for program in (python, make, *extensions):
        feed(digest, digest_file(program))
        deps = subprocess.run(["/usr/bin/ldd", str(program)], capture_output=True,
                              text=True, check=True, env=env, timeout=5).stdout
        if "not found" in deps:
            raise Unproven("toolchain library not found")
        libs = re.findall(r"(^\s*/\S+|=> /\S+)", deps, re.M)
        for lib in sorted({match.split()[-1] for match in libs}):
            if lib not in seen_libs:
                seen_libs.add(lib)
                feed(digest, Path(lib).name.encode())
                feed(digest, digest_file(Path(lib)))
    for filename in sorted(p for p in store.rglob("*") if p.is_file()):
        # -S excludes site-installed modules; they are not execution inputs.
        rel = filename.relative_to(store)
        if {"dist-packages", "site-packages"} & set(rel.parts):
            continue
        feed(digest, rel.as_posix().encode())
        feed(digest, digest_file(filename))
    return digest.hexdigest()


def git(root, *args):
    return subprocess.run(["git", *args], cwd=root, capture_output=True,
                          check=True, timeout=8).stdout


def tree_members(root, head):
    rows = git(root, "ls-tree", "-rz", "--full-tree", head).split(b"\0")
    entries = {}
    for row in filter(None, rows):
        meta, name = row.split(b"\t", 1)
        mode, kind, oid = meta.split()
        entries[os.fsdecode(name)] = (mode, kind, oid)
    return entries


def input_set(entries, spec, toolchain):
    names = {*COMMON, *spec.files, VERIFY + spec.script}
    for prefix in spec.prefixes:
        matches = {n for n in entries if n.startswith(prefix)}
        if not matches:
            raise Unproven(f"missing input directory: {prefix}")
        names.update(matches)
    digest = hashlib.sha256()
    for field in ("zc-gate-inputs-v1", spec.gate, spec.recipe(), toolchain):
        feed(digest, field.encode())
    result = {}
    for name in sorted(names):
        mode, kind, oid = entries.get(name, (None, None, None))
        if kind != b"blob" or mode not in {b"100644", b"100755"}:
            raise Unproven(f"missing or non-regular input: {name}")
        path = Path(name)
        if path.is_absolute() or ".." in path.parts:
            raise Unproven("unsafe snapshot path")
        for field in (os.fsencode(name), mode, oid):
            feed(digest, field)
        result[name] = (mode, oid)
    return digest.hexdigest(), result


AUDITED = {
    'Makefile':
        'c7ae688205a12bc4eae6d7abd164ad4cd7d8b590999cae830c654ecc2aed49be',
    'tools/__init__.py':
        '51d5fecb4fddd00994a9c4a66d1b7fba6fe012ca3e4accb6c92e5534c5123658',
    'tools/verify/__init__.py':
        'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855',
    'tools/verify/readme_ir_counts.py':
        '45c41157b66fa5c40830c2f92bf2e02d26dd7a32f104fb3ebfebbf93d6823b04',
    'tools/verify/test_readme_ir_counts.py':
        'c58ec2eefa9efa1308b5eeb120a63c3a9364c6c68e567f61f0864fdc97a8ddaa',
    'tools/verify/readme_result_ledger.py':
        'e381c2701c44ce3991801c06d9f66979d970b2f167fe821477f9e8c53f827fd8',
    'tools/verify/test_readme_result_ledger.py':
        '84d47043a9cfd27db297c26971735189fdd2f76b846ab762b1ee3c15b2314a76',
    'tools/verify/ir_contract_check.py':
        '809c90f197855af3faab483a6d8d91c6e4d1fc790ef5cb1e9495d4c884da7d67',
    'tools/verify/test_ir_contract_check.py':
        'a1a5845354394ceab5acdd3481d0d4eca25303fb814574ba1f7a32335229b9b6',
    'tools/verify/backend_matrix.py':
        'f72583ec542b6ab5bcfc057b71dc4d7fe89e47d49a4b6a7f5535b3d3b469a087',
    'tools/verify/test_backend_matrix.py':
        '3e9979a1e1f2e13013c327f856f2c1e38c936e3b59a69842fdcb63f4e8f88001',
    'tools/verify/opcode_table_check.py':
        '48a72864b39750950eec0a6779facc48221ed35fff5f2c06590c9450f3641ee1',
    'tools/verify/hosted_ir_registry_check.py':
        '59173b2ae3133fdfe30f450348fb971077e1dd139b5aeeb37e0e7a45057d3992',
}


def check_inputs(root, entries, members):
    # Changed executable logic must be re-audited, not merely keyed differently.
    for name in members:
        path = root / name
        if path.is_symlink() or not path.is_file():
            raise Unproven(f"non-regular checkout input: {name}")
        # Raw bytes also catch checkout filters and assume-unchanged index entries.
        data = path.read_bytes()
        if data != git(root, "cat-file", "blob", entries[name][2].decode("ascii")):
            raise Unproven(f"checkout differs from frozen input: {name}")
        if name in AUDITED and hashlib.sha256(data).hexdigest() != AUDITED[name]:
            raise Unproven(f"executable input needs re-audit: {name}")


def snapshot(root, dest, members):
    """Materialize exact blob bytes; no archive filters or worktree files."""
    for name, (mode, oid) in members.items():
        path = dest / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(git(root, "cat-file", "blob", oid.decode("ascii")))
        path.chmod(0o755 if mode == b"100755" else 0o644)
