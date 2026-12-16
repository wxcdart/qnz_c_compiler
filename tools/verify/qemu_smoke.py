"""Prove an independently built guest runs before comparing QEMU outputs."""
import os
from pathlib import Path
import subprocess


SOURCE = Path(__file__).with_suffix('.S').resolve()
MARKER = b'zerocc-qemu-smoke\n'


class QemuSmokeError(RuntimeError):
    """An emulator or its smoke guest is not ready for comparison."""


def qemu_env(isa):
    env = dict(os.environ)
    if isa == 'riscv64':
        # The RV64 corpus uses RVV; the default QEMU CPU has no V.
        env.setdefault('QEMU_CPU', 'rv64,v=true,vlen=128')
    return env


def _probe(isa, phase, cmd, env, timeout):
    try:
        result = subprocess.run(cmd, env=env, capture_output=True, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        raise QemuSmokeError(f'{isa}: {phase} timed out after {timeout}s ({cmd[0]})') from exc
    except OSError as exc:
        raise QemuSmokeError(f'{isa}: could not start {phase} ({cmd[0]}): {exc}') from exc
    if result.returncode:
        raise QemuSmokeError(f'{isa}: {phase} exited {result.returncode} ({cmd[0]}); '
                             f'stderr={result.stderr[:320]!r}; stdout={result.stdout[:120]!r}')
    return result.stdout


def verify_guest(isa, driver, qemu, work, timeout):
    """Require exit zero and the exact marker using the case runner's environment."""
    exe = Path(work) / f'{isa}-qemu-smoke'
    _probe(isa, 'smoke build', [*driver, '-nostdlib', '-static', '-no-pie',
                                '-Wl,-e,_start', str(SOURCE), '-o', str(exe)], None, 60)
    output = _probe(isa, 'guest smoke', [qemu, str(exe)], qemu_env(isa), timeout)
    if output != MARKER:
        raise QemuSmokeError(f'{isa}: guest smoke did not print the expected marker '
                             f'({qemu}); stdout={output[:120]!r}')
