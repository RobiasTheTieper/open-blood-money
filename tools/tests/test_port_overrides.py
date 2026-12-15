"""The port's replacements of game functions (docs/development/port/overrides.md): every one is
marked OBM_FN in src/ and listed in port/overrides.json, and every port version
matches the game function it was made from."""
import io
import sys
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/port"))

import check_overrides  # noqa: E402


class PortOverrides(unittest.TestCase):
    def test_marked_overload(self):
        text = ("int F(int i) { return i; }\n"
                "OBM_FN int F(float f) { return int(f); }\n")
        piece = check_overrides.function_text(text, "F", "float f")
        self.assertEqual(check_overrides.unmarked(piece), "int F(float f) { return int(f); }")

    def test_replacements_are_marked_and_current(self):
        out = io.StringIO()
        with redirect_stdout(out):
            result = check_overrides.main([])
        self.assertEqual(result, 0, out.getvalue())


if __name__ == "__main__":
    unittest.main()
