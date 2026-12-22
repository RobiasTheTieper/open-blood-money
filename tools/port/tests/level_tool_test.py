"""tools/port/level.py: views, log checks and a headless export when Blender is installed."""
import contextlib
import io
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools.port import level
from tools.port.scene import glb, make_showcase_glb as model

ROOT = Path(__file__).resolve().parents[3]


class LevelToolTest(unittest.TestCase):
    def test_room_views_stand_inside_the_room(self):
        w = glb.GltfWriter()
        volume = model.Mesh()
        volume.box("m", (2, 3, 0), (8, 9, 3), cell=100)
        prims = [(None, pos, None, uv, tris) for pos, uv, tris in volume.parts.values()]
        w.add_node("room_Hall", w.add_mesh("room_Hall", prims))
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "world.glb"
            w.write(path)
            views = level.room_views(path)
        self.assertEqual([v["name"] for v in views], ["Hall_a", "Hall_b"])
        for view in views:
            x, y, z = view["at"]
            self.assertTrue(200 < x < 800 and 0 < y < 300 and 300 < z < 900, view)
            self.assertAlmostEqual(view["to"][0], 500)
            self.assertAlmostEqual(view["to"][2], 600)

    def test_problems_in_the_log(self):
        game = level.Game.__new__(level.Game)
        game.lines = lambda: [
            "00:01.234 world: loaded a from a/world.glb (3 rooms)",
            "00:01.234 world: budget 3 rooms, 2 openings, 9 mesh batches (4 of 2000 in World)",
            "00:01.300 mods: loaded Lua mod 'a' (a) [folder]",
            "00:02.000 WARNING: [mod:a] frame a/mission.lua:9: attempt to index a nil value",
            "00:02.100 WARNING: [mod:a] frame a/mission.lua:9: attempt to index a nil value",
            "00:03.000 world: this copy of the game has no prop Chair in M04",
        ]
        self.assertEqual([line.split(":")[0] for line in game.problems()], ["WARNING", "world"])

    def test_levels_of_a_mod(self):
        manifest = dict(levels=[dict(id="a"), dict(id="b")])
        self.assertEqual(level.pick_level(manifest, None)["id"], "a")
        self.assertEqual(level.pick_level(manifest, "b")["id"], "b")
        with self.assertRaisesRegex(ValueError, "a, b"):
            level.pick_level(manifest, "c")

    def test_copies_of_a_mod(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, id in (("a", "test.hotel"), ("b", "test.other"), ("c", "Test.Hotel")):
                (Path(tmp) / name).mkdir()
                (Path(tmp) / name / "mod.json").write_text(json.dumps(dict(id=id)))
            level.check_alone(Path(tmp) / "b", dict(id="test.other"))
            with self.assertRaisesRegex(ValueError, "same id"):
                level.check_alone(Path(tmp) / "a", dict(id="test.hotel"))

    def test_blender_gets_data_it_can_read(self):
        with tempfile.TemporaryDirectory() as folder:
            image = Path(folder) / "game.iso"
            image.write_bytes(b"")
            args = SimpleNamespace(data=str(image), game="game.exe")
            with patch.object(level, "is_xbox_image", return_value=False):
                self.assertEqual(level.editor_data(args), dict(data=str(image.resolve()), game="game.exe"))
            with patch.object(level, "is_xbox_image", return_value=True):
                self.assertRaisesRegex(ValueError, "Xbox 360", level.editor_data, args)
                # One from the launcher's settings is no mistake: most scenes need no data at all.
                args.data = None
                with patch.object(level, "user_config", return_value=dict(game=dict(disc=str(image)))):
                    self.assertEqual(level.editor_data(args)["data"], "")

    @unittest.skipUnless(level.find_blender(), "Blender not found")
    def test_scripted_scene(self):
        source = ROOT / "tools/port/scene/examples/scripted_level/scene.py"
        with tempfile.TemporaryDirectory() as tmp:
            out, overlay = Path(tmp) / "mod", Path(tmp) / "written"
            (overlay / "levels").mkdir(parents=True)
            (overlay / "mod.json").write_text(json.dumps(dict(
                schema_version=1, id="test.scripted", name="Scripted", version="1.0.0", category="level",
                levels=[dict(id="scripted", title="Scripted", world="levels/scripted_level/world.glb",
                             mission="levels/own.lua")])), encoding="utf-8")
            (overlay / "levels/own.lua").write_text("return\n", encoding="utf-8")
            with contextlib.redirect_stdout(io.StringIO()) as printed:
                self.assertEqual(level.main(["export", str(source), str(out), "--overlay", str(overlay)]), 0)
            self.assertIn("exported test.scripted", printed.getvalue())
            self.assertTrue((out / "scripts/story.lua").is_file())
            mission = (out / "levels/scripted_level/mission.lua").read_text(encoding="utf-8")
            self.assertLess(mission.index("function level.door"), mission.rindex('require("story").start(level)'))
            views = json.loads(out.with_name("mod.views.json").read_text(encoding="utf-8"))
            world = glb.Gltf.load(out / "levels/scripted_level/world.glb")
            nodes = {n["name"]: n for n in world.json["nodes"]}
        self.assertEqual([v["name"] for v in views], ["office", "yard"])
        self.assertEqual(nodes["room_Gateway"]["extras"]["room"], "Yard")
        self.assertIn("nav_Auto", nodes)
        self.assertEqual(nodes["map_Front Office"].get("translation", [0, 0, 0]), [0, 0, 0])
        self.assertNotIn("obm_map", world.json["extras"])
        self.assertTrue(any(name.startswith("object_Door_") for name in nodes))
        horizon = world.json["extras"]["obm_sky"]["horizon"]
        self.assertGreater(horizon[0], horizon[2])
        glass = next(m for m in world.json["materials"] if m["name"] == "Glass")
        self.assertEqual(glass["alphaMode"], "BLEND")
        self.assertTrue(nodes["geo_Window"]["extras"]["breakable"])
        surfaces = {m["name"]: m.get("extras", {}).get("surface") for m in world.json["materials"]}
        self.assertEqual([surfaces[name] for name in ("Glass", "Boards", "Paving", "Plaster", "Desk")],
                         ["glass", "wood", "concrete", "plaster", "wood"])


if __name__ == "__main__":
    unittest.main()
