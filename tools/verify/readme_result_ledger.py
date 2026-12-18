#!/usr/bin/env python3
"""Render the revision-bound native TAP snapshot in README.md, offline."""
import argparse
import hashlib
import json
import re
import sys
from datetime import datetime
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root


ROOT = Path('docs/results/native')
PREFIX = b'<!-- zc-native-result:'
START = PREFIX + b'start -->'
END = PREFIX + b'end -->'
COMMIT = re.compile(r'[0-9a-f]{40}')
DIGEST = re.compile(r'[0-9a-f]{64}')
RESULT = re.compile(r'ok ([1-9][0-9]*) - ((?:unit|semantic|abi|jit|asm)/[a-zA-Z0-9_.-]+) \(time=[0-9]+\.[0-9]ms\)')
KEYS = {'schema', 'commit', 'tree', 'captured_at_utc', 'host', 'toolchain',
        'build_command', 'test_command', 'build_exit', 'test_exit', 'compiler_sha256', 'tap_sha256'}
BUILD = ('make -j2 test ZC_DFP_CC="/usr/bin/gcc -specs $PWD/build/musl/lib/musl-gcc.specs" '
         'ZC_DFP_TEST_CC="$GCC14 -specs $PWD/build/musl/lib/musl-gcc.specs"')
TEST = 'python3 tools/verify/test_runner.py --tap'


def parse_tap(data):
    """Accept only complete, all-green, unfiltered runner TAP v13."""
    lines = data.decode('ascii').removesuffix('\n').split('\n')
    plan = re.fullmatch(r'1\.\.([1-9][0-9]*)', lines[1]) if len(lines) >= 2 else None
    if not data.endswith(b'\n') or not plan or lines[0] != 'TAP version 13':
        raise ValueError('expected complete TAP v13 with a positive plan')
    if len(lines) != 2 + int(plan[1]):
        raise ValueError('TAP plan does not match the number of result lines')
    seen = set()
    for i, line in enumerate(lines[2:], 1):
        m = RESULT.fullmatch(line)
        if not m or int(m[1]) != i:
            raise ValueError(f'TAP result {i} is not an ordered, unqualified pass')
        name = m[2]
        if name in seen:
            raise ValueError(f'duplicate TAP test name at result {i}')
        seen.add(name)
    return len(seen), int(plan[1])


def unique_object(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError(f'duplicate JSON key: {key}')
        obj[key] = value
    return obj


def read_snapshot(repo):
    root = repo / ROOT
    commit = (root / 'selected.txt').read_text(encoding='ascii').removesuffix('\n')
    if not COMMIT.fullmatch(commit):
        raise ValueError('selected native evidence must be a full commit SHA')
    directory = root / commit
    meta = json.loads((directory / 'run.json').read_text(encoding='utf-8'),
                      object_pairs_hook=unique_object)
    if not isinstance(meta, dict) or set(meta) != KEYS or type(meta['schema']) is not int or meta['schema'] != 1:
        raise ValueError('unexpected native evidence schema')
    fields = KEYS - {'schema', 'build_exit', 'test_exit'}
    if not all(isinstance(meta[k], str) and meta[k].strip() for k in fields):
        raise ValueError('missing native evidence provenance')
    if meta['commit'] != commit or not COMMIT.fullmatch(meta['tree']):
        raise ValueError('native evidence revision or tree mismatch')
    timestamp = meta['captured_at_utc']
    if not re.fullmatch(r'[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z', timestamp):
        raise ValueError('native evidence needs a UTC capture time')
    datetime.strptime(timestamp, '%Y-%m-%dT%H:%M:%SZ')
    if any(type(meta[k]) is not int or meta[k] != 0 for k in ('build_exit', 'test_exit')):
        raise ValueError('native evidence requires successful build and TAP test commands')
    if meta['build_command'] != BUILD or meta['test_command'] != TEST:
        raise ValueError('native evidence commands do not match the full pilot gate')
    if not DIGEST.fullmatch(meta['compiler_sha256']):
        raise ValueError('invalid recorded compiler SHA-256')
    tap = (directory / 'native.tap').read_bytes()
    digest = meta['tap_sha256']
    if not DIGEST.fullmatch(digest) or hashlib.sha256(tap).hexdigest() != digest:
        raise ValueError('native evidence TAP digest mismatch')
    passed, attempted = parse_tap(tap)
    return commit, passed, attempted


def render(original, commit, passed, attempted):
    if original.count(PREFIX) != 2 or original.count(START) != 1 or original.count(END) != 1:
        raise ValueError('expected one native result marker pair')
    before, _, tail = original.partition(START)
    old, end, after = tail.partition(END)
    if not end or b'\n' in old or b'\r' in old:
        raise ValueError('native result must be one inline README span')
    record = ROOT / commit / 'run.json'
    # The link displays the tested revision, not the revision doing the rendering.
    result = f'{passed:,}/{attempted:,} passed; local native run at `{commit[:12]}` ([evidence]({record.as_posix()}))'
    return before + START + result.encode('ascii') + END + after


def run(repo, *, write):
    try:
        snapshot = read_snapshot(repo)
        path = repo / 'README.md'
        original = path.read_bytes()
        updated = render(original, *snapshot)
        if updated != original:
            if not write:
                raise ValueError('stale README result; run python3 tools/verify/readme_result_ledger.py --write')
            path.write_bytes(updated)
    except (OSError, ValueError) as exc:
        print(f'README result ledger: {exc}', file=sys.stderr)
        return 1
    print('README native result matches the pinned TAP artifact')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--write', action='store_true')
    mode.add_argument('--check', action='store_true')
    return run(find_repo_root(), write=parser.parse_args().write)


if __name__ == '__main__':
    sys.exit(main())
