"""level.py test, check and report: a level's own tests, faults in a small world and a recorded session."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

from tools.port import level_check, level_report, level_test
from tools.port.scene import glb, make_showcase_glb as model

HAS_NUMPY = importlib.util.find_spec("numpy") is not None


def world(path, *, doorway=1.2, table=None, flip=False, side=None):
    """Two rooms of 6 x 6 m with a doorway in the wall between them, and a door in it that opens to one side."""
    w = glb.GltfWriter()

    def add(name, boxes, extras=None, turned=False):
        mesh = model.Mesh()
        for low, high in boxes:
            mesh.box("m", low, high, cell=100)
        prims = [(None, pos, None, uv, [t[::-1] for t in tris] if turned else tris) for pos, uv, tris in mesh.parts.values()]
        w.add_node(name, w.add_mesh(name, prims), extras=extras)

    def floor(name, x0, z0, x1, z1):
        mesh = model.Mesh()
        mesh.quad("m", (x0, z0, 0), (x1, z0, 0), (x1, z1, 0), (x0, z1, 0), [(0, 0)] * 4)
        w.add_node(name, w.add_mesh(name, [(None, pos, None, uv, tris) for pos, uv, tris in mesh.parts.values()]))

    half = doorway / 2
    walls = [((-6.2, -3.2, 0), (6.2, -3, 3)), ((-6.2, 3, 0), (6.2, 3.2, 3)), ((-6.2, -3, 0), (-6, 3, 3)), ((6, -3, 0), (6.2, 3, 3)),
             ((-.1, -3, 0), (.1, -half, 3)), ((-.1, half, 0), (.1, 3, 3)), ((-6.2, -3.2, -.2), (6.2, 3.2, 0))]
    add("col_Walls", walls)
    if table:
        add("col_Table", [table])
    floor("nav_Floor", -5.7, -2.7, 5.7, 2.7)
    add("room_West", [((-6, -3, 0), (0, 3, 3))])
    add("room_East", [((0, -3, 0), (6, 3, 3))])
    add("geo_Crate", [((-5, -2, 0), (-4, -1, 1))], extras=dict(collide=False), turned=flip)
    if side is not None:
        w.add_node("object_Door_Leaf", extras=dict(door=dict(hinge="LEFT", width=doorway * 100, angle=0, side=side)))
        add("geo_Leaf", [((-.03, -half, 0), (.03, half, 2.2))], extras=dict(obm_mover="Leaf"))
    w.add_node("start", translation=(-3, 0, 0))
    w.write(path)


class OwnTestsTest(unittest.TestCase):
    def test_every_file_is_a_test(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in ("_lib.lua", "exits.lua", "one.lua", "two.lua"):
                (folder / name).write_text("return 1")
            (folder / "tests.json").write_text(json.dumps(dict(both=dict(files=["one.lua", "two.lua"], before="CASE = 2"),
                                                               slow=dict(files=["one.lua"], manual=True))))
            tests = level_test.own(folder)
            names = {name: [f.name for f in t["files"]] for name, t in tests.items()}
            self.assertEqual(names, dict(both=["one.lua", "two.lua"], slow=["one.lua"], exits=["exits.lua"]))
            self.assertTrue(all([f.name for f in t["shared"]] == ["_lib.lua"] for t in tests.values()))
            self.assertEqual(set(level_test.choose(tests, [])), {"both", "exits"})
            self.assertEqual(set(level_test.choose(tests, ["s*", "exits"])), {"slow", "exits"})
            with self.assertRaisesRegex(ValueError, "no test 'x'"):
                level_test.choose(tests, ["x"])
            (folder / "tests.json").write_text(json.dumps(dict(one=dict(file="one.lua"))))
            with self.assertRaisesRegex(ValueError, "unknown file"):
                level_test.own(folder)


class CheckTest(unittest.TestCase):
    def test_limits_of_the_log(self):
        lines = ["00:01.0 world: limits triangles 900 of 1000; rooms 2 of 63", "world: limits MiB of surface textures 10 of 1024"]
        self.assertEqual(level_check.limits(lines), [("triangles", 900, 1000), ("rooms", 2, 63), ("MiB of surface textures", 10, 1024)])

    def find(self, parts=("places", "faces"), **options):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "world.glb"
            world(path, **options)
            found = level_check.static(path, parts)
        return [text for _, text in found]

    @unittest.skipUnless(HAS_NUMPY, "numpy not installed")
    def test_a_good_level(self):
        self.assertEqual(self.find(), [])

    @unittest.skipUnless(HAS_NUMPY, "numpy not installed")
    def test_a_doorway_47_does_not_fit_through(self):
        found = self.find(doorway=.7)
        self.assertEqual(len(found), 1, found)
        self.assertRegex(found[0], r"^East: 47 does not get to \d+\.\d m2 .* too narrow for him at -?0\.\d, -?0\.\d, 0\.0")

    @unittest.skipUnless(HAS_NUMPY, "numpy not installed")
    def test_furniture_in_a_doorway(self):
        found = self.find(table=((.4, -2, 0), (.9, 2, .8)))
        self.assertEqual(len(found), 1, found)
        self.assertIn("East: 47 does not get to", found[0])
        # He steps over what is low.
        self.assertEqual(self.find(table=((.4, -2, 0), (.9, 2, .25))), [])

    @unittest.skipUnless(HAS_NUMPY, "numpy not installed")
    def test_doors(self):
        self.assertEqual(self.find(side=0), [])
        # There is another way round this crate, but not for 47, and its top is no floor to step out on.
        found = self.find(side=0, table=((.15, -.9, 0), (.8, .9, .45)))
        self.assertTrue(any("Leaf at" in text and "does not get through" in text for text in found), found)
        # Only a door that opens to this side is in the way of the crate behind it.
        crate = ((-1.7, 0, 0), (-.9, 2.9, 1))
        blocked = [len([text for text in self.find(side=side, table=crate) if "its leaves leave him" in text]) for side in (0, 1, -1)]
        self.assertEqual(sorted(blocked), [0, 1, 1], blocked)

    @unittest.skipUnless(HAS_NUMPY, "numpy not installed")
    def test_a_crate_inside_out(self):
        found = self.find(flip=True)
        self.assertEqual(len(found), 1, found)
        self.assertRegex(found[0], r"^Crate, .*: 6\.00 m2 \(12 faces\) is inside out")


class ReportTest(unittest.TestCase):
    def session(self):
        way = [v for t in range(0, 4000, 5) for v in (t, t, 0 if t < 2000 else 400, 100, 0)]
        events = [dict(t=0, kind="start", x=0, y=0, z=0, room="Hall"),
                  dict(t=100, kind="noticed", text="People!Guard_01", reason="trespassing", level="strange", distance=500, sense="sight",
                       x=100, y=0, z=100, room="Hall"),
                  dict(t=120, kind="noticed", text="People!Guard_02", reason="call_for_help", level="strange", distance=500, sense="hearing",
                       x=100, y=0, z=100, room="Hall"),
                  dict(t=300, kind="pushing", seconds=4, x=300, y=0, z=100, room="Hall"),
                  dict(t=3990, kind="end", text="complete", x=3990, y=400, z=100, room="Attic <b>")]
        return dict(version=1, name="x-1", part=1, title="A <level>", mission="x", rooms=[["Hall", 1000, 150, 100, 1000, 150, 300],
                    ["Attic <b>", 3000, 550, 100, 1000, 150, 300]], way=[way], events=events, seconds=400, outcome="complete",
                    rating=dict(rating="SILENT ASSASSIN"))

    def test_summary_and_page(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / "recordings"
            folder.mkdir()
            first = self.session()
            second = dict(first, part=2, way={}, events=[], seconds=410)
            (folder / "20260102-030405-x-1-1.json").write_text(json.dumps(first))
            (folder / "20260102-030405-x-1-2.json").write_text(json.dumps(second))
            found = level_report.sessions([Path(tmp)])
            self.assertEqual([len(paths) for paths in found], [2])
            session = level_report.join(found[0])
        lines = "\n".join(level_report.summary(session))
        self.assertIn("A <level>: 6:50, complete, SILENT ASSASSIN", lines)
        self.assertIn("Noticed 1 times:", lines)
        self.assertIn("1 x trespassing, worst strange: Guard at 0:10 in Hall", lines)
        self.assertIn("4 s at 0:30 in Hall, 3.0, 1.0, 0.0", lines)
        self.assertRegex(lines, r"6:\d\d from 0:12, mostly in ")
        page = level_report.page(session)
        self.assertEqual(page.count("<figure>"), 2)
        self.assertIn("A &lt;level&gt;", page)
        self.assertNotIn("<b>Attic", page)
        self.assertNotIn("<level>", page)
        self.assertNotIn("Attic <b>", page)


if __name__ == "__main__":
    unittest.main()
