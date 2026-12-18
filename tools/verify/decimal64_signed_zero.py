#!/usr/bin/env python3
"""Check the original Decimal64 signed-zero fixture with a DFP-capable GCC."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / 'third_party/vendor/c-torture/execute/pr80692.c'


def checked(label, command):
    try:
        result = subprocess.run(command, capture_output=True, timeout=30, check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise RuntimeError(f'{label}: {exc}') from exc
    if result.returncode != 0:
        stderr = result.stderr.decode(errors='replace').strip()
        raise RuntimeError(f'{label}: exit {result.returncode}\n{stderr}'.rstrip())
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gcc', default='gcc-14', help='path to a decimal-capable GCC')
    parser.add_argument('--zerocc', default=ROOT / 'build/bin/zerocc', type=Path)
    args = parser.parse_args()
    zerocc = args.zerocc.resolve()
    if not FIXTURE.is_file():
        print(f'FAIL: vendored fixture not found: {FIXTURE}', file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix='decimal64-signed-zero-') as directory:
        out = Path(directory)
        try:
            for level in range(4):
                opt = f'-O{level}'
                gcc_bin = out / f'gcc-{level}'
                aot_bin = out / f'aot-{level}'
                checked(f'{opt} decimal GCC build', [args.gcc, opt, FIXTURE, '-o', gcc_bin])
                expected = checked(f'{opt} decimal GCC run', [gcc_bin])
                jit = checked(f'{opt} ZeroCC JIT', [zerocc, opt, '--run', FIXTURE])
                checked(f'{opt} ZeroCC AOT build', [zerocc, opt, FIXTURE, '-o', aot_bin])
                aot = checked(f'{opt} ZeroCC AOT run', [aot_bin])
                for mode, stdout in (('JIT', jit), ('AOT', aot)):
                    if stdout != expected:
                        raise RuntimeError(f'{opt} {mode} stdout: expected {expected!r}, got {stdout!r}')
                print(f'pr80692.c {opt}: decimal GCC, ZeroCC JIT and AOT all match (exit 0)')
        except RuntimeError as exc:
            print(f'FAIL: pr80692.c {exc}', file=sys.stderr)
            return 1

    print('Decimal64 signed-zero: 12/12 executions, no skips')
    return 0


if __name__ == '__main__':
    sys.exit(main())
