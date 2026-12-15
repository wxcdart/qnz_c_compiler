"""ABI interop runner regression tests."""

import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "abi_interop", ROOT / "tools" / "verify" / "abi_interop.py")
ABI = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ABI)


class ReferenceDriverTest(unittest.TestCase):
    def test_selected_driver_links_control_and_both_mixed_directions(self):
        selected = "/selected/gcc"
        default = "/default/gcc"
        main, zc, gc = ABI.scenarios()[0][1:]
        with patch.object(ABI, "GCC", default), \
                patch.object(ABI, "expected_lines", return_value=[]), \
                patch.object(ABI, "compile_obj", return_value=(True, "")) as compile_obj, \
                patch.object(ABI, "run", return_value=(0, "", "")) as run:
            ok, details = ABI.check_scenario(
                "fixture", main, zc, gc, [0, 3], False,
                zerocc="/compiler/zerocc", gcc=selected)

        self.assertTrue(ok, details)
        self.assertEqual([call.args[0] for call in compile_obj.call_args_list].count(selected), 5)
        self.assertTrue(all(call.args[0] in (selected, "/compiler/zerocc")
                            for call in compile_obj.call_args_list))
        commands = [call.args[0] for call in run.call_args_list]
        links = [command for command in commands if "-static" in command]
        self.assertEqual([Path(command[command.index("-o") + 1]).name
                          for command in links], ["ctl", "A_0", "A_3", "B_0", "B_3"])
        self.assertEqual([command[0] for command in links], [selected] * len(links))
        self.assertFalse(any(command[0] == default for command in commands))


if __name__ == "__main__":
    unittest.main()
