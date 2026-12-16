"""The port's replacements of game functions (docs/development/port/overrides.md): every one is
marked OBM_FN in src/ and listed in port/overrides.json, and every port version
matches the game function it was made from."""
import io
import sys
import tempfile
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

    def test_aliased_port_definition(self):
        text = ("// Port copy of Game::Fn (src/test.cpp)\n"
                "void PortGame::PortFn() { do_work(); }\n")
        with self.assertRaises(KeyError):
            check_overrides.replacement_text(text, "Game::Fn", {})
        entry = {"port_name": "PortGame::PortFn"}
        piece = check_overrides.replacement_text(text, "Game::Fn", entry)
        self.assertEqual(piece, "void PortGame::PortFn() { do_work(); }")

    def test_native_pair_detects_changes_on_either_side(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            original = root / "src/example.h"
            port = root / "port/native/example.h"
            original.parent.mkdir()
            port.parent.mkdir(parents=True)
            original.write_bytes(b"int value;\r\n")
            port.write_bytes(b"int value;\n")
            first = check_overrides.native_pairs(root)["example.h"]
            self.assertEqual(first["source_hash"], first["port_hash"])
            original.write_bytes(b"long value;")
            second = check_overrides.native_pairs(root)["example.h"]
            self.assertNotEqual(first["source_hash"], second["source_hash"])
            port.write_bytes(b"float value;")
            self.assertNotEqual(second["port_hash"], check_overrides.native_pairs(root)["example.h"]["port_hash"])

    def test_replacements_are_marked_and_current(self):
        out = io.StringIO()
        with redirect_stdout(out):
            result = check_overrides.main([])
        self.assertEqual(result, 0, out.getvalue())


if __name__ == "__main__":
    unittest.main()
