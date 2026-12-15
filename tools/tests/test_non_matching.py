"""Every assembly fallback and original assembly unit has a NON_MATCHING path."""
from collections import defaultdict
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import compiled_digests
import drafts
from compile_unit import compile_unit, load_json
from matching.elf import ELF
from matching.fallbacks import fallbacks
from port.port_units import load_port_config, port_engine_sources, port_units


class NonMatching(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        manifest = load_json("tools/config/source-tree.json")
        cls.originals = {u["source"]: u["functions"] for u in manifest["units"] if u.get("original_assembly")}
        cls.fallbacks = {row["id"]: row["source"] for row in fallbacks(manifest).values()}
        cls.symbols = {row["id"]: row["symbol"] for row in manifest["ranges"]}

    def test_all_fallbacks_have_cpp_branches(self):
        found = {marker: Path(source).as_posix() for marker, source in drafts.scan().items()}
        self.assertEqual(found, self.fallbacks)

    def test_native_build_uses_shared_cpp_once(self):
        config = load_port_config()
        self.assertIn("NON_MATCHING", config["defines"])
        engine = port_engine_sources()
        game = port_units(config)
        for source in self.originals:
            self.assertNotIn(source, game)
            self.assertEqual(engine.count(source), int(source not in config["replaced_units"]), source)

    def test_ee_cpp_defines_all_entry_points(self):
        try:
            compiled_digests.docker_image()
        except (OSError, ValueError, subprocess.CalledProcessError):
            self.skipTest("EE GCC runtime unavailable (make setup)")
        units = defaultdict(list)
        for source, markers in self.originals.items():
            units[source].extend(markers)
        for marker, source in self.fallbacks.items():
            units[source].append(marker)
        (ROOT / "build").mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            for source, markers in units.items():
                with self.subTest(source=source):
                    output = Path(directory) / "unit.o"
                    ok, log = compile_unit(source, output, defines=["NON_MATCHING"])
                    self.assertTrue(ok, log)
                    obj = ELF(output)
                    self.assertNotIn(".text.openblood_asm", {section.name for section in obj.sections})
                    for marker in markers:
                        obj.function(self.symbols[marker])
