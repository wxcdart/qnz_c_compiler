#!/usr/bin/env python3
"""Pinned Lua 5.4.9 x86-64 -O0/-O2/-O3 build + interpreter smoke gate (Sprint 778)."""

from __future__ import annotations

import argparse
import hashlib
import os
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()

LUA_VERSION = "5.4.9"
LUA_URL = f"https://www.lua.org/ftp/lua-{LUA_VERSION}.tar.gz"
# SHA-256 from the official lua.org download area listing.
LUA_SHA256 = "2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6"

# Core + library objects, mirroring CORE_O/LIB_O in Lua's src/Makefile.
CORE_SOURCES = [
    "lapi.c", "lcode.c", "lctype.c", "ldebug.c", "ldo.c", "ldump.c",
    "lfunc.c", "lgc.c", "llex.c", "lmem.c", "lobject.c", "lopcodes.c",
    "lparser.c", "lstate.c", "lstring.c", "ltable.c", "ltm.c",
    "lundump.c", "lvm.c", "lzio.c",
]
LIB_SOURCES = [
    "lauxlib.c", "lbaselib.c", "lcorolib.c", "ldblib.c", "liolib.c",
    "lmathlib.c", "loadlib.c", "loslib.c", "lstrlib.c", "ltablib.c",
    "lutf8lib.c", "linit.c",
]

SMOKE_SCRIPT = r"""
local out = {}
local function emit(s) out[#out + 1] = s end

emit("version=" .. _VERSION)

local function fib(n)
  if n < 2 then return n end
  return fib(n - 1) + fib(n - 2)
end
emit("fib=" .. fib(20))

emit("fmt=" .. string.format("%s-%d-%.2f", "lua", 42, 3.14159))
local sub, nsub = ("hello world world"):gsub("world", "Lua")
emit("gsub=" .. sub .. "/" .. nsub)
local k, v = string.match("key=123", "(%w+)=(%d+)")
emit("match=" .. k .. ":" .. v)
emit("upper=" .. string.upper("abc") .. string.rep("xy", 3))
local fs, fe = string.find("abcdef", "cd")
emit("find=" .. fs .. "-" .. fe)

local t = {5, 2, 8, 1}
table.sort(t)
table.insert(t, 3, 4)
emit("table=" .. table.concat(t, ",") .. "/" .. #t)
local sum = 0
for _, x in pairs({a = 10, b = 20, c = 12}) do sum = sum + x end
emit("pairs=" .. sum)

local vec = {}
vec.__add = function(a, b) return setmetatable({x = a.x + b.x, y = a.y + b.y}, vec) end
vec.__tostring = function(a) return "(" .. a.x .. "," .. a.y .. ")" end
local va = setmetatable({x = 1, y = 2}, vec)
local vb = setmetatable({x = 30, y = 40}, vec)
emit("vec=" .. tostring(va + vb))

local co = coroutine.wrap(function()
  for i = 1, 3 do coroutine.yield(i * i) end
  return "done"
end)
emit("coro=" .. co() .. "," .. co() .. "," .. co() .. "," .. co())

emit("math=" .. math.floor(-1.5) .. "/" .. string.format("%.1f", math.sqrt(144))
  .. "/" .. math.max(3, 9, 4) .. "/" .. string.format("%.5f", math.pi))
emit("int=" .. (7 // 2) .. "/" .. (-7 // 2) .. "/" .. (7 % 3)
  .. "/" .. (1 << 10) .. "/" .. (0xff & 0x0f) .. "/" .. (5 ~ 3))

local function counter()
  local c = 100
  return function() c = c + 1 return c end
end
local next_c = counter()
next_c()
emit("closure=" .. next_c())

local function vsum(...)
  local s = 0
  for i = 1, select("#", ...) do s = s + select(i, ...) end
  return s
end
emit("varargs=" .. vsum(1, 2, 3, 4, 5))

local ok, err = pcall(function() error("boom", 0) end)
emit("pcall=" .. tostring(ok) .. "/" .. err)
emit("load=" .. load("return 6 * 7")())
emit("utf8=" .. utf8.len("hello") .. "/" .. utf8.len(utf8.char(0x1F600)))

local acc = 0
for i = 1, 10 do
  if i % 2 == 0 then goto skip end
  acc = acc + i
  ::skip::
end
emit("goto=" .. acc)

local path = arg[1]
local f = assert(io.open(path, "w"))
f:write("line1\nline2\n42\n")
f:close()
local lines = {}
for line in io.lines(path) do lines[#lines + 1] = line end
emit("io=" .. table.concat(lines, "|"))

emit("osdate=" .. os.date("!%Y-%m-%d %H:%M:%S", 1700000000))
emit("osenv=" .. tostring(os.getenv("LUA_SMOKE_ENV")))
collectgarbage("collect")
emit("gc=ok")

print(table.concat(out, "\n"))
"""

EXPECTED_STDOUT = """\
version=Lua 5.4
fib=6765
fmt=lua-42-3.14
gsub=hello Lua Lua/2
match=key:123
upper=ABCxyxyxy
find=3-4
table=1,2,4,5,8/5
pairs=42
vec=(31,42)
coro=1,4,9,done
math=-2/12.0/9/3.14159
int=3/-4/1/1024/15/6
closure=102
varargs=15
pcall=false/boom
load=42
utf8=5/1
goto=25
io=line1|line2|42
osdate=2023-11-14 22:13:20
osenv=smoke-env-value
gc=ok
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path) -> Path:
    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"lua-{LUA_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == LUA_SHA256:
        return tarball
    print(f"Downloading Lua {LUA_VERSION} from {LUA_URL} ...")
    urllib.request.urlretrieve(LUA_URL, tarball)
    actual = sha256_file(tarball)
    if actual != LUA_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {LUA_SHA256}"
        )
    return tarball


def run_checked(cmd: list[str], **kwargs) -> subprocess.CompletedProcess:
    res = subprocess.run(cmd, capture_output=True, text=True, **kwargs)
    if res.returncode != 0:
        raise RuntimeError(
            f"command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )
    return res


def compile_one(zerocc: Path, src: Path, obj: Path, level: int) -> None:
    run_checked(
        [
            str(zerocc),
            "--bundled-sysroot",
            f"-O{level}",
            "-DLUA_USE_POSIX",
            "-c",
            str(src),
            "-o",
            str(obj),
        ]
    )


def run_level(zerocc: Path, tarball: Path, workdir: Path, level: int) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(tarball, "r:gz") as tf:
        tf.extractall(lvl_dir)
    src_dir = lvl_dir / f"lua-{LUA_VERSION}" / "src"
    obj_dir = lvl_dir / "obj"
    obj_dir.mkdir()

    sources = CORE_SOURCES + LIB_SOURCES + ["lua.c", "luac.c"]
    jobs = min(len(sources), os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [
            pool.submit(
                compile_one,
                zerocc,
                src_dir / name,
                obj_dir / (Path(name).stem + ".o"),
                level,
            )
            for name in sources
        ]
        for fut in futures:
            fut.result()

    base_objs = [
        str(obj_dir / (Path(name).stem + ".o"))
        for name in CORE_SOURCES + LIB_SOURCES
    ]
    lua_bin = lvl_dir / "lua"
    luac_bin = lvl_dir / "luac"
    for main_obj, binary in (("lua.o", lua_bin), ("luac.o", luac_bin)):
        run_checked(
            [
                str(zerocc),
                "--bundled-sysroot",
                f"-O{level}",
                str(obj_dir / main_obj),
                *base_objs,
                "-lm",
                "-o",
                str(binary),
            ]
        )

    ver = run_checked([str(lua_bin), "-v"])
    if f"Lua {LUA_VERSION}" not in ver.stdout + ver.stderr:
        raise RuntimeError(f"O{level} unexpected -v output: {ver.stdout!r} {ver.stderr!r}")

    script = lvl_dir / "smoke.lua"
    script.write_text(SMOKE_SCRIPT, encoding="utf-8")
    data_file = lvl_dir / "smoke-data.txt"
    env = os.environ.copy()
    env["LUA_SMOKE_ENV"] = "smoke-env-value"

    res = run_checked([str(lua_bin), str(script), str(data_file)], env=env)
    if res.stdout != EXPECTED_STDOUT:
        raise RuntimeError(
            f"O{level} smoke stdout mismatch:\ngot:\n{res.stdout}\n"
            f"expected:\n{EXPECTED_STDOUT}"
        )

    # Bytecode round-trip: luac compiles the script, lua runs the chunk.
    bytecode = lvl_dir / "smoke.luac"
    run_checked([str(luac_bin), "-o", str(bytecode), str(script)])
    res_bc = run_checked([str(lua_bin), str(bytecode), str(data_file)], env=env)
    if res_bc.stdout != EXPECTED_STDOUT:
        raise RuntimeError(
            f"O{level} bytecode stdout mismatch:\ngot:\n{res_bc.stdout}\n"
            f"expected:\n{EXPECTED_STDOUT}"
        )
    print(
        f"[PASS] Lua {LUA_VERSION} x86-64 -O{level} "
        "(build + interpreter/luac smoke)"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--levels",
        nargs="+",
        type=int,
        default=[0, 2, 3],
        help="Optimization levels to test (default: 0 2 3)",
    )
    parser.add_argument(
        "--tarball",
        type=Path,
        default=None,
        help="Optional pre-downloaded Lua tarball",
    )
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=Path("/tmp/zerocc_tarball_cache"),
        help="Tarball cache directory",
    )
    args = parser.parse_args()

    zerocc = ROOT / "build" / "bin" / "zerocc"
    if not zerocc.exists():
        print(f"error: {zerocc} not found; build it first", file=sys.stderr)
        return 1
    sysroot = ROOT / "build" / "sysroot" / "x86_64"
    if not sysroot.is_dir():
        print(
            f"error: missing bundled sysroot {sysroot}; run `make sysroot`",
            file=sys.stderr,
        )
        return 1

    tarball = args.tarball if args.tarball else ensure_tarball(args.cache_dir)
    with tempfile.TemporaryDirectory(prefix="zerocc_lua_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarball, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
