"""Automated verification suite for the Open Blood Money Blender 4.2+ Extension.

Runs pure-Python coordinate & packaging tests everywhere, plus full headless Blender 4.2+
integration tests (Custom Multi-Story Level, PS2 Campaign Import + Phase 1D/2A/2B Editing,
and External Map Multi-Layer Overpass Wizard) when Blender and the PAL ISO are available.
"""

from __future__ import annotations

import importlib.util
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
ADDON_PARENT = ROOT / "tools/port/blender_addon"
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

_coords_spec = importlib.util.spec_from_file_location(
    "obm_coords_standalone", ADDON_PARENT / "openblood_blender/coords.py"
)
coords = importlib.util.module_from_spec(_coords_spec)
_coords_spec.loader.exec_module(coords)

from tools.port.disc import default_iso  # noqa: E402


def _find_blender() -> str | None:
    env = os.environ.get("OPENBLOOD_BLENDER")
    if env and Path(env).is_file():
        return env
    for candidate in (shutil.which("blender"), str(Path.home() / ".local/bin/blender")):
        if candidate and Path(candidate).is_file():
            return candidate
    return None


def _find_iso() -> Path | None:
    try:
        iso = Path(default_iso())
        return iso if iso.is_file() else None
    except Exception:
        return None


def _run_blender(blender: str, code: str, timeout: int = 180) -> subprocess.CompletedProcess:
    code = f"import sys; sys.path.insert(0, {str(ROOT)!r})\n" + code
    # A user folder of its own tests this add-on, not the copy and preferences installed in Blender.
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as user:
        shutil.copytree(ADDON_PARENT / "openblood_blender", Path(user) / "extensions/user_default/openblood_blender",
                        ignore=shutil.ignore_patterns("__pycache__"))
        proc = subprocess.run(
            [blender, "--background", "--python-expr", code],
            cwd=str(ROOT),
            env={**os.environ, "BLENDER_USER_RESOURCES": user},
            capture_output=True,
            text=True,
            timeout=timeout,
        )
    if proc.returncode != 0 or "Traceback (most recent call last):" in proc.stdout or "Traceback (most recent call last):" in proc.stderr:
        raise AssertionError(
            f"Blender test failed (rc={proc.returncode}):\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )
    return proc


class CoordsAndPackagingTest(unittest.TestCase):
    def test_blender_glacier_roundtrip(self):
        samples = [
            (0.0, 0.0, 0.0),
            (12.34, -56.78, 3.45),
            (-101.5, 42.25, 21.0),
        ]
        for bx, by, bz in samples:
            gx, gy, gz = coords.blender_to_glacier((bx, by, bz))
            self.assertAlmostEqual(gx, bx * 100.0, places=5)
            self.assertAlmostEqual(gy, bz * 100.0, places=5)
            self.assertAlmostEqual(gz, by * 100.0, places=5)
            rx, ry, rz = coords.glacier_to_blender((gx, gy, gz))
            self.assertAlmostEqual(rx, bx, places=5)
            self.assertAlmostEqual(ry, by, places=5)
            self.assertAlmostEqual(rz, bz, places=5)

    def test_yaw_conversions(self):
        for deg in (-179.0, -90.0, 0.0, 45.0, 90.0, 180.0):
            rz = coords.marker_blender_rz_from_glacier_yaw(deg)
            back = coords.marker_glacier_yaw_from_blender_rz(rz)
            self.assertAlmostEqual(coords.wrap_deg(back - deg), 0.0, places=4)

            rz_ps2 = coords.ps2_blender_rz_from_glacier_yaw(deg)
            back_ps2 = coords.ps2_glacier_yaw_from_blender_rz(rz_ps2)
            self.assertAlmostEqual(coords.wrap_deg(back_ps2 - deg), 0.0, places=4)

    def test_sandbox_and_spot_direction_parity(self):
        # Verify sandbox_yaw_from_object matches sandbox.lua (fx = cos(yaw), fz = sin(yaw))
        class _DummyObj:
            def __init__(self, mat):
                self.matrix_world = mat

        # Local +Y = (cos(theta), sin(theta), 0), local -Z = (0, 0, -1)
        for deg in (0.0, 35.0, 90.0, 180.0, -45.0):
            rad = math.radians(deg)
            fx, fy = math.cos(rad), math.sin(rad)
            # Column 1 is local +Y = (fx, fy, 0)
            mat = [
                [fy, fx, 0.0, 0.0],
                [-fx, fy, 0.0, 0.0],
                [0.0, 0.0, 1.0, 0.0],
                [0.0, 0.0, 0.0, 1.0],
            ]
            yaw = coords.sandbox_yaw_from_object(_DummyObj(mat))
            self.assertAlmostEqual(coords.wrap_deg(yaw - deg), 0.0, places=2)
            bfx, bfy, bfz = coords.sandbox_blender_forward_from_yaw(yaw)
            self.assertAlmostEqual(bfx, fx, places=3)
            self.assertAlmostEqual(bfy, fy, places=3)
            self.assertAlmostEqual(bfz, 0.0, places=3)

        # Verify spot_yaw_pitch_from_object matches lighting.py:
        # direction = [sin(yaw)*cos(pitch), -sin(pitch), -cos(yaw)*cos(pitch)] in Glacier (bx, bz, by)
        # Take local -Z pointing along Blender (0.5, 0.5, -sqrt(0.5)) -> unit vector
        bx, by, bz = 0.5, 0.5, -math.sqrt(0.5)
        # Column 2 is local +Z = (-bx, -by, -bz)
        mat_spot = [
            [1.0, 0.0, -bx, 0.0],
            [0.0, 1.0, -by, 0.0],
            [0.0, 0.0, -bz, 0.0],
            [0.0, 0.0, 0.0, 1.0],
        ]
        syaw, spitch = coords.spot_yaw_pitch_from_object(_DummyObj(mat_spot))
        yr, pr = math.radians(syaw), math.radians(spitch)
        gx = math.sin(yr) * math.cos(pr)
        gy = -math.sin(pr)
        gz = -math.cos(yr) * math.cos(pr)
        # Glacier (gx, gy, gz) should equal Blender (bx, bz, by)
        self.assertAlmostEqual(gx, bx, places=3)
        self.assertAlmostEqual(gy, bz, places=3)
        self.assertAlmostEqual(gz, by, places=3)

    def test_tex_quantise_voronoi_optimality(self):
        from tools.port.scene import tex

        # Build a synthetic image with 300 distinct colors so median-cut quantises to <=256 entries,
        # and verify every single pixel is mapped to its exact nearest (Voronoi) palette entry!
        pixels = bytearray()
        for i in range(300):
            r = (i * 37) % 256
            g = (i * 73 + 19) % 256
            b = (i * 131 + 53) % 256
            a = 255 if i % 5 else 180
            pixels.extend((r, g, b, a))
        palette, indices = tex._quantise(bytes(pixels), 256)
        self.assertEqual(len(indices), 300)
        self.assertEqual(len(palette), 256)
        pal_tuples = [tuple(p) for p in palette]
        for i in range(300):
            px = (pixels[i * 4], pixels[i * 4 + 1], pixels[i * 4 + 2], pixels[i * 4 + 3])
            chosen = pal_tuples[indices[i]]
            d_chosen = sum((px[c] - chosen[c]) ** 2 for c in range(4))
            d_best = min(sum((px[c] - p[c]) ** 2 for c in range(4)) for p in pal_tuples)
            self.assertEqual(d_chosen, d_best, f"Pixel {i} mapped suboptimally: {d_chosen} > {d_best}")

    def test_zip_package(self):
        with tempfile.TemporaryDirectory(prefix="obm-zip-") as tmp:
            out_zip = Path(tmp) / "openblood_blender.zip"
            proc = subprocess.run(
                [sys.executable, str(ADDON_PARENT / "install_dev.py"), "--zip", str(out_zip)],
                cwd=str(ROOT),
                capture_output=True,
                text=True,
                check=True,
            )
            self.assertTrue(out_zip.is_file(), proc.stdout + proc.stderr)
            with zipfile.ZipFile(out_zip) as zf:
                names = set(zf.namelist())
            # Blender 4.2+ extension ZIP must place blender_manifest.toml at archive root
            self.assertIn("blender_manifest.toml", names)
            self.assertIn("__init__.py", names)
            self.assertIn("builder_custom.py", names)
            self.assertIn("lighting.py", names)
            self.assertIn("lightmaps.py", names)
            self.assertIn("reflections.py", names)
            self.assertIn("builder_campaign.py", names)
            self.assertIn("external_wizard.py", names)
            blender = _find_blender()
            if blender:
                val = subprocess.run(
                    [blender, "--command", "extension", "validate", str(out_zip)],
                    cwd=str(ROOT),
                    capture_output=True,
                    text=True,
                    timeout=60,
                )
                self.assertEqual(val.returncode, 0, f"extension validate failed:\n{val.stdout}\n{val.stderr}")


class BlenderIntegrationTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.blender = _find_blender()
        cls.iso = _find_iso()

    def _require_env(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        if not self.iso:
            self.skipTest("PAL ISO not found")

    def test_export_world_without_game_installation(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-world-") as tmp:
            code = f"""
import bpy, json, zipfile
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
addon.repo_bridge.get_prefs(bpy.context).repo_root = {str(ROOT)!r}
bpy.ops.obm.new_empty_level()
assert bpy.ops.obm.export_level_mod(directory={tmp!r}, package=True) == {{"FINISHED"}}
with zipfile.ZipFile(Path({tmp!r}) / "custom_contract.zip") as archive:
    level, = json.loads(archive.read("mod.json"))["levels"]
    assert set(archive.namelist()) == {{"mod.json", level["world"], level["mission"]}}
    assert not set(level).intersection(("base_scene", "scene_code", "mission_slot", "recipe"))
    assert archive.read(level["world"]).startswith(b"glTF")
    mission = archive.read(level["mission"])
    assert b"WorldExit" in mission and b"M01" not in mission and b"cutsequence" not in mission
    assert b"route_Guard" not in archive.read(level["world"]) and b"object_Quarters" not in archive.read(level["world"])
    assert b'setup("Guard_01", "guard", function' in mission and b"return patrol(" in mission
    assert b'setup("Target_01", "target")' in mission and b"obm.ai.go_to" in mission
print("WORLD_OK")
"""
            self.assertIn("WORLD_OK", _run_blender(self.blender, code).stdout)

    def test_animations(self):
        """An invented person: a stock animation and back, a new one, and both ways to export."""
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-animation-") as tmp:
            code = f"""
import bpy, json, zipfile
import numpy as np
from pathlib import Path
from mathutils import Matrix, Quaternion
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
animation = addon.animation
addon.repo_bridge.get_prefs(bpy.context).repo_root = {str(ROOT)!r}
from tools.port.scene import anim_pose, anm
from tools.port.tests import mod_animation_test
person, folder = mod_animation_test.person(), Path({tmp!r})
bones = person.skeleton
bpy.ops.obm.new_empty_level()
assert not bpy.ops.obm.new_animation.poll()
rig = animation.add_person(bpy.context, person)
assert bpy.context.scene.render.fps == 25 and rig.obm.role == "PERSON"

def differences(a, b):
    (aq, ap), (bq, bp) = (anim_pose.world(bones, *pose) for pose in (a, b))
    body = [bones.index[i] for i in range(56)]
    return np.linalg.norm(ap - bp, axis=-1)[:, body].max(), np.degrees(anim_pose.qangle(aq, bq)[:, body]).max()

def played(name):
    database = anm.parse((folder / name).read_bytes()).database
    header, = database.headers
    return header, anim_pose.sample(database, header, person.stand)

# A stock animation comes back as it was, and is not part of the mod by itself.
stock = person.find("Hero/Hero#Wave")
wave = animation.import_animation(bpy.context, rig, "Hero/Hero#Wave", person)
assert not animation.exported_actions() and wave.frame_range[:] == (1, 26)
assert bpy.ops.obm.export_animations.poll()
wave.obm.export, wave.obm.file_name = True, "wave_copy"
path, = animation.write_animations(bpy.context, folder)
header, clip = played("wave_copy.anm")
distance, angle = differences(person.bones_of(stock)[:2], anim_pose.pose(bones, clip))
print("WAVE", distance, angle)
assert distance < .3 and angle < .3 and header["name"] == "wave_copy"
assert abs(header["m_CycleDist2"] + 80) < .1 and not header["m_Mask"] & 8
wave.obm.in_place = True
animation.write_animations(bpy.context, folder)
assert abs(played("wave_copy.anm")[0]["m_CycleDist2"]) < 1e-3

# A new one: the right hand goes where its control goes, and nothing but the arm is in the file.
assert bpy.ops.obm.new_animation(name="raise", body="RIGHT_ARM") == {{"FINISHED"}}
action = bpy.data.actions["raise"]
assert action.obm.export and rig.animation_data.action == action
control = rig.pose.bones["RIGHT_HAND_CONTROL"]
place = (-.45, -.2, 1.5)
control.matrix = Matrix.LocRotScale(place, control.matrix.to_quaternion(), None)
control.keyframe_insert("location", frame=11)
animation.write_animations(bpy.context, folder, actions=[action])
header, clip = played("raise.anm")
assert header["m_Frames"] == 11 and header["m_States"] == 0x140 and header["m_Mask"] & 8
_, at = anim_pose.world(bones, *anim_pose.pose(bones, clip))
hand = at[-1, bones.names.index("RIGHT_HAND")]
print("HAND", hand)
assert np.abs(hand - (-45, 150, -20)).max() < 1

# Without the controls the arm follows its own bones.
assert bpy.ops.obm.limb_controls() == {{"FINISHED"}} and not animation.controls_on(rig)
rig.pose.bones["RIGHT_UPPER_ARM"].rotation_quaternion = Quaternion((0, 0, 1), 1.0)
bpy.context.view_layer.update()
assert (rig.pose.bones["RIGHT_HAND"].matrix.translation - control.matrix.translation).length > .1
assert bpy.ops.obm.limb_controls() == {{"FINISHED"}} and animation.controls_on(rig)

# An Action of one key has no length. The level's own export writes the animations, not the person.
animation.new_animation(bpy.context, rig, "still")
try:
    animation.write_animations(bpy.context, folder)
    raise SystemExit("an animation without length was written")
except ValueError as exc:
    assert "has no length" in str(exc)
bpy.data.actions["still"].obm.export = False
assert bpy.ops.obm.export_level_mod(directory=str(folder / "level"), package=True) == {{"FINISHED"}}
with zipfile.ZipFile(next((folder / "level").glob("*.zip"))) as archive:
    names = archive.namelist()
    level, = json.loads(archive.read("mod.json"))["levels"]
    assert {{"animations/wave_copy.anm", "animations/raise.anm"}} <= set(names), names
    assert b"Person" not in archive.read(level["world"]) and b"PERSON" not in archive.read(level["mission"])
print("ANIMATION_OK")
"""
            self.assertIn("ANIMATION_OK", _run_blender(self.blender, code).stdout)

    def test_indexed_surface_export(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-detail-") as tmp:
            code = f"""
import bpy, json, struct
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
addon.repo_bridge.get_prefs(bpy.context).repo_root = {str(ROOT)!r}
bpy.ops.obm.new_empty_level()
scene = bpy.context.scene
scene.obm.detailed_surfaces = True
bpy.ops.mesh.primitive_cube_add(size=0.5, location=(3, 0, 0.25))
obj = bpy.context.object
obj.name = "DisplayCase"
obj.obm.role = "MESH"
obj.obm.collide = True
mod = obj.modifiers.new("Finish", "BEVEL")
mod.segments = 4
mod.width = 0.02
mat = bpy.data.materials.new("Polished")
mat.use_nodes = True
bsdf = mat.node_tree.nodes.get("Principled BSDF")
bsdf.inputs["Metallic"].default_value = 0.8
bsdf.inputs["Roughness"].default_value = 0.24
bsdf.inputs["Coat Weight"].default_value = 0.4
obj.data.materials.append(mat)
originals = set(scene.objects.keys())
dest = Path({tmp!r}) / "detail"
addon.builder_custom.export_level_mod(bpy.context, dest)
assert set(scene.objects.keys()) == originals and "obm_surface" not in obj and "collide" not in obj
assert obj.obm.collide and mod.segments == 4
level, = json.loads((dest / "mod.json").read_text())["levels"]
raw = (dest / level["world"]).read_bytes()
doc = json.loads(raw[20:20+struct.unpack_from("<I",raw,12)[0]])
assert doc["extras"]["obm_surfaces"] == 1
nodes = {{n["name"]: n for n in doc["nodes"]}}
visible, proxy = nodes["geo_DisplayCase"], nodes["col_DisplayCase"]
assert visible["extras"]["obm_surface"] and not visible["extras"]["collide"]
assert proxy["extras"]["collide"] and not proxy["extras"].get("obm_surface")
def primitive(n):
    return doc["meshes"][n["mesh"]]["primitives"][0]
p = primitive(visible)
assert "NORMAL" in p["attributes"]
assert doc["accessors"][p["indices"]]["count"] > doc["accessors"][primitive(proxy)["indices"]]["count"] == 36
record = doc["materials"][p["material"]]
assert abs(record["pbrMetallicRoughness"]["metallicFactor"] - .8) < .001
assert abs(record["extensions"]["KHR_materials_clearcoat"]["clearcoatFactor"] - .4) < .001
print("DETAIL_OK")
"""
            self.assertIn("DETAIL_OK", _run_blender(self.blender, code).stdout)

    def test_prefabs_graph_and_texture_restore(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-studio-") as tmp:
            code = f"""
import bpy
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as add
c = bpy.context
add.repo_bridge.get_prefs(c).repo_root = {str(ROOT)!r}
add.repo_bridge.ensure_sys_path(c)
bpy.ops.obm.new_empty_level()
s = c.scene
for i, kit in enumerate(add.kits.KITS):
    s.cursor.location = (i*4,7,0)
    assert 'FINISHED' in bpy.ops.obm.place_kit(kind=kit)
    if kit == 'double_door':
        assert len(list(add.review.parts(c.active_object))) == 2
    if kit == 'telephone':
        phone = c.active_object
bpy.ops.object.select_all(action="DESELECT")
for obj in s.objects:
    if obj.obm.role in add.routines.ACTORS:
        obj.select_set(True)
assert 'FINISHED' in bpy.ops.obm.cast_routine(kind='conversation')
tree = bpy.data.node_groups.new('Branch','OBM_MissionTree')
s.obm_mission = tree
event = tree.nodes.new('OBM_Event')
event.event, event.room = 'use', phone
counter = tree.nodes.new('OBM_Action')
counter.kind, counter.value = 'add', 'visits'
branch = tree.nodes.new('OBM_Branch')
branch.test, branch.value = 'counter_at_least', 'visits'
timer = tree.nodes.new('OBM_Action')
timer.kind, timer.duration = 'wait', .5
warning = tree.nodes.new('OBM_Action')
warning.kind, warning.value = 'warning', 'wrong branch'
for a,i,b in [(event,0,counter),(counter,0,branch),(branch,0,timer),(branch,1,warning)]:
    tree.links.new(a.outputs[i],b.inputs[0])
room = next(o for o in s.objects if o.obm.role=='ROOM')
room.obm.room_environment = True
room.obm.room_haze = .35
add.studio.select(c,room)
assert 'FINISHED' in bpy.ops.obm.room_sound()
s.obm.map_size, s.obm.bake_samples = '256',2
bpy.ops.mesh.primitive_cube_add(size=.9,location=(.5,0,.5))
obj = c.active_object
obj.obm.role = 'MESH'
source = obj.data
assert 'FINISHED' in bpy.ops.obm.texture_bake()
assert obj.obm.source_mesh == source and len(obj.data.uv_layers)==1 and add.lighting.has_bake(obj)
tex = next(n for n in obj.data.materials[0].node_tree.nodes if n.type=='TEX_IMAGE')
assert tex.image.packed_file
root = Path({tmp!r})/'test'
add.builder_custom.export_level_mod(c,root)
lua = (root/'levels/custom_contract/mission.lua').read_text(encoding="utf-8")
assert 'editorUse[id]' in lua and 't:wait(0.5)' in lua
assert 'm.counters["visits"]' in lua and 'wrong branch' in lua and '["volumes"]' in lua
assert '"meet"' in lua and '"await"' in lua and 'rehearse.json' not in lua
add.studio.select(c,obj)
assert 'FINISHED' in bpy.ops.obm.restore_materials()
assert obj.data==source
print("STUDIO_OK")
"""
            self.assertIn("STUDIO_OK", _run_blender(self.blender, code).stdout)

    def test_cycles_lighting(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-lighting-") as tmp:
            code = f"""
import bpy, json
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
ctx = bpy.context
addon.repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
addon.repo_bridge.ensure_sys_path(ctx)
from tools.port.scene.glb import Gltf
bpy.ops.obm.new_empty_level()
scene = ctx.scene
scene.obm.bake_samples = 2
shell = next(addon.lighting.surfaces(ctx))
initial = addon.external_wizard.audit_map_budget(ctx)
shell.obm.collide = False
assert addon.external_wizard.audit_map_budget(ctx)["triangles"] == initial["triangles"]
shell.obm.collide = True
colors = shell.data.color_attributes
paint = colors.new(name="Paint", type="BYTE_COLOR", domain="POINT")
paint.data[0].color = (1, 0, 0, 1)
colors.active_color = paint
lamp = next(o for o in scene.objects if o.type == 'LIGHT')
# The contact comparison needs a static light above the ambient floor.
lamp.obm.light_dynamic = False
bpy.ops.object.select_all(action="DESELECT")
shell.select_set(True)
ctx.view_layer.objects.active = shell
def state():
    return (ctx.view_layer.objects.active, set(ctx.selected_objects), scene.render.engine,
            scene.cycles.samples, scene.render.use_persistent_data, colors.active_color.name,
            scene.world.light_settings.distance,
            colors[colors.render_color_index].name, [o.hide_render for o in scene.objects],
            [m.show_viewport for m in shell.modifiers])
before = state()
name = addon.lighting.LAYER
assert bpy.ops.obm.bake_lighting(selected_only=True) == {{"FINISHED"}}
assert state() == before and list(colors.keys()).count(name) == 1
assert [o for o in scene.objects if addon.lighting.has_bake(o)] == [shell]
assert colors["Paint"].data[0].color[0] == 1
assert all(0 <= v <= 1 for d in colors[name].data for v in d.color)
# Contact shadows must leave the configured ambient light in deep recesses.
assert all(d.color[i] >= scene.obm.default_ambient[i]**2 - .005
           for d in colors[name].data for i in range(3))
with_contacts = [d.color[0] for d in colors[name].data]
strength = scene.obm.bake_contact
scene.obm.bake_contact = 0
assert bpy.ops.obm.bake_lighting(selected_only=True) == {{"FINISHED"}}
assert state() == before
assert any(d.color[0] > old + .01 for old, d in zip(with_contacts, colors[name].data))
scene.obm.bake_contact = strength
lamp.obm.light_dynamic = True
with addon.lighting.bake_setup(ctx, [shell], {{shell}}):
    assert lamp.hide_render and all(o.hide_render for o in scene.objects if o.obm.role in ('NAV', 'ROOM'))
    assert not any(m.show_viewport for m in shell.modifiers if m.type == 'MASK')
assert state() == before
lamp.obm.light_dynamic = False
assert bpy.ops.obm.bake_lighting() == {{"FINISHED"}}
assert state() == before and len(colors) == 2
path = Path({tmp!r}) / "mod"
addon.builder_custom.export_level_mod(ctx, path)
world, = path.rglob("world.glb")
g = Gltf.load(world)
budget = json.loads(scene.obm.budget_cache_json)
assert budget["exported"] and budget["texture_bytes"] > 0
assert budget["glb_bytes"] == world.stat().st_size
assert budget["room_vertices"] >= 0
assert budget["triangles"] == sum(g.json["accessors"][p["indices"]]["count"] // 3
    for n in g.json["nodes"] if "mesh" in n and not n["name"].startswith(("room_", "portal_"))
    for p in g.json["meshes"][n["mesh"]]["primitives"])
node, = [n for n in g.json["nodes"] if n.get("extras", {{}}).get("obm_baked_light")]
for prim in g.json['meshes'][node['mesh']]['primitives']:
    attrs = prim['attributes']
    assert 'COLOR_1' not in attrs
    rgb = g.accessor(attrs['COLOR_0'])
    assert all(min(c[:3]) > 0 for c in rgb), "export used paint instead of light"
assert state() == before and "obm_baked_light" not in shell
# A glTF export can raise the mesh ID's user count in Blender 5.3.
# Only a real linked duplicate should prevent another bake or clear.
addon.lighting.check_mesh_owners([shell])
duplicate = shell.copy()
try:
    for targets in ([shell], [shell, duplicate]):
        try:
            addon.lighting.check_mesh_owners(targets)
        except ValueError as exc:
            assert "shares its mesh" in str(exc)
        else:
            raise AssertionError("Shared lighting would overwrite another object's colours")
finally:
    bpy.data.objects.remove(duplicate)
assert bpy.ops.obm.clear_lighting(selected_only=True) == {{"FINISHED"}}
assert state() == before and colors.keys() == ['Paint']
assert colors["Paint"].data[0].color[0] == 1
print("LIGHTING_OK")
"""
            self.assertIn("LIGHTING_OK", _run_blender(self.blender, code).stdout)

    def test_partial_bake(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-rebake-") as tmp:
            code = f"""
import bpy
import numpy as np
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
ctx = bpy.context
addon.repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
addon.repo_bridge.ensure_sys_path(ctx)
rebake, facecheck = addon.lighting.rebake, addon.facecheck
bpy.ops.obm.new_empty_level()
scene = ctx.scene
s = scene.obm
for obj in list(scene.objects):
    if obj.type in {{'MESH', 'LIGHT'}}:
        bpy.data.objects.remove(obj)
s.detailed_surfaces, s.reflections = True, False
s.lightmap_size, s.bake_samples, s.bake_bounces, s.bake_contact = '256', 16, 3, 0
s.light_scale, s.default_ambient = 60, (0, 0, 0)
s.lightmap_denoise = False  # it looks at the whole page
scene.world = None

def cube(name, lo, hi):
    lo, hi = np.array(lo), np.array(hi)
    bpy.ops.mesh.primitive_cube_add(size=1, location=tuple((lo + hi) / 2), scale=tuple(hi - lo))
    ctx.object.name, ctx.object.obm.role = name, 'MESH'
    bpy.ops.object.transform_apply(location=False, rotation=False)
    return ctx.object

# Two closed rooms of 4 m, each with a lamp of its own. Their walls are single slabs with many faces.
for room, x in enumerate((0, 6)):
    for name, lo, hi in (('floor', (0,0,-.1), (4,4,0)), ('top', (0,0,3), (4,4,3.1)), ('west', (-.1,0,0), (0,4,3)),
                         ('east', (4,0,0), (4.1,4,3)), ('south', (0,-.1,0), (4,0,3)), ('north', (0,4,0), (4,4.1,3))):
        obj = cube(f'{{name}}{{room}}', np.array(lo) + (x,0,0), np.array(hi) + (x,0,0))
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.mesh.subdivide(number_cuts=5)
        bpy.ops.object.mode_set(mode='OBJECT')
    bpy.ops.object.light_add(type='POINT', location=(x+2, 2, 2.7))
    ctx.object.name, ctx.object.data.energy = f'lamp{{room}}', 3
crate = cube('crate', (.5, 1.5, .01), (1.3, 2.3, .9))
ctx.view_layer.update()

def light(name):
    # Of the upper sides alone: the others are dark, and an atlas fills those from their neighbours.
    obj = scene.objects[name]
    top = [p.normal.z > .9 for p in obj.data.polygons]
    if s.bake_method == 'VERTEX':
        values = np.empty(len(obj.data.loops) * 4, np.float32)
        obj.data.color_attributes[addon.lighting.LAYER].data.foreach_get('color', values)
        return np.sqrt(values.reshape(-1, 4, 4)[top, :, :3])
    image = obj.obm.lightmap
    pixels = np.array(image.pixels[:], np.float32).reshape(image.size[1], image.size[0], 4)
    uv = np.array([v.vector[:] for v in obj.data.uv_layers[addon.lightmaps.UV_NAME].uv]).reshape(-1, 4, 2).mean(1)
    at = np.clip((uv * image.size[0]).astype(int), 0, image.size[0] - 1)
    return 2 * pixels[at[:, 1], at[:, 0], :3][top]

def same(a, b):
    return np.abs(a - b).max() < .01  # less than the noise of a new bake

changes = []
begin = rebake.Change.__init__
def watched(self, *args):
    begin(self, *args)
    changes.append(self)
rebake.Change.__init__ = watched

for method in ('VERTEX', 'LIGHTMAP'):
    s.bake_method = method
    s.bake_cache = str(Path({tmp!r}) / method)
    assert bpy.ops.obm.bake_lighting() == {{'FINISHED'}}
    first = {{name: light(name) for name in ('floor0', 'floor1', 'crate')}}
    assert first['floor0'].max() > .2, method
    # The noise would be another one if anything were baked.
    scene.cycles.seed += 1
    assert bpy.ops.obm.bake_lighting() == {{'FINISHED'}} and not changes
    assert all(same(light(name), old) for name, old in first.items()), method
    # What moves in one room does not reach the other.
    crate.location.x += 1.8
    ctx.view_layer.update()
    assert bpy.ops.obm.bake_lighting() == {{'FINISHED'}}
    change, = changes
    changes.clear()
    assert change.faces == 12 and not change.lamps and not change.everything
    boxes = change.now.groups
    known = (boxes['lo'][change.known], boxes['hi'][change.known])
    assert change.known.any() and known[1][:, 0].max() < 5, "the light went through the wall"
    partial = {{name: light(name) for name in first}}
    assert np.abs(partial['floor0'] - first['floor0']).max() > .05
    assert same(partial['floor1'], first['floor1']), method
    # A complete bake finds the same light, but for its noise.
    s.bake_reuse = False
    assert bpy.ops.obm.bake_lighting() == {{'FINISHED'}} and not changes
    s.bake_reuse = True
    for name in ('floor0', 'floor1'):
        apart = light(name) - partial[name]
        assert abs(apart.mean()) < .02 and np.median(np.abs(apart)) < .06, (method, name, apart.mean())
    assert not same(light('floor1'), partial['floor1'])
    # A lamp reaches its room alone.
    before = light('floor1')
    scene.objects['lamp0'].data.energy = 1.5
    assert bpy.ops.obm.bake_lighting() == {{'FINISHED'}}
    change, = changes
    changes.clear()
    assert change.lamps == 2 and not change.faces and same(light('floor1'), before)
    assert light('floor0').mean() < partial['floor0'].mean() * .9
    # Other settings start over.
    s.bake_bounces = 2
    assert bpy.ops.obm.bake_lighting() == {{'FINISHED'}} and changes and all(c.everything for c in changes)
    changes.clear()
    s.bake_bounces, scene.objects['lamp0'].data.energy = 3, 3
    crate.location.x -= 1.8
    ctx.view_layer.update()

# A script can bake loose faces of its own.
geometry = list(addon.lighting.surfaces(ctx))
points = np.array([(1, 1, .001), (2, 1, .001), (1, 2, .001), (7, 1, .001), (8, 1, .001), (7, 2, .001)], dtype=np.float32)
up = np.tile((0, 0, 1.), (6, 1))
def loose():
    with rebake.hold(ctx, geometry) as session:
        return session.loose('mine', points, np.array([3, 3]), up, up[:2], 'about')
mine = loose()
assert mine.todo.all()
mine.light[:] = .5
mine.save()
mine = loose()
assert not mine.todo.any() and np.allclose(mine.light, .5)
crate.location.x += 1.8
ctx.view_layer.update()
assert loose().todo.tolist() == [True, False]

# A crate that is inside out is found and turned.
bpy.ops.object.select_all(action='DESELECT')
crate.select_set(True)
assert not facecheck.faults(ctx)[0]
crate.data.flip_normals()
found, _ = facecheck.faults(ctx)
assert [(f.name, f.kind) for f in found] == [('crate', 'inside out')] and 'crate has faces' in facecheck.summary(found)
assert any(i['object'] == 'crate' and 'is inside out' in i['message'] for i in addon.review.audit(ctx))
assert bpy.ops.obm.turn_faces() == {{'FINISHED'}} and not facecheck.faults(ctx)[0]
print("REBAKE_OK")
"""
            self.assertIn("REBAKE_OK", _run_blender(self.blender, code).stdout)

    def test_cycles_lightmap(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-lightmap-") as tmp:
            code = f"""
import bpy
import numpy as np
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
ctx = bpy.context
addon.repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
addon.repo_bridge.ensure_sys_path(ctx)
from tools.port.scene.glb import Gltf
bpy.ops.obm.new_empty_level()
scene = ctx.scene
settings = scene.obm
settings.detailed_surfaces = True
settings.bake_method = 'LIGHTMAP'
settings.lightmap_size = '256'
settings.bake_samples = 8
settings.bake_bounces = 5
settings.bake_indirect = True
settings.bake_contact = .25
for obj in scene.objects:
    if obj.type == 'LIGHT':
        obj.hide_render = True
# With only four vertices, a corner-only bake cannot record this shadow.
bpy.ops.object.light_add(type='SUN', location=(0,0,15))
ctx.object.data.energy = 3
ctx.object.data.angle = .01
bpy.ops.mesh.primitive_cube_add(size=1, location=(0,0,10.8))
blocker = ctx.object
blocker.obm.role = 'MESH'
bpy.ops.mesh.primitive_plane_add(size=4, location=(0,0,10))
plane = ctx.object
plane.name = 'GIReceiver'
plane.obm.role = 'MESH'
mat = bpy.data.materials.new('Finish')
mat.use_nodes = True
plane.data.materials.append(mat)
uv = plane.data.uv_layers[0]
original = [tuple(x.vector) for x in uv.uv]
bpy.ops.mesh.primitive_plane_add(size=1, location=(3,0,10))
second = ctx.object
second.name = 'SecondGI'
second.obm.role = 'MESH'
plane.select_set(True)
before = (set(scene.objects.keys()), scene.render.engine, scene.cycles.diffuse_bounces,
          scene.cycles.max_bounces, set(ctx.selected_objects), ctx.active_object)
assert bpy.ops.obm.bake_lighting(selected_only=True) == {{"FINISHED"}}
assert before == (set(scene.objects.keys()), scene.render.engine, scene.cycles.diffuse_bounces,
                  scene.cycles.max_bounces, set(ctx.selected_objects), ctx.active_object)
assert not blocker.obm.lightmap and plane.obm.lightmap == second.obm.lightmap
assert plane.data.materials[0] == mat and plane.data.uv_layers.active_render_index == 0
assert [tuple(x.vector) for x in plane.data.uv_layers[0].uv] == original
image = plane.obm.lightmap
pixels = np.array(image.pixels[:]).reshape(256,256,4)
corners = np.array([v.vector[:] for v in plane.data.uv_layers['OBM Baked UV'].uv])
def intensity(uv):
    x,y = (uv * 256).astype(int)
    return pixels[y-1:y+2,x-1:x+2,:3].mean()
center = corners.mean(axis=0)
assert intensity(center) + .1 < intensity(center*.4 + corners[0]*.6)
dest = Path({tmp!r}) / "export"
meta = addon.builder_custom.export_level_mod(ctx, dest)
model = Gltf.load(dest / "levels" / meta["level_id"] / "world.glb")
doc = model.json
receivers = [n for n in doc['nodes'] if 'obm_lightmap' in n.get('extras', {{}})]
assert len(receivers) == 2, receivers
info = receivers[0]['extras']['obm_lightmap']
assert info == receivers[1]['extras']['obm_lightmap'] and info['texCoord'] == 1
for obj in receivers:
    prim = doc['meshes'][obj['mesh']]['primitives'][0]
    assert 'TEXCOORD_1' in prim['attributes']
idx = doc['textures'][info['index']]['source']
view = doc['bufferViews'][doc['images'][idx]['bufferView']]
start = view['byteOffset']
assert model.buffers[0][start:start+view['byteLength']] == image.packed_file.data
second.select_set(False)
assert bpy.ops.obm.clear_lighting(selected_only=True) == {{"FINISHED"}}
assert plane.obm.lightmap is None and len(plane.data.uv_layers) == 1
assert second.obm.lightmap == image and image.packed_file
# A non-shadow-casting receiver uses a separate atlas, even in one bake.
second.visible_shadow = False
second.select_set(True)
settings.lightmap_denoise = False
settings.bake_contact = 0
assert bpy.ops.obm.bake_lighting(selected_only=True) == {{"FINISHED"}}
assert plane.obm.lightmap and second.obm.lightmap and plane.obm.lightmap != second.obm.lightmap
assert not second.visible_shadow and not blocker.hide_render
assert len(plane.data.uv_layers) == len(second.data.uv_layers) == 2
assert addon.external_wizard.audit_map_budget(ctx)['texture_bytes'] >= 2*256*256*4
print("GI_OK")
"""
            self.assertIn("GI_OK", _run_blender(self.blender, code).stdout)

    def test_cycles_reflections(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-reflections-") as tmp:
            code = f"""
import bpy
import numpy as np
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
ctx = bpy.context
addon.repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
addon.repo_bridge.ensure_sys_path(ctx)
from tools.port.scene.glb import Gltf
reflections = addon.reflections
# Every direction finds its own colour again, also across the folds.
size = 64
yy, xx = np.mgrid[0:size, 0:2*size]
turn, tilt = (xx + .5) / size * np.pi - np.pi, (yy + .5) / size * np.pi - np.pi / 2
panorama = np.stack((np.sin(turn)*np.cos(tilt), np.sin(tilt), -np.cos(turn)*np.cos(tilt)), -1).astype(np.float32) + 1
assert np.abs(reflections.look(panorama, reflections.directions(32)) - 1 - reflections.directions(32)).max() < .02
sheet = reflections.levels(panorama, size)
assert sheet.shape == (64, 96, 3) and not sheet[48:, 64:].any()
top = sheet[31:33, 31:33].mean(axis=(0, 1)) - 1
assert top[1] > .9 and abs(top[0]) < .02 and abs(top[2]) < .02
assert sheet[31, 60, 0] > 1.7 and sheet[60, 31, 2] > 1.7  # right is +X, down is +Z
light = np.array([[[0, .25, 3.9], [9, 60, 1], [200, 0, 0]]], dtype=np.float32)
c = np.round(reflections.encode(light) * 255) / 255
assert c[0, 0, 3] == 1 and np.allclose(c[..., :3]**2 * (64 - 60*c[..., 3:]), np.minimum(light, 64), rtol=.05, atol=.02)

bpy.ops.obm.new_empty_level()
scene = ctx.scene
settings = scene.obm
settings.detailed_surfaces = True
settings.bake_method = 'LIGHTMAP'
settings.lightmap_size = '256'
settings.reflection_size = '128'
settings.bake_samples = 8
for obj in list(scene.objects):
    if obj.type == 'LIGHT' or obj.obm.role == 'ROOM':
        bpy.data.objects.remove(obj)

def cube(name, lo, hi, role='MESH'):
    lo, hi = np.array(lo), np.array(hi)
    bpy.ops.mesh.primitive_cube_add(size=1, location=tuple((lo + hi) / 2), scale=tuple(hi - lo))
    ctx.object.name, ctx.object.obm.role = name, role
    bpy.ops.object.transform_apply(location=False, rotation=False)
    return ctx.object

# A room 50 m from the rest of the level, with a block over the middle of its floor.
x = 50
room = cube('room_Test', (x, 0, 0), (x+6, 4, 3), 'ROOM')
room.hide_render = True
walls = [cube('Floor', (x, 0, -.2), (x+6, 4, 0)), cube('Ceiling', (x, 0, 3), (x+6, 4, 3.2)),
         cube('West', (x-.2, 0, 0), (x, 4, 3)), cube('East', (x+6, 0, 0), (x+6.2, 4, 3)),
         cube('South', (x, -.2, 0), (x+6, 0, 3)), cube('North', (x, 4, 0), (x+6, 4.2, 3))]
block = cube('Block', (x+2.5, 1.5, 0), (x+3.5, 2.5, 2))
red = bpy.data.materials.new('Red')
red.use_nodes = True
red.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (1, 0, 0, 1)
walls[5].data.materials.append(red)
brass = bpy.data.materials.new('Brass')
brass.use_nodes = True
brass.node_tree.nodes['Principled BSDF'].inputs['Metallic'].default_value = 1
walls[4].data.materials.append(brass)
# A dim screen in the west shows its own colour, whatever the scale of the lights.
blue = bpy.data.materials.new('Screen')
blue.use_nodes = True
shader = blue.node_tree.nodes['Principled BSDF']
shader.inputs['Base Color'].default_value = (0, 0, 0, 1)
shader.inputs['Emission Color'].default_value = (0, 0, 1, 1)
shader.inputs['Emission Strength'].default_value = .1
shader.inputs['Specular IOR Level'].default_value = 0
walls[2].data.materials.append(blue)
settings.light_scale, settings.default_ambient = 100, (0, 0, 0)
bpy.ops.object.light_add(type='POINT', location=(x+1.2, 2, 2.5))
lamp = ctx.object
lamp.data.energy, lamp.data.shadow_soft_size = 4, .1
bpy.ops.object.select_all(action='DESELECT')
for obj in walls:
    obj.select_set(True)

def state():
    return (set(scene.objects.keys()), set(bpy.data.scenes.keys()), len(bpy.data.cameras), len(bpy.data.materials),
            scene.render.engine, set(ctx.selected_objects), ctx.active_object, lamp.visible_camera, scene.camera)

def probe(owner):
    image = owner.reflection
    p = np.array(image.pixels[:]).reshape(*image.size[::-1], 4)[::-1]
    return p[..., :3]**2 * (64 - 60*p[..., 3:])

before = state()
assert bpy.ops.obm.bake_lighting(selected_only=True) == {{"FINISHED"}}
assert state() == before
assert all(obj.obm.lightmap for obj in walls) and walls[4].data.materials[0] == brass
assert np.array(walls[4].data.color_attributes['OBM Baked Light'].data[0].color[:3]).max() > .01, "metal baked black"
image, centre = room.obm.reflection, np.array(room.obm.reflection_centre)
assert image.size[:] == (192, 128) and image.packed_file and image.colorspace_settings.name == 'Non-Color'
assert x < centre[0] < x+6 and 0 < centre[1] < 4 and 0 < centre[2] < 3
assert not (x+2.3 < centre[0] < x+3.7 and 1.3 < centre[1] < 2.7 and centre[2] < 2.2), "probe in or on the block"
picture = probe(room.obm)[:, :128]
reddest = np.argwhere(picture[..., 0] > 2 * picture[..., 1:].max(axis=-1))[:, 0]
assert len(reddest) > 100 and np.median(reddest) < 48, "the red wall is not in the north"
screen = picture[62:66, 8:16]
assert np.allclose(screen[..., 2], .1, atol=.02) or not reflections.oiio, screen[..., 2]
assert screen[..., :2].max() < .02, "the screen is not in the west"
assert picture.max() > 8, "the lamp is missing"

# Bake the probes alone. An empty moves one, and the lamp can stay out of it.
bpy.ops.object.empty_add(location=(x+5, 1, 1.5))
ctx.object.name = 'probe_Test'
bpy.ops.object.empty_add(type='CUBE', location=(x-3.1, 2, 1.5))
yard = ctx.object
yard.name, yard.scale = 'probe_Yard', (3, 2, 1.5)
ctx.view_layer.update()
lamp.visible_glossy = False
lightmap = walls[0].obm.lightmap
assert bpy.ops.obm.bake_reflections() == {{"FINISHED"}}
assert walls[0].obm.lightmap == lightmap and room.obm.reflection
assert np.allclose(room.obm.reflection_centre, (x+5, 1, 1.5))
picture = probe(room.obm)[:, :128]
assert picture.max() < 5
assert settings.reflection, "the scenery outside the room needs a probe of its own"

# Validation runs before anything old is dropped.
kept = room.obm.reflection
ctx.scene.objects['probe_Test'].location = (x+3, 2, 1)
ctx.view_layer.update()
try:
    bpy.ops.obm.bake_reflections()
except RuntimeError as exc:
    assert 'inside solid geometry' in str(exc)
else:
    raise AssertionError('Baked from inside a block')
assert room.obm.reflection == kept

dest = Path({tmp!r}) / "export"
meta = addon.builder_custom.export_level_mod(ctx, dest)
path = dest / "levels" / meta["level_id"] / "world.glb"
model = Gltf.load(path)
doc = model.json
inside, fitted, outside = sorted(doc['extras']['obm_probes'], key=lambda p: -p['box'][1][0] if 'box' in p else 0)
assert np.allclose(fitted['box'], ((x-6.1, 0, -4), (x-.1, 3, 0))) and fitted['centre'][1] == 1.6
assert np.allclose(inside['centre'], (x+5, 1.5, -1)) and np.allclose(inside['box'], ((x, 0, -4), (x+6, 3, 0)))
assert 'box' not in outside and outside['index'] != inside['index']
view = doc['bufferViews'][doc['images'][doc['textures'][inside['index']]['source']]['bufferView']]
assert model.buffers[0][view['byteOffset']:][:view['byteLength']] == room.obm.reflection.packed_file.data
textures = addon.external_wizard.audit_map_budget(ctx)['texture_bytes']
settings.reflections = False
assert addon.external_wizard.audit_map_budget(ctx)['texture_bytes'] == textures - 3*192*128*4
addon.builder_custom.export_level_mod(ctx, dest, allow_overwrite=True)
assert 'obm_probes' not in Gltf.load(path).json['extras']
settings.reflections = True
room.location.x += 20
ctx.view_layer.update()
try:
    addon.builder_custom.export_level_mod(ctx, dest, allow_overwrite=True)
except ValueError as exc:
    assert 'has moved' in str(exc)
else:
    raise AssertionError('Exported reflections of another place')
room.location.x -= 20
assert bpy.ops.obm.clear_lighting(selected_only=False) == {{"FINISHED"}}
assert room.obm.reflection is None and yard.obm.reflection is None and settings.reflection is None
print("REFLECTIONS_OK")
"""
            self.assertIn("REFLECTIONS_OK", _run_blender(self.blender, code).stdout)

    def test_world_budget(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        code = r"""
import bpy, json, struct
from types import SimpleNamespace
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default.openblood_blender.builder_custom import _check_world_budget

# Three materials sharing a 4K image still need three decoded copies.
# Use metadata only so testing the caps does not allocate a huge world.
def check(room_vertices=3, extra_material=False, corners=1_799_997, detailed=False, height=4096):
    png = b"\x89PNG\r\n\x1a\n" + bytes(8) + struct.pack(">II", 4096, height)
    materials = [dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0)))] * 3
    if extra_material:
        materials.append({})  # adds one 8x8 white texture
    counts = [corners - 3 * (len(materials)-1)] + [3] * (len(materials)-1)
    geometry = [dict(attributes=dict(POSITION=i), material=i) for i in range(len(counts))]
    room = dict(attributes=dict(POSITION=len(counts)))
    doc = dict(nodes=[dict(mesh=0), dict(mesh=1, name="room_A")],
               meshes=[dict(primitives=geometry), dict(primitives=[room])],
               accessors=[dict(count=n) for n in counts + [room_vertices]],
               materials=materials, textures=[dict(source=0)], images=[dict(bufferView=0)], bufferViews=[{}])
    bpy.context.scene.obm.detailed_surfaces = detailed
    if detailed:
        doc["nodes"][0]["extras"] = dict(obm_surface=True, collide=False)
        materials[0]["normalTexture"] = dict(index=0)
    _check_world_budget(bpy.context.scene, SimpleNamespace(doc=doc, bin=png))

check()
budget = json.loads(bpy.context.scene.obm.budget_cache_json)
assert budget["texture_bytes"] == 192 * 1024**2 and budget["triangles"] == 599_999
for label, opts in [("triangles", dict(room_vertices=4)), ("textures", dict(extra_material=True)),
                    ("1024 MiB", dict(detailed=True, height=65_537))]:
    try:
        check(**opts)
    except ValueError as exc:
        assert label in str(exc)
    else:
        raise AssertionError("Over-budget export accepted")
check(detailed=True, height=65_536)
check(corners=11_999_997, detailed=True)
budget = json.loads(bpy.context.scene.obm.budget_cache_json)
assert budget["texture_bytes"] == 64 * 1024**2 and budget["triangles"] == 3_999_999
try:
    check(corners=12_000_000, detailed=True)
except ValueError as exc:
    assert "triangles" in str(exc)
else:
    raise AssertionError("High-detail export ignored room vertices")
print("BUDGET_OK")
"""
        self.assertIn("BUDGET_OK", _run_blender(self.blender, code).stdout)

    def test_steam_prop_and_mission_graph(self):
        pc = os.environ.get("OPENBLOOD_TEST_PC_INSTALL")
        exe = os.environ.get("OPENBLOOD_TEST_GAME_EXE")
        if not (self.blender and pc and exe):
            self.skipTest("Set OPENBLOOD_BLENDER, OPENBLOOD_TEST_PC_INSTALL and OPENBLOOD_TEST_GAME_EXE")
        with tempfile.TemporaryDirectory(prefix="obm-steam-test-") as tmp:
            code = f"""
import bpy, json, zipfile
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
ctx = bpy.context
prefs = addon.repo_bridge.get_prefs(ctx)
prefs.pc_install = {pc!r}
prefs.game_exe = {exe!r}
prefs.repo_root = {str(ROOT)!r}
addon.repo_bridge.ensure_sys_path(ctx)
bpy.ops.obm.new_empty_level()
scene = ctx.scene
assert scene.obm.asset_mission == "ALL"
target = next(o for o in scene.objects if o.obm.role == "TARGET")
addon.ops_create.select_only(ctx, target)
addon.workflow.scan(ctx, "actor")
assert bpy.ops.obm.place_asset(kind="actor", asset="M05:307") == {{"FINISHED"}}
assert len(target.data.vertices) > 500 and len(target.data.uv_layers) == 1
assert target.obm.role == "TARGET" and target.data.get("obm_preview")
assert any(m.use_nodes for m in target.data.materials)
# Exercise the reference-only .blend library round trip and append handler.
from tools.port.editor import blender_library, preview_bank
from unittest.mock import patch
library_dir = Path({tmp!r}) / "library"
library_dir.mkdir()
source = addon.repo_bridge.resolve_iso(ctx)
bank = preview_bank.bank(source, "M05")
with patch.object(bank, "names", {{307: bank.names[307]}}), patch.object(preview_bank, "bank", return_value=bank):
    blender_library.catalogs(library_dir)
    blender_library.build(library_dir, source, "M05")
scene.obm.drop_role = "GUARD"
with bpy.data.libraries.load(str(library_dir / "M05.blend"), assets_only=True, link=False) as (available, loaded):
    assert len(available.objects) == 1
    loaded.objects = available.objects
dropped, = loaded.objects
scene.collection.objects.link(dropped)
if not hasattr(bpy.app.handlers, "blend_import_post"):
    addon.library._pending_drops()
assert dropped.obm.role == "GUARD" and dropped.obm.actor_role == "guard"
assert dropped["obm_geom"] == 307 and not dropped.get("obm_library_drop")
assert len(dropped.data.vertices) == len(target.data.vertices)
assert not dropped.obm.patrol_curve and not dropped.obm.actor_lua
scene.obm.asset_mission = "M02"
addon.workflow.scan(ctx)
assert bpy.ops.obm.place_asset(asset="M02:524") == {{"FINISHED"}}
assert target["obm_source"] == "M05"
scene.obm.asset_mission = "M10"
addon.workflow.scan(ctx, "pickup")
assert bpy.ops.obm.place_asset(kind="pickup", new_role="PICKUP", asset="M10:13756") == {{"FINISHED"}}
assert ctx.active_object.obm.pickup_custom_template == "Item_KeyCard_Room_807"
scene.obm.asset_mission = "M05"
addon.workflow.scan(ctx, "outfit")
assert bpy.ops.obm.place_asset(kind="outfit", new_role="DISGUISE", asset="M05:526") == {{"FINISHED"}}
assert ctx.active_object.obm.disguise_custom_outfit == "HitmanAs!CatererMale_01"
assert bpy.ops.obm.edit_mission() == {{"FINISHED"}}
tree = scene.obm_mission
action = tree.nodes.new("OBM_Action")
action.kind = "patrol"
action.actor = next(o for o in scene.objects if o.obm.role == "GUARD" and o.obm.patrol_curve)
action.destination = action.actor.obm.patrol_curve
addon.ops_create.select_only(ctx, action.actor)
action.actor.obm.patrol_pace = "run"
action.actor.obm.patrol_stop_actions_json = json.dumps({{"0": {{"type": "wait", "seconds": 2}}}})
assert bpy.ops.obm.create_actor_lua() == {{"FINISHED"}}
script = action.actor.obm.actor_lua
assert "wait = 2.0" in script.as_string() and '"return", true' in script.as_string()
script.write("-- manual edit retained on export")
tree.links.new(tree.nodes[1].outputs[0], action.inputs[0])
scene.obm.texture_limit = "2048"
scene.obm.surface_mission = "M05"
shell = next(o.obm.room_shell for o in scene.objects if o.obm.role == "ROOM")
addon.ops_create.select_only(ctx, shell)
assert bpy.ops.obm.material_page() == {{"FINISHED"}}
number = addon.surfaces._page[4][0][0]
assert bpy.ops.obm.apply_surface(number=number) == {{"FINISHED"}}
material = shell.active_material
assert bpy.ops.obm.export_level_mod(directory={tmp!r}, package=True) == {{"FINISHED"}}
out = Path({tmp!r})
with zipfile.ZipFile(out / "custom_contract.zip") as archive:
    folder = "levels/custom_contract/"
    level = json.loads(archive.read("mod.json"))["levels"][0]
    assert level["world"] == folder + "world.glb" and level["mission"] == folder + "mission.lua"
    assert not set(level).intersection(("base_scene", "scene_code", "mission_slot", "recipe"))
    data = archive.read(level["world"])
    doc = json.loads(data[20:20+int.from_bytes(data[12:16], "little")])
    refs = {{r["kind"]: r for r in doc["extras"]["obm_assets"]}}
    assert refs["pickup"]["mission"] == "M10" and refs["outfit"]["mission"] == "M05"
    table = refs["prop"]
    assert table["name"] == "Fc02A_Table_Marble_01" and table["mission"] == "M02"
    assert table["geom"] == 524 and table["kind"] == "prop"
    assert all("Fc02A_Table" not in m.get("name", "") for m in doc["meshes"])
    actors = [n["extras"]["appearance"] for n in doc["nodes"] if "appearance" in n.get("extras", {{}})]
    assert len(actors) == 2 and actors[0] == actors[1]
    assert actors[0]["mission"] == "M05" and actors[0]["geom"] == 307 and actors[0]["name"].endswith("Clown")
    assert b"OBM Preview" not in data and not doc.get("images")
    assert shell.active_material == material and material.use_nodes
    assert any(m.get("extras", {{}}).get("obm_texture_source") == "M05" and
               m["extras"]["obm_texture_id"] == number for m in doc["materials"])
    assert b"WorldExit" in archive.read(level["mission"])
    lua = archive.read(folder + "mission.lua")
    assert b"manual edit retained on export" in lua and b"updates[actor] = patrol(" in lua
    assert lua.index(b"if actor then stopRoutine(actor)") < lua.index(b"updates[actor] = patrol({{")
    assert not any(n.startswith("raw/") for n in archive.namelist())
print("STEAM_OK")
"""
            self.assertIn("STEAM_OK", _run_blender(self.blender, code).stdout)

    def test_plan_routine_and_live_export(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-plan-") as tmp:
            code = f"""
import bpy, json
from pathlib import Path
from mathutils import Vector
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default import openblood_blender as addon
ctx = bpy.context
prefs = addon.repo_bridge.get_prefs(ctx)
prefs.repo_root = {str(ROOT)!r}
prefs.build_dir = {tmp!r}
addon.repo_bridge.ensure_sys_path(ctx)
from tools.port.scene import glb
bpy.ops.obm.new_empty_level()
scene = ctx.scene
scene.obm.live_edit = True
assert scene.obm.interior_view
room = addon.architecture.draw_room(ctx, Vector((25,0,0)), Vector((30,5,0)))
room.obm.room_zone, room.obm.custom_access = "Restricted", True
bpy.ops.obm.permission(outfit="TestUniform_02")
shell = room.obm.room_shell
scene.cursor.location = (25,2,0)
bpy.ops.obm.add_entity(role="DOOR")
door = ctx.active_object
scene.cursor.location = (27,5,1)
bpy.ops.obm.window()
ctx.view_layer.update()
def ceiling_hit():
    ctx.view_layer.update()
    mesh = shell.evaluated_get(ctx.evaluated_depsgraph_get())
    return mesh.ray_cast((0,0,1),(0,0,1),distance=6)[0]
assert not ceiling_hit()
assert bpy.ops.obm.interior_view(enabled=False) == {{"FINISHED"}}
assert ceiling_hit()
assert bpy.ops.obm.interior_view() == {{"FINISHED"}}
assert not ceiling_hit()
assert room.display_type == "WIRE" and all(o.display_type == "BOUNDS" for o in scene.objects if o.obm.role == "NAV")
try:
    with addon.interior.complete_shells(ctx):
        assert ceiling_hit()
        raise RuntimeError("cancel export")
except RuntimeError:
    pass
assert not ceiling_hit()
evaluated = shell.evaluated_get(ctx.evaluated_depsgraph_get())
assert not evaluated.ray_cast((-3,-.5,1),(1,0,0),distance=1)[0]
assert not evaluated.ray_cast((-.5,3,1.3),(0,-1,0),distance=1)[0]
assert evaluated.ray_cast((-3,1,1),(1,0,0),distance=1)[0]
addon.ops_create.select_only(ctx, room)
bpy.ops.obm.store_prefab(name="Office")
scene.cursor.location.x += 8
bpy.ops.obm.place_prefab()
copy = next(o for o in ctx.selected_objects if o.obm.role == "ROOM")
assert copy != room and copy.obm.room_shell != shell
cuts = [m for m in copy.obm.room_shell.modifiers if m.type == "BOOLEAN"]
assert len(cuts) == 2 and all(m.object.parent in ctx.selected_objects for m in cuts)
addon.ops_create.select_only(ctx, copy)
assert bpy.ops.obm.snap_building() == {{"FINISHED"}}
ctx.view_layer.update()
assert abs(copy.obm.room_shell.matrix_world.translation.z) < .001
scene.cursor.location = (1,1,0)
addon.ops_create.select_only(ctx, shell)
bpy.ops.obm.station(kind="desk")
station = ctx.active_object
assert station.parent == shell
guard = scene.objects["Guard_01"]
addon.ops_create.select_only(ctx, guard)
bpy.ops.obm.routine()
tree = guard.obm_routine
step = tree.nodes[1]
step.kind, step.target = "visit", station
for kind in ("animation", "say", "signal", "await"):
    n = tree.nodes.new("OBM_RoutineStep")
    n.kind, n.channel, n.line, n.animation = kind, "shift", "Hello", "/UpperBody/Yawn"
    n.target = scene.objects["Target_01"]
    tree.links.new(step.outputs[0], n.inputs[0])
    step = n
ctx.view_layer.update()
normal = Path({tmp!r})/"normal"
addon.builder_custom.export_level_mod(ctx, normal)
base = normal/"levels/custom_contract"
lua = (base/"mission.lua").read_text()
assert "return routine(" in lua and "TestUniform_02" in lua and '["exact"] = true' in lua
assert "Hello" in lua and "shift" in lua and "Yawn" in lua and "EditorPreview" not in lua
assert b"object_Session_" not in (base/"world.glb").read_bytes()
assert not ceiling_hit()
exported = glb.Gltf.load(base/"world.glb").json
assert all("obm" not in sc.get("extras", {{}}) for sc in exported["scenes"])
node = next(n for n in exported["nodes"] if n.get("name") == "geo_"+shell.name)
prims = exported["meshes"][node["mesh"]]["primitives"]
assert max(exported["accessors"][p["attributes"]["POSITION"]]["max"][1] for p in prims) > scene.obm.plan_height + .25
meta = addon.live.export_playtest(ctx)
link = addon.live.Link(ctx)
assert link.path.is_file() and "EditorPreview" in link.path.read_text()
doc = glb.Gltf.load(link.path.with_name("world.glb")).json
assert any(n.get("name") == "object_Session_"+link.data["token"] for n in doc["nodes"])
assert "Edit_" in addon.live.move_command(door.name,[0,0,0],link.data)
assert "obm.mission.actor" in addon.live.move_command(guard.name,[0,0,0],link.data)
assert "move(" in addon.live.move_command(shell.name,[0,0,0],link.data)
text = bpy.data.texts.new("override.lua")
text.write("-- override routine")
guard.obm.actor_lua = text
assert addon.builder_custom.actor_scripts([guard],{{guard.name:"Guard"}})[0]["script"] == "-- override routine"
calls = []
link.call = lambda command: calls.append(command)
link.watch(ctx)
assert link.changed and not calls
link.changed = (link.changed[0], 0)
link.watch(ctx)
assert calls[-1] == "obm.reload()" and "-- override routine" in link.path.read_text()
assert "return routine(" in (link.root/"previous-mission.lua").read_text()
print("PLAN_OK")
"""
            self.assertIn("PLAN_OK", _run_blender(self.blender, code).stdout)

    def test_interactive_stairwell(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-stairs-") as tmp:
            code = f"""
import bpy, json, struct
from mathutils import Vector
from pathlib import Path
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default.openblood_blender import builder_custom as builder, navigation, ops_create as ops, patrols, repo_bridge
ctx = bpy.context
repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
bpy.ops.obm.new_empty_level()
s = ctx.scene
def one(role):
    return next(o for o in s.objects if o.obm.role == role)
ops.select_only(ctx, one("ROOM"))
assert bpy.ops.obm.stack_story() == {{"FINISHED"}}
ctx.view_layer.update()
net = navigation.Network(s)
assert not net.inspect(s), net.problems
guard = one("GUARD")
start, end = guard.location.copy(), Vector((0, 4, 3.9))
assert net.route(start, end)
curve = ops.create_patrol_curve_for_actor(guard, [start, end])
ops.select_only(ctx, guard)
bpy.ops.obm.set_stop_action(stop_index=0, action_type="wait", seconds=2)
bpy.ops.obm.set_stop_action(stop_index=1, action_type="look", turns=2)
plan = patrols.schedule(guard, net)
assert not patrols.sample(plan, 1)[2] and patrols.sample(plan, 3)[2]
assert (guard.location-start).length < .001
assert patrols.pose(guard.data, start, 0, 1, False, True).shape == (len(guard.data.vertices),3)
curve.data.splines[0].points[1].co.x += 50
assert any("cannot reach stop 1" in issue["message"] for issue in navigation.Network(s).inspect(s))
curve.data.splines[0].points[1].co.x -= 50
door = ops.spawn_entity("DOOR","Main door", Vector((1,1,0)))
assert door.obm.panel_motion == "LEFT"
door.obm.panel_slide = 0
door.obm.panel_motion = "DOUBLE"
ctx.view_layer.update()
assert any("separate left" in issue["message"] for issue in builder.validate_custom_scene(ctx))
door.obm.panel_motion = "LEFT"
door.obm.panel_locked = True
switch = ops.spawn_entity("SWITCH","Button", Vector((1.9,1,1)))
assert any("compatible target" in issue["message"] for issue in builder.validate_custom_scene(ctx))
switch.obm.linked_target = door
switch.obm.switch_action = "unlock"
ops.select_only(ctx, switch)
bpy.ops.obm.use_script()
bpy.ops.obm.save_preset()
preset = bpy.data.objects["Button Preset"]
assert preset.asset_data and not preset.obm.linked_target and preset.obm.use_script == switch.obm.use_script
lift = ops.spawn_entity("ELEVATOR","Lift",Vector((-4,4,0)))
lift.obm.elevator_floor_height = 3.9
store = ops.spawn_entity("CONTAINER","Wardrobe",Vector((2,0,0)))
store.obm.container_style = "Closet"
bpy.ops.obm.regenerate_navmesh()
net = navigation.Network(s)
assert net.locate(store.location) is None and net.route(start,end)
door.obm.panel_swing = "MINUS"
slider = ops.spawn_entity("DOOR","Sliding door", Vector((-2.5,-4,0)))
slider.obm.panel_motion = "SLIDE"
slider.obm.panel_slide = -1.8
ctx.view_layer.update()
out = Path({str(tmp)!r}) / "example"
builder.export_level_mod(ctx, out)
lua = next(out.rglob("mission.lua")).read_text(encoding="utf-8")
assert "state.uses" in lua and "turns = 2" in lua and "wait = 2.0" in lua
assert "Button Preset" not in lua and "obm.player.teleport" not in lua
data = next(out.rglob("world.glb")).read_bytes()
doc = json.loads(data[20:20+struct.unpack_from("<I",data,12)[0]])
movers = {{n.get("extras", {{}}).get("obm_mover") for n in doc["nodes"]}}
assert builder._stable_id(door.name) in movers and builder._stable_id(lift.name) in movers
anchor = next(n for n in doc["nodes"] if n["name"] == "object_Door_" + builder._stable_id(door.name))
assert anchor["extras"]["door"]["width"] == 150 and anchor["extras"]["door"]["height"] == 235
assert anchor["extras"]["door"]["hinge"] == "LEFT"
slide_anchor = next(n for n in doc["nodes"] if n["name"] == "object_Door_" + builder._stable_id(slider.name))
assert "hinge" not in slide_anchor["extras"]["door"]
assert all(n["extras"]["role"] for n in doc["nodes"] if n["name"].startswith("actor_"))
assert any(n.get("extras", {{}}).get("role") == "guard" for n in doc["nodes"])
assert '["nativeInteractions"] = true' in lua and "obm.world.bind_sliding_door" in lua
assert "obm.world.bind_hinged_door" in lua and "obm.world.set_trespassing" in lua
assert lua.count('["side"] = -1') == 1
assert len([n for n in doc["nodes"] if n["name"].startswith("nav_")]) == 1
print("STAIRWELL_OK")
"""
            self.assertIn("STAIRWELL_OK", _run_blender(self.blender, code).stdout)

    def test_custom_multistory_sandbox_build(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-custom-test-") as tmp:
            out_dir = Path(tmp) / "custom_mod"
            picture = Path(tmp) / "card.png"
            picture.write_bytes(b"\x89PNG\r\n\x1a\n" + struct.pack(">I4sII", 13, b"IHDR", 1920, 1080))
            occupied_dir = Path(tmp) / "occupied_recipe"
            occupied_dir.mkdir()
            sentinel = occupied_dir / "keep_me.txt"
            sentinel.write_text("do not delete", encoding="utf-8")
            code = f"""
import json
import math
from pathlib import Path
import bpy
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default.openblood_blender import builder_custom, repo_bridge

ctx = bpy.context
repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
bpy.ops.obm.new_empty_level()
bpy.ops.obm.add_room()
bpy.ops.obm.stack_story()
bpy.ops.obm.add_stairs()

# Attach a non-PNG JPEG packed texture to a world mesh to verify non-destructive PNG export swap
jpg_path = Path({str(tmp)!r}) / 'wall_test.jpg'
tmp_img = bpy.data.images.new('WallJpgSrc', width=8, height=8, alpha=False)
tmp_img.pixels.foreach_set([0.8, 0.3, 0.2, 1.0] * 64)
tmp_img.filepath_raw = str(jpg_path)
tmp_img.file_format = 'JPEG'
tmp_img.save()
bpy.data.images.remove(tmp_img, do_unlink=True)
jpg_img = bpy.data.images.load(str(jpg_path))
jpg_img.pack()
mat = bpy.data.materials.new('JpgWallMat')
mat.use_nodes = True
tex_node = mat.node_tree.nodes.new('ShaderNodeTexImage')
tex_node.image = jpg_img
mat.node_tree.links.new(tex_node.outputs['Color'], mat.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
geo_obj = next(o for o in ctx.scene.objects if o.type == 'MESH' and o.obm.role == 'MESH')
geo_obj.data.materials.clear()
geo_obj.data.materials.append(mat)

# Add full set of gameplay roles including SOUND, CAMERA, dynamic SPOT, and linked TRIGGER
for role in ('PICKUP', 'DISGUISE', 'CCTV', 'CONTAINER', 'DEVICE', 'ACCIDENT', 'ELEVATOR', 'SOUND', 'CAMERA'):
    bpy.ops.obm.add_entity(role=role)

# Rotate CCTV to 45 deg and verify sandbox yaw parity
cctv = next(o for o in ctx.scene.objects if o.obm.role == 'CCTV')
cctv.rotation_euler = (0.0, 0.0, math.radians(-45.0))  # local +Y = (sin 45, cos 45) -> sandbox yaw = 45

# Add a tilted dynamic SPOT light and a TRIGGER toggling it
bpy.ops.obm.add_entity(role='LIGHT')
spot = ctx.active_object
spot.data.type = 'SPOT'
spot.obm.light_dynamic = True
spot.rotation_euler = (math.radians(45.0), 0.0, math.radians(30.0))

bpy.ops.obm.add_entity(role='TRIGGER')
trig_light = ctx.active_object
trig_light.obm.trigger_activation = 'interact'
trig_light.obm.trigger_effect = 'toggle_light'
trig_light.obm.linked_target = spot
trig_light.obm.trigger_once = False

bpy.ops.obm.add_entity(role='TRIGGER')
trig_req = ctx.active_object
trig_req.obm.trigger_activation = 'enter'
trig_req.obm.trigger_effect = 'required'
trig_req.obm.trigger_message = 'Collect intel'
trig_req.dimensions = (4, 1, 2)
for angle in (0, 45, 90):
    trig_req.rotation_euler.z = math.radians(angle)
    runtime = builder_custom._build_runtime_project_dict(ctx)
    trigger = next(o for o in runtime['objects'] if o.get('effect') == 'required')
    assert (trigger['length'], trigger['width']) == (400, 100), trigger

bpy.ops.obm.add_entity(role='TRIGGER')
trig_fail = ctx.active_object
trig_fail.obm.trigger_activation = 'exit'
trig_fail.obm.trigger_effect = 'fail'
trig_fail.obm.trigger_message = 'Do not leave early'

# Standalone mods have no campaign scene code. The objective cap still applies.
ctx.scene.obm.scene_code = 'M01'
extra_targets = []
for k in range(4):
    bpy.ops.obm.add_entity(role='TARGET')
    extra_targets.append(ctx.active_object)
errs_cap = [i for i in builder_custom.validate_custom_scene(ctx) if i['severity'] == 'error']
assert any('at most 4 targets' in e['message'].lower() for e in errs_cap), errs_cap
assert any('at most 6 objectives' in e['message'].lower() for e in errs_cap), errs_cap
for t in extra_targets:
    bpy.data.objects.remove(t, do_unlink=True)

issues = builder_custom.validate_custom_scene(ctx)
errs = [i for i in issues if i['severity'] == 'error']
assert not errs, f'Validation errors: {{errs}}'
clothes = next(o for o in ctx.scene.objects if o.obm.role == 'DISGUISE')
clothes.obm.disguise_custom_outfit = 'HitmanTemplate'
assert any(i['object'] == clothes.name and "47's own suit" in i['message'] for i in builder_custom.validate_custom_scene(ctx))
clothes.obm.disguise_custom_outfit = 'Clothbundles!HMAS_ChileanGuard_01'
assert not any("47's own suit" in i['message'] for i in builder_custom.validate_custom_scene(ctx))

# Verify export_level_mod refuses to wipe an existing folder when allow_overwrite=False
try:
    builder_custom.export_level_mod(ctx, Path({str(occupied_dir)!r}), allow_overwrite=False)
    raise AssertionError('Expected ValueError for occupied recipe dir')
except ValueError as exc:
    assert 'already exists' in str(exc)

# Verify runtime project dictionary mappings before build
proj = builder_custom._build_runtime_project_dict(ctx, include_custom_actors=True)
cctv_item = next(o for o in proj['objects'] if o['kind'] == 'SecurityCamera')
assert abs(cctv_item['yaw'] - 45.0) < 0.5, cctv_item
spot_item = next(o for o in proj['objects'] if o['kind'] == 'Light')
assert spot_item['lamp'] == 'spot' and abs(spot_item['pitch'] - 45.0) < 1.0, spot_item
trig_items = [o for o in proj['objects'] if o['kind'] == 'Trigger']
assert any(t['edge'] == 'use' and t['effect'] == 'light_toggle' and t['frequency'] == 'repeat' and t.get('lightId') == spot_item['id'] for t in trig_items), trig_items
assert any(t['edge'] == 'enter' and t['effect'] == 'required' and t['frequency'] == 'once' for t in trig_items), trig_items
assert any(t['edge'] == 'leave' and t['effect'] == 'fail' for t in trig_items), trig_items
assert any(o['kind'] == 'Sound' for o in proj['objects'])
assert any(o['kind'] == 'Camera' for o in proj['objects'])

ctx.scene.obm.level_picture = {str(out_dir.parent / "missing.png")!r}
try:
    builder_custom.export_level_mod(ctx, Path({str(out_dir)!r}))
    raise AssertionError('a missing picture was accepted')
except ValueError as exc:
    assert 'Picture not found' in str(exc)
ctx.scene.obm.level_picture = {str(picture)!r}
res = builder_custom.export_level_mod(ctx, Path({str(out_dir)!r}))
# Verify original JPEG texture node was restored intact after non-destructive PNG swap
assert tex_node.image == jpg_img
print('CUSTOM_OK', res['mod_id'])
"""
            proc = _run_blender(self.blender, code, timeout=180)
            self.assertIn("CUSTOM_OK", proc.stdout)
            self.assertTrue(sentinel.is_file(), "Occupied recipe dir sentinel was deleted!")
            self.assertTrue((out_dir / "mod.json").is_file())
            self.assertTrue((out_dir / "levels/custom_contract/world.glb").is_file())
            self.assertFalse((out_dir / "raw").exists())
            self.assertTrue((out_dir / "levels/custom_contract/mission.lua").is_file())
            self.assertTrue((out_dir / "levels/custom_contract/sounds/editor_hum.wav").is_file())
            level, = json.loads((out_dir / "mod.json").read_text(encoding="utf-8"))["levels"]
            self.assertEqual((out_dir / level["picture"]).read_bytes(), picture.read_bytes())
            lua_txt = (out_dir / "levels/custom_contract/mission.lua").read_text(encoding="utf-8")
            self.assertIn('["nativeInteractions"] = true', lua_txt)
            self.assertIn("obm.world.place_disguise", lua_txt)
            data = (out_dir / "levels/custom_contract/world.glb").read_bytes()
            doc = json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]])
            self.assertFalse(any(n.get("name", "").startswith("Sandbox_Disguise_") for n in doc["nodes"]))
            self.assertIn("editorSounds", lua_txt)
            self.assertIn("editorLights", lua_txt)
            self.assertIn("light_toggle", lua_txt)
            self.assertIn('local editorExitMessage = "WorldExit"', lua_txt)

    def test_ps2_campaign_m01_import_and_phase2_build(self):
        self._require_env()
        with tempfile.TemporaryDirectory(prefix="obm-campaign-test-") as tmp:
            out_dir = Path(tmp) / "m01_mod"
            code = f"""
import json
import math
import zipfile
from pathlib import Path
import bpy
from mathutils import Euler, Quaternion
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default.openblood_blender import builder_campaign
from tools.port import prm_dump
from tools.port.scene import oct as octree, prm

ctx = bpy.context
iso = Path({str(self.iso)!r})
prefs = ctx.preferences.addons['bl_ext.user_default.openblood_blender'].preferences
prefs.repo_root, prefs.iso_path = {str(ROOT)!r}, str(iso)

# 1. Verify cross-mission texture isolation (import M00 first, then M01)
res_m00 = builder_campaign.import_ps2_mission(ctx, 'M00')
assert any(m.name.startswith('PS2_M00_Tex_') for m in bpy.data.materials)

ctx.scene.obm.mission_code = 'M01'
res = builder_campaign.import_ps2_mission(ctx, 'M01')
print('IMPORT_OK', res['summary'])
assert ctx.scene.obm.ps2_imported_mission == 'M01'
assert any(m.name.startswith('PS2_M01_Tex_') for m in bpy.data.materials)

# 2. Verify zero-edit invariance immediately after import
assert not any(builder_campaign._has_phase2_patrol_edit(o) for o in ctx.scene.objects), 'Untouched patrols flagged dirty!'
doors = [o for o in ctx.scene.objects if o.obm.role == 'PS2_DOOR']
assert len(doors) >= 2
for d in doors:
    assert d.obm.door_initial_state == d.obm.ps2_orig_door_state
    assert d.obm.door_lockpick == d.obm.ps2_orig_door_lockpick
    assert d.obm.door_auto_close == d.obm.ps2_orig_door_auto_close
    assert d.obm.door_swing == d.obm.ps2_orig_door_swing

# Verify Hard lockpick roundtrip (2 == Hard, not 3) and unlocking a stock locked door
doors[0].location.x += 0.5
doors[0].obm.door_initial_state = 'IDS_LOCKED'
doors[0].obm.door_lockpick = 2  # Hard
doors[1].obm.ps2_deleted = True
stock_locked = next((d for d in doors[2:] if d.obm.ps2_orig_door_state == 'IDS_LOCKED'), None)
if stock_locked is not None:
    stock_locked.obm.door_initial_state = 'IDS_CLOSED'

# 3. Edit TWO PS2_SHELL meshes (preferring one with >1 material slot) to verify multi-material + OCT lColiId integrity
shells = [o for o in ctx.scene.objects if o.obm.role == 'PS2_SHELL' and o.type == 'MESH' and len(o.data.vertices) > 0]
multi_mat_shell = next((s for s in shells if len(s.data.materials) > 1), shells[0])
other_shells = [s for s in shells if s != multi_mat_shell]
assert len(other_shells) >= 2
multi_mat_shell.data.vertices[0].co.z += 0.25
multi_mat_shell.data.update()
multi_mat_shell.obm.ps2_mesh_dirty = True
other_shells[0].data.vertices[0].co.x += 0.2
other_shells[0].data.update()
other_shells[0].obm.ps2_mesh_dirty = True
other_shells[1].obm.ps2_deleted = True

# 4. Move a stock guard (ps2_is_guard == True) slightly toward its own patrol waypoint (guaranteed walkable!)
patrol_guards = [o for o in ctx.scene.objects if o.obm.role == 'PS2_GUARD' and o.obm.patrol_curve is not None]
assert len(patrol_guards) >= 10
stock_guard = next(o for o in patrol_guards if o.obm.ps2_is_guard)
assert stock_guard.obm.ps2_source == stock_guard.obm.ps2_source.lower()
pts0 = stock_guard.obm.patrol_curve.data.splines[0].points
if len(pts0) >= 2:
    p_target = stock_guard.obm.patrol_curve.matrix_world @ pts0[1].co.xyz
    delta = (p_target - stock_guard.location)
    delta.z = 0.0
    if delta.length > 0.2:
        stock_guard.location += delta.normalized() * 0.15
stock_guard.rotation_euler.z += math.radians(15.0)

g0 = next(o for o in patrol_guards if o != stock_guard)
g0.obm.patrol_curve.data.splines[0].points[0].co.x += 0.5
g0.obm.patrol_mode = 'loop' if g0.obm.ps2_orig_patrol_mode != 'loop' else 'return'
assert builder_campaign._has_phase2_patrol_edit(g0)

# 5. Add an asymmetric, parented, quaternion-rotated mesh with a JPEG texture
parent_empty = bpy.data.objects.new('PropPivot', None)
parent_empty.location = doors[0].location.copy()
ctx.scene.collection.objects.link(parent_empty)

bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 1.0))
box = ctx.active_object
box.name = 'AsymCrate'
box.scale = (4.0, 1.0, 2.0)  # Blender X=4m (length=400), Y=1m (width=100), Z=2m (height=200)
box.rotation_mode = 'QUATERNION'
box.rotation_quaternion = Euler((0.0, 0.0, math.radians(30.0)), 'XYZ').to_quaternion()
box.parent = parent_empty
box.obm.role = 'MESH'
box.obm.collide = True

# Attach JPEG texture to the added prop
jpg_path = Path({str(tmp)!r}) / 'crate.jpg'
ti = bpy.data.images.new('CrateSrc', width=8, height=8, alpha=False)
ti.pixels.foreach_set([0.2, 0.7, 0.4, 1.0] * 64)
ti.filepath_raw = str(jpg_path)
ti.file_format = 'JPEG'
ti.save()
bpy.data.images.remove(ti, do_unlink=True)
cimg = bpy.data.images.load(str(jpg_path))
cimg.pack()
cmat = bpy.data.materials.new('CrateJpgMat')
cmat.use_nodes = True
tn = cmat.node_tree.nodes.new('ShaderNodeTexImage')
tn.image = cimg
cmat.node_tree.links.new(tn.outputs['Color'], cmat.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
box.data.materials.append(cmat)

ctx.view_layer.update()
_, _, _, dims, _, _ = builder_campaign._export_added_mesh_as_embedded_glb(ctx, box)
assert abs(dims['length'] - 400.0) < 5.0, dims
assert abs(dims['width'] - 100.0) < 5.0, dims
assert abs(dims['height'] - 200.0) < 5.0, dims

bpy.ops.obm.add_entity(role='CCTV')

build_res = builder_campaign.build_campaign_mod(ctx, Path({str(out_dir)!r}), iso)
print('CAMPAIGN_OK', build_res['mod_id'])

# 6. Binary verification of built OCT & PRM: every non-zero lColiId must point to a real coli_tree offset + 5!
zip_path = Path({str(out_dir)!r}) / 'raw/SCENES/M01/VINEEDIT.ZIP'
with zipfile.ZipFile(zip_path) as zf:
    oct_name = next(n for n in zf.namelist() if n.upper().endswith('.OCT'))
    prm_name = next(n for n in zf.namelist() if n.upper().endswith('.PRM'))
    parsed_oct = octree.parse(zf.read(oct_name))
    parsed_prm = prm.parse(zf.read(prm_name))

valid_coli_ids = {{off + 5 for off in parsed_oct.coli_tree_offsets()}}
dump = prm.as_dump(parsed_prm)
recs, _ = prm_dump.classify(dump)
bad_coli = [h for h, r in recs.items() if r.get('lColiId', 0) not in (0,) and r['lColiId'] not in valid_coli_ids]
assert not bad_coli, f'Corrupt lColiId handles after Phase 2A rebuild: {{bad_coli[:10]}}'
print('OCT_VERIFIED', len(valid_coli_ids), 'coli trees')
"""
            proc = _run_blender(self.blender, code, timeout=180)
            self.assertIn("CAMPAIGN_OK", proc.stdout)
            self.assertIn("OCT_VERIFIED", proc.stdout)
            self.assertTrue((out_dir / "mod.json").is_file())
            self.assertTrue((out_dir / "raw/SCENES/M01/VINEEDIT.ZIP").is_file())
            self.assertTrue((out_dir / "levels/vineyard_edit/editor-events.lua").is_file())

    def test_external_map_overpass_wizard(self):
        if not self.blender:
            self.skipTest("Blender 4.2+ executable not found")
        with tempfile.TemporaryDirectory(prefix="obm-ext-test-") as tmp:
            out_dir = Path(tmp) / "ext_mod"
            code = f"""
import json
from pathlib import Path
import bpy
import bmesh
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.openblood_blender')
from bl_ext.user_default.openblood_blender import builder_custom, repo_bridge

ctx = bpy.context
repo_bridge.get_prefs(ctx).repo_root = {str(ROOT)!r}
for obj in list(bpy.data.objects):
    bpy.data.objects.remove(obj, do_unlink=True)

# Create a parented Sketchfab-style hierarchy named Object_0 with ground + disconnected elevated overpass (>2.5m gap)
root = bpy.data.objects.new('Sketchfab_model', None)
ctx.collection.objects.link(root)

bm = bmesh.new()
# Ground slab 20m x 20m at Z=0
bmesh.ops.create_cube(bm, size=1.0)
for v in bm.verts:
    v.co.x *= 20.0
    v.co.y *= 20.0
    v.co.z = v.co.z * 0.4 - 0.2
# Disconnected overpass catwalk 12m x 4m at Z=3.2m (top surface Z=3.35m)
ret = bmesh.ops.create_cube(bm, size=1.0)
for v in ret['verts']:
    v.co.x *= 12.0
    v.co.y *= 4.0
    v.co.z = v.co.z * 0.3 + 3.2
mesh = bpy.data.meshes.new('Object_0_Mesh')
bm.to_mesh(mesh)
bm.free()
obj = bpy.data.objects.new('Object_0', mesh)
obj.parent = root
ctx.collection.objects.link(obj)

ctx.scene.obm.level_title = 'Overpass Port'
ctx.scene.obm.scene_code = 'OVP1'
ctx.scene.obm.external_scale_factor = 1.0
res = bpy.ops.obm.prepare_external_map()
assert res == {{'FINISHED'}}
assert abs(ctx.scene.obm.external_scale_factor - 1.0) < 1e-5
assert json.loads(ctx.scene.obm.budget_cache_json)['mesh_count'] >= 1
assert 'nav_Auto' in bpy.data.objects
nav_mesh = bpy.data.objects['nav_Auto'].data
assert len(nav_mesh.polygons) > 20

# Verify BOTH ground (Z ~ 0.0-0.5) AND upper catwalk (Z > 2.5) layers survived in nav_Auto!
zs = [v.co.z for v in nav_mesh.vertices]
assert any(z < 0.8 for z in zs), f'Ground layer missing from nav_Auto: min={{min(zs)}} max={{max(zs)}}'
assert any(z > 2.5 for z in zs), f'Upper catwalk layer culled from nav_Auto: min={{min(zs)}} max={{max(zs)}}'

build_res = builder_custom.export_level_mod(ctx, Path({str(out_dir)!r}))
print('EXT_OK', build_res['mod_id'], build_res['level_id'])
"""
            proc = _run_blender(self.blender, code, timeout=180)
            self.assertIn("EXT_OK", proc.stdout)
            self.assertTrue((out_dir / "mod.json").is_file())
            self.assertTrue(list(out_dir.glob("levels/*/world.glb")))


if __name__ == "__main__":
    unittest.main()
