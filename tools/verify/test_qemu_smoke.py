"""Regression coverage for QEMU startup versus real guest return codes."""
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from tools.verify import emitter_diff, isa_qemu_diff, qemu_smoke


def result(rc, stdout=b'', stderr=b''):
    return subprocess.CompletedProcess([], rc, stdout, stderr)


class GuestSmokeTests(unittest.TestCase):
    def verify(self):
        qemu_smoke.verify_guest('riscv64', ['gnu-cc'], 'qemu-test', '/tmp', 2)

    def test_uses_freestanding_driver_and_exact_guest_environment(self):
        with patch.dict(qemu_smoke.os.environ, {'QEMU_CPU': 'custom-override'}, clear=True):
            with patch.object(qemu_smoke.subprocess, 'run', side_effect=[
                    result(0), result(0, qemu_smoke.MARKER, b'vector warning')]) as run:
                self.verify()
        build, guest = run.call_args_list
        self.assertIn('-nostdlib', build.args[0])
        self.assertIn(str(qemu_smoke.SOURCE), build.args[0])
        self.assertEqual(guest.args[0][0], 'qemu-test')
        self.assertEqual(guest.kwargs['env']['QEMU_CPU'], 'custom-override')
        self.assertEqual(guest.kwargs['timeout'], 2)
        with patch.dict(qemu_smoke.os.environ, {}, clear=True):
            self.assertEqual(qemu_smoke.qemu_env('riscv64')['QEMU_CPU'], 'rv64,v=true,vlen=128')
            self.assertNotIn('QEMU_CPU', qemu_smoke.qemu_env('aarch64'))

    def test_rejects_launch_failure_wrong_marker_timeout_and_os_error(self):
        cases = [
            (result(1, stderr=b'unknown CPU'), 'unknown CPU'),
            (result(1, qemu_smoke.MARKER), 'guest smoke exited 1'),
            (result(0), 'expected marker'),
            (result(0, b'wrong marker\n'), 'expected marker'),
            (subprocess.TimeoutExpired(['qemu-test'], 2), 'timed out'),
            (OSError('runner missing'), 'could not start'),
        ]
        for reply, diagnostic in cases:
            with self.subTest(diagnostic=diagnostic):
                with patch.object(qemu_smoke.subprocess, 'run', side_effect=[result(0), reply]):
                    with self.assertRaisesRegex(qemu_smoke.QemuSmokeError, diagnostic):
                        self.verify()

    def test_probe_build_failure_never_starts_qemu(self):
        with patch.object(qemu_smoke.subprocess, 'run', return_value=result(1)) as run:
            with self.assertRaisesRegex(qemu_smoke.QemuSmokeError, 'smoke build exited 1'):
                self.verify()
        self.assertEqual(run.call_count, 1)


class HarnessTests(unittest.TestCase):
    def test_raw_launch_failure_never_compares_cases(self):
        with tempfile.TemporaryDirectory() as tmp:
            zc = Path(tmp) / 'zerocc'
            zc.touch()
            for strict in [[], ['--strict']]:
                with self.subTest(strict=strict):
                    args = ['raw', '--isa', 'riscv64', '--only', '10_retcode.c', *strict]
                    with patch.object(sys, 'argv', args), patch.object(isa_qemu_diff, 'ZEROC', zc), \
                            patch.object(isa_qemu_diff, 'preflight', return_value=[]), \
                            patch.object(isa_qemu_diff, 'verify_guest', side_effect=qemu_smoke.QemuSmokeError('bad CPU')), \
                            patch.object(isa_qemu_diff, 'build_zerocc') as build, \
                            redirect_stdout(io.StringIO()) as stdout, redirect_stderr(io.StringIO()) as stderr:
                        self.assertEqual(isa_qemu_diff.main(), 2)
                    build.assert_not_called()
                    self.assertNotIn('=== TOTAL:', stdout.getvalue())
                    self.assertIn('bad CPU', stderr.getvalue())

    def test_cross_launch_failure_does_not_update_baseline(self):
        with tempfile.TemporaryDirectory() as tmp:
            baseline = Path(tmp) / 'baseline.json'
            baseline.write_text('{"keep": "unchanged"}\n')
            args = ['emitter', '--isa', 'riscv64', '--only', '10_retcode.c', '--update-baseline']
            with patch.object(sys, 'argv', args), patch.object(emitter_diff, 'BASELINE', baseline), \
                    patch.object(emitter_diff.shutil, 'which', return_value='/fake/tool'), \
                    patch.object(emitter_diff, 'verify_guest', side_effect=qemu_smoke.QemuSmokeError('bad CPU')), \
                    patch.object(emitter_diff, 'one_cross') as compare, \
                    redirect_stdout(io.StringIO()) as stdout, redirect_stderr(io.StringIO()) as stderr:
                self.assertEqual(emitter_diff.main(), 2)
            compare.assert_not_called()
            self.assertNotIn('same', stdout.getvalue())
            self.assertIn('bad CPU', stderr.getvalue())
            self.assertEqual(baseline.read_text(), '{"keep": "unchanged"}\n')

    def test_strict_raw_real_guest_nonzero_and_empty_stdout_is_a_match(self):
        with tempfile.TemporaryDirectory() as tmp:
            zc = Path(tmp) / 'zerocc'
            zc.touch()
            args = ['raw', '--strict', '--isa', 'riscv64', '--only', '10_retcode.c']
            with patch.object(sys, 'argv', args), patch.object(isa_qemu_diff, 'ZEROC', zc), \
                    patch.object(isa_qemu_diff, 'preflight', return_value=[]), \
                    patch.object(isa_qemu_diff, 'verify_guest'), \
                    patch.object(isa_qemu_diff, 'run', return_value=result(0)), \
                    patch.object(isa_qemu_diff, 'run_exe', return_value=(b'', 79, False)), \
                    redirect_stdout(io.StringIO()) as stdout:
                self.assertEqual(isa_qemu_diff.main(), 0)
            self.assertIn('rc=79', stdout.getvalue())

    def test_cross_real_guest_nonzero_and_empty_stdout_is_a_match(self):
        ok, guest = (0, ''), (79, '')
        with tempfile.TemporaryDirectory() as tmp:
            with patch.object(emitter_diff, 'isa_opt_outs', return_value=set()), \
                    patch.object(emitter_diff, 'run', side_effect=[ok, guest, guest, ok, ok, ok, guest]):
                self.assertEqual(emitter_diff.one_cross('riscv64', 'test/isa_qemu/10_retcode.c', 0, tmp, 2),
                                 ('same', ''))
