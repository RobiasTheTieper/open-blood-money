"""Runs inside Blender for tools/port/level.py export and animations. Not meant to be called directly."""
import json
import math
from pathlib import Path
import runpy
import sys

import bpy


def camera_views(scene):
    from openblood_blender import coords
    views = []
    for obj in sorted((o for o in scene.objects if o.type == "CAMERA"), key=lambda o: o.name):
        matrix = obj.matrix_world
        eye = matrix.translation
        aim = eye - matrix.to_3x3().col[2].normalized() * 5
        views.append(dict(name=obj.name, at=list(coords.blender_to_glacier(eye)),
                          to=list(coords.blender_to_glacier(aim)), fov=round(math.degrees(obj.data.angle), 2)))
    return views


def main():
    plan = json.loads(Path(sys.argv[sys.argv.index("--") + 1]).read_text(encoding="utf-8"))
    root, source, target = Path(plan["root"]), Path(plan["source"]), Path(plan["target"])
    # Use this checkout's add-on, not whichever copy is installed in Blender.
    sys.path[:0] = [str(root / "tools/port/blender_addon"), str(root)]
    is_blend = source.suffix.lower() == ".blend"
    if is_blend:
        # Open first: loading a file resets the registered scene properties.
        bpy.ops.wm.open_mainfile(filepath=str(source), load_ui=False)
    import addon_utils
    if not addon_utils.enable("openblood_blender", default_set=True):
        raise RuntimeError("the level editor add-on did not start")
    from openblood_blender import repo_bridge
    prefs = repo_bridge.get_prefs()
    prefs.game_exe = plan["game"] or prefs.game_exe
    if plan["data"]:
        folder = Path(plan["data"]).is_dir()
        prefs.pc_install, prefs.iso_path = (plan["data"], "") if folder else ("", plan["data"])
    if not is_blend:
        sys.path.insert(0, str(source.parent))
        sys.argv = [str(source), *plan["args"]]
        runpy.run_path(str(source), run_name="__main__")
    if plan["save"]:
        bpy.ops.wm.save_as_mainfile(filepath=plan["save"], copy=True)
    if plan["animations"]:
        from openblood_blender import animation
        written = animation.write_animations(bpy.context, target)
        if not written:
            raise ValueError("no animation in it is part of a mod: set action.obm.export")
        for path in written:
            print("export:", path)
        return
    from openblood_blender import builder_custom
    result = builder_custom.export_level_mod(bpy.context, target, allow_overwrite=True)
    views = camera_views(bpy.context.scene)
    saved = target.with_name(target.name + ".views.json")
    if views:
        saved.write_text(json.dumps(views, indent=1) + "\n", encoding="utf-8")
    elif saved.exists():
        saved.unlink()
    budget = json.loads(bpy.context.scene.obm.budget_cache_json or "{}")
    print("export:", json.dumps(dict(mod=result["mod_id"], views=len(views), **budget)))


main()
