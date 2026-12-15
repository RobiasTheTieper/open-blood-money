"""The native build must leave matching sources untouched, even on failure."""
from pathlib import Path
import tempfile
import unittest

from port.native_sources import ROOT, native_source, prepare


class NativeSources(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.output = self.root / "build/patched"
        self.original = self.root / "src/engine/test.h"
        self.original.parent.mkdir(parents=True)
        self.original.write_bytes(b"int original;\r\n")
        self.patch = self.root / "port/patches/game/test.patch"
        self.patch.parent.mkdir(parents=True)
        self.patch.write_text("--- a/engine/test.h\n+++ b/engine/test.h\n"
                              "@@ -1 +1 @@\n-int original;\n+int native;\n",
                              encoding="utf-8", newline="\n")

    def test_patch_and_remove(self):
        source = self.original.relative_to(self.root)
        self.assertEqual(prepare(self.output, self.root), [Path("engine/test.h")])
        copy = native_source(source, self.output, self.root)
        self.assertEqual(copy.read_bytes(), b"int native;\n")
        stamp = copy.stat().st_mtime_ns
        prepare(self.output, self.root)
        self.assertEqual(copy.stat().st_mtime_ns, stamp)
        self.assertEqual(self.original.read_bytes(), b"int original;\r\n")
        self.patch.unlink()
        prepare(self.output, self.root)
        self.assertFalse(copy.exists())
        self.assertEqual(native_source(source, self.output, self.root), self.original)

    def test_stale_patch_preserves_previous_output(self):
        prepare(self.output, self.root)
        self.original.write_bytes(b"int changed;\n")
        with self.assertRaisesRegex(ValueError, "engine/test.h"):
            prepare(self.output, self.root)
        self.assertEqual(self.original.read_bytes(), b"int changed;\n")
        self.assertEqual((self.output / "engine/test.h").read_bytes(), b"int native;\n")

    def test_reject_ambiguous_replacement_and_source_output(self):
        with self.assertRaises(ValueError):
            prepare(self.root / "src", self.root)
        replacement = self.root / "port/native/engine/test.h"
        replacement.parent.mkdir(parents=True)
        replacement.write_text("int replacement;\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            prepare(self.output, self.root)
        self.patch.unlink()
        prepare(self.output, self.root)
        self.assertEqual(native_source("src/engine/test.h", self.output, self.root), replacement)

    def test_real_game_overlay(self):
        files = prepare(self.output)
        self.assertIn(Path("openblood/engine_types.h"), files)
        self.assertIn("__UINTPTR_TYPE__", (self.output / "openblood/engine_types.h").read_text())
        self.assertNotIn("__UINTPTR_TYPE__", (ROOT / "src/openblood/engine_types.h").read_text())
        self.assertEqual(native_source("src/engine/drawing/old/_ps2/spherechecks.cpp", self.output),
                         ROOT / "port/native/engine/drawing/old/_ps2/spherechecks.cpp")
