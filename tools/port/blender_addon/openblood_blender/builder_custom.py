"""Build and playtest custom levels & ported external maps directly from Blender."""

from __future__ import annotations

import array
from contextlib import contextmanager
import hashlib
import json
import math
import os
import re
import shutil
import time
import struct
import zipfile
from pathlib import Path

import bpy
from mathutils import Vector

from . import animation, coords, external_wizard, ops_create, repo_bridge, surface_types

_TRIGGER_EDGE_MAP = {
    "interact": "use",
    "use": "use",
    "enter": "enter",
    "exit": "leave",
    "leave": "leave",
}

_TRIGGER_EFFECT_MAP = {
    "message": "info",
    "info": "info",
    "warning": "warning",
    "optional": "optional",
    "required": "required",
    "fail": "fail",
    "unlock_door": "unlock",
    "unlock": "unlock",
    "toggle_light": "light_toggle",
    "light_toggle": "light_toggle",
}


# Colours at the zenith, at the horizon and below it, as seen on the screen.
_SKIES = {
    "day": ((.32, .47, .68), (.72, .79, .85), (.4, .43, .45)),
    "sunset": ((.27, .3, .47), (.93, .63, .42), (.38, .29, .26)),
    "night": ((.02, .03, .07), (.09, .11, .17), (.03, .04, .06)),
    "overcast": ((.52, .56, .6), (.72, .75, .77), (.4, .42, .43)),
}


def sky_colours(settings):
    """Zenith, horizon and below the horizon, as they appear on the screen."""
    if settings.sky_custom:
        return settings.sky_zenith, settings.sky_horizon, settings.sky_ground
    return _SKIES[settings.time_of_day]


def _sanitize_ident(name: str, fallback: str = "Obj") -> str:
    clean = re.sub(r"[^A-Za-z0-9_]+", "_", name).strip("_")
    return clean or fallback


def _stable_id(name: str) -> str:
    """Deterministic 32-char lower-case hex ID matching tools.port.editor.project.valid_id."""
    return hashlib.md5(f"obm:{name}".encode("utf-8")).hexdigest()


def _world_aabb_glacier(obj) -> tuple[tuple[float, float, float], tuple[float, float, float]]:
    """Return (lo_glacier, hi_glacier) cm bounds of an object's 8 world-transformed bound_box corners."""
    pts = [coords.blender_to_glacier(obj.matrix_world @ Vector(c)) for c in obj.bound_box]
    lo = (min(p[0] for p in pts), min(p[1] for p in pts), min(p[2] for p in pts))
    hi = (max(p[0] for p in pts), max(p[1] for p in pts), max(p[2] for p in pts))
    return lo, hi


def _is_png_image(img) -> bool:
    """Return True if Blender image already holds PNG data for lossless glTF export."""
    if img.packed_file is not None:
        return bytes(img.packed_file.data[:8]) == b"\x89PNG\r\n\x1a\n"
    return img.file_format == "PNG"


@contextmanager
def temporary_png_textures(objects):
    """Temporarily swap non-PNG ShaderNodeTexImage references to packed PNG copies for glTF export.

    Never mutates user images in the .blend file; cleans up temporary datablocks on exit.
    """
    node_swaps = []
    temp_imgs = []
    converted: dict[str, object] = {}
    try:
        for obj in objects:
            if obj.type != "MESH" or obj.data is None:
                continue
            for mat in obj.data.materials:
                if mat is None or not mat.use_nodes or not mat.node_tree:
                    continue
                for node in mat.node_tree.nodes:
                    if node.type != "TEX_IMAGE" or node.image is None:
                        continue
                    img = node.image
                    if _is_png_image(img) or img.size[0] <= 0 or img.size[1] <= 0:
                        continue
                    if img.name not in converted:
                        w, h = int(img.size[0]), int(img.size[1])
                        buf = array.array("f", [0.0]) * (w * h * 4)
                        img.pixels.foreach_get(buf)
                        tmp_img = bpy.data.images.new(f"__obm_png_{img.name}"[:60], width=w, height=h, alpha=True)
                        tmp_img.pixels.foreach_set(buf)
                        tmp_img.pack()
                        converted[img.name] = tmp_img
                        temp_imgs.append(tmp_img)
                    node_swaps.append((node, img))
                    node.image = converted[img.name]
        yield
    finally:
        for node, orig_img in node_swaps:
            try:
                node.image = orig_img
            except ReferenceError:
                pass
        for tmp_img in temp_imgs:
            try:
                bpy.data.images.remove(tmp_img, do_unlink=True)
            except Exception:
                pass


def _rename(source: Path, target: Path):
    """Rename a folder. On Windows a virus scanner or a file watcher can hold one of its files for a moment."""
    for wait in (.2, .5, 1, 2, 4, None):
        try:
            return source.rename(target)
        except PermissionError:
            if wait is None:
                raise
            time.sleep(wait)


def _swap_dir_atomically(staging: Path, target: Path):
    """Replace target directory with staging directory safely, preserving target if staging fails."""
    backup = None
    if target.exists():
        backup = target.parent / f".{target.name}.old-{os.getpid()}"
        if backup.exists():
            shutil.rmtree(backup)
        _rename(target, backup)
    try:
        _rename(staging, target)
    except Exception:
        if backup is not None and backup.exists() and not target.exists():
            _rename(backup, target)
        raise
    else:
        if backup is not None and backup.exists():
            shutil.rmtree(backup, ignore_errors=True)


def extract_patrol_points(actor_obj, *, keep_start=False) -> list[tuple[float, float, float]]:
    """Return Glacier-space patrol points from the actor's linked Blender Curve."""
    curve = actor_obj.obm.patrol_curve
    if curve is None or curve.type != "CURVE" or not curve.data.splines:
        return []
    spline = curve.data.splines[0]
    mw = curve.matrix_world
    pts = []
    if spline.type == "BEZIER":
        raw = [mw @ p.co for p in spline.bezier_points]
    else:
        raw = [mw @ Vector((p.co.x, p.co.y, p.co.z)) for p in spline.points]
    for p in raw:
        # Remove small visual lift (8 cm) used for curve visibility
        pts.append(coords.blender_to_glacier((p.x, p.y, p.z - 0.08)))
    # Drop first point if it coincides with actor's own spawn position
    if pts and not keep_start:
        ax, ay, az = coords.blender_to_glacier(actor_obj.matrix_world.translation)
        dx, dz = pts[0][0] - ax, pts[0][2] - az
        if math.hypot(dx, dz) < 40.0 and len(pts) > 1:
            pts = pts[1:]
    return pts


def curve_script(obj):
    from tools.port.editor import mission_logic
    if not obj.obm.patrol_curve:
        return ""
    actions = json.loads(obj.obm.patrol_stop_actions_json or "{}")
    return mission_logic.patrol_script(extract_patrol_points(obj, keep_start=True), obj.obm.patrol_mode,
                                       obj.obm.patrol_pace == "run", actions)


def actor_scripts(actors, names):
    from . import routines
    rows = []
    for obj in actors:
        text = obj.obm.actor_lua
        if text:
            script = text.as_string()
        elif obj.obm_routine:
            script = routines.compile_graph(obj, names)
        else:
            script = curve_script(obj)
        rows.append(dict(name=names[obj.name], role=obj.obm.actor_role, script=script.strip()))
    return rows


def _room_stem(obj) -> str:
    clean = _sanitize_ident(obj.name)
    return clean[5:] if clean.lower().startswith("room_") else clean


def _strip_room_prefix(name: str) -> str:
    clean = _sanitize_ident(name)
    return clean[5:] if clean.lower().startswith("room_") else clean


def room_name(obj) -> str:
    """The room a volume belongs to in the game. Several volumes can share one."""
    return _strip_room_prefix(obj.obm.room_part_of) if obj.obm.room_part_of else _room_stem(obj)


def _unique_actor_names(actor_objs) -> dict[str, str]:
    """Deterministic unique sanitized actor key per Blender actor object name."""
    used: set[str] = set()
    out: dict[str, str] = {}
    for idx, aobj in enumerate(actor_objs, 1):
        base = _sanitize_ident(aobj.name, f"Actor_{idx}")
        if not base[0].isalpha():
            base = f"A_{base}"
        cand = base[:40]
        suffix = 2
        while cand.casefold() in used:
            cand = f"{base[:36]}_{suffix}"
            suffix += 1
        used.add(cand.casefold())
        out[aobj.name] = cand
    return out


def exit_names(scene) -> dict[str, str]:
    """What the level calls each exit marker: Exit when there is one, else Exit_ and its name in Blender."""
    exits = [o for o in scene.objects if o.visible_get() and o.obm.role == "EXIT"]
    if len(exits) == 1:
        return {exits[0].name: "Exit"}
    return {name: f"Exit_{clean}" for name, clean in _unique_actor_names(exits).items()}


def validate_custom_scene(context) -> list[dict]:
    """Validate Blender scene against Glacier and Open Blood Money hard limits."""
    context.view_layer.update()
    scene = context.scene
    issues: list[dict] = []

    visible = [o for o in scene.objects if o.visible_get()]
    starts = [o for o in visible if o.obm.role == "START"]
    exits = [o for o in visible if o.obm.role == "EXIT"]
    targets = [o for o in visible if o.obm.role == "TARGET"]
    rooms = [o for o in visible if o.obm.role == "ROOM"]
    portals = [o for o in visible if o.obm.role == "PORTAL"]
    navs = [o for o in visible if o.obm.role == "NAV"]
    dyn_lights = [o for o in visible if o.obm.role == "LIGHT" and o.obm.light_dynamic]
    triggers_objs = [o for o in visible if o.obm.role == "TRIGGER"]
    sounds = [o for o in visible if o.obm.role == "SOUND"]
    cameras = [o for o in visible if o.obm.role == "CAMERA"]
    from . import workflow
    try:
        graph = workflow.event_chains(scene)
    except ValueError as exc:
        issues.append(dict(object="", severity="error", message=str(exc)))
        graph = []
    uses = [event["object"] for event in graph if event["event"]=="use"]
    if len(uses) != len(set(uses)):
        issues.append(dict(object="", severity="error", message="Connect one Use event per interactable"))

    if not starts:
        issues.append({"severity": "error", "object": "", "message": "Missing Player Start (47). Place a START marker."})
    elif len(starts) > 1:
        issues.append({"severity": "warning", "object": starts[1].name, "message": f"Multiple START markers ({len(starts)}); using {starts[0].name}."})
    if not exits:
        issues.append({"severity": "error", "object": "", "message": "Missing Mission Exit. Place an EXIT marker."})
    if not targets:
        issues.append({"severity": "error", "object": "", "message": "At least 1 TARGET is required for a custom contract."})
    if len(targets) > 4:
        issues.append({"severity": "error", "object": targets[4].name, "message": f"Custom briefing supports at most 4 targets (found {len(targets)})."})
    for obj in visible:
        if obj.obm.role == "DISGUISE" and obj.obm.disguise_custom_outfit.strip() in ("", "HitmanTemplate"):
            issues.append({"severity": "warning", "object": obj.name, "message": "These clothes are 47's own suit, so he can only put them on after changing out of it. Use Choose Outfit to pick another."})
    if not rooms:
        issues.append({"severity": "error", "object": "", "message": "At least 1 ROOM volume is required (or run Prepare External Map)."})
    if not navs:
        issues.append({"severity": "error", "object": "", "message": "No NAV (Pathfinder4) mesh found. Run Auto-Generate Walkable Navmesh."})
    if len(dyn_lights) > 16:
        issues.append({"severity": "error", "object": dyn_lights[16].name, "message": f"At most 16 dynamic Lua lights allowed (found {len(dyn_lights)})."})
    if len(triggers_objs) > 32:
        issues.append({"severity": "error", "object": triggers_objs[32].name, "message": f"At most 32 custom prompts/triggers allowed (found {len(triggers_objs)})."})

    # Unique room stems & valid portal endpoints
    room_stems: set[str] = set()
    for r in rooms:
        stem = _room_stem(r)
        if stem in room_stems:
            issues.append({"severity": "error", "object": r.name, "message": f"Duplicate sanitized room name 'room_{stem}'. Rename {r.name}."})
        room_stems.add(stem)
    room_stems.update(room_name(r) for r in rooms)

    for p in portals:
        ra = _strip_room_prefix(p.obm.portal_room_a) if p.obm.portal_room_a else ""
        rb = _strip_room_prefix(p.obm.portal_room_b) if p.obm.portal_room_b else ""
        if ra and rb:
            if ra not in room_stems or rb not in room_stems:
                issues.append({
                    "severity": "error",
                    "object": p.name,
                    "message": f"Portal {p.name} references unknown room(s) '{ra}', '{rb}' (available: {sorted(room_stems)}).",
                })

    # Check total objectives (targets + exit + objective triggers <= 6)
    extra_objs = [t for t in triggers_objs if t.obm.trigger_effect in ("optional", "required")]
    total_objs = len(targets) + (1 if exits else 0) + len(extra_objs)
    if total_objs > 6:
        issues.append({"severity": "error", "object": "", "message": f"Glacier supports at most 6 objectives total (found {total_objs})."})

    for o in visible:
        if o.obm.role == "SWITCH":
            t, action = o.obm.linked_target, o.obm.switch_action
            if action == "script":
                valid = _stable_id(o.name) in uses or (o.obm.use_script and o.obm.use_script.as_string().strip())
            else:
                valid = t and t in visible and (t.obm.role == "DOOR" or (action == "toggle" and (
                    t.obm.role == "ELEVATOR" or t.obm.role == "LIGHT" and t.obm.light_dynamic)))
            if not valid:
                issues.append(dict(object=o.name, severity="error", message=f"{o.name} needs a compatible target or Lua script."))
        elif o.obm.role == "DOOR" and (o.type != "MESH" or o.get("obm_asset") or
                                      (o.obm.panel_motion == "SLIDE" and abs(o.obm.panel_slide) < .01)):
            issues.append(dict(object=o.name, severity="error", message=f"{o.name} needs a custom mesh and nonzero travel."))
        elif o.obm.role == "DOOR" and not (.001 <= o.dimensions.x <= 100 and .001 <= o.dimensions.z <= 100):
            issues.append(dict(object=o.name, severity="error", message=f"{o.name} needs a positive width and height up to 100 m."))
        elif o.obm.role == "DOOR" and o.obm.panel_motion == "DOUBLE":
            for face in o.data.polygons:
                xs = [o.data.vertices[i].co.x for i in face.vertices]
                if min(xs) < -.0001 and max(xs) > .0001:
                    issues.append(dict(object=o.name, severity="error",
                                       message=f"{o.name} needs separate left and right leaves meeting at local X = 0."))
                    break

    # Validate trigger links
    for t in triggers_objs:
        eff = _TRIGGER_EFFECT_MAP.get(t.obm.trigger_effect, "info")
        linked = t.obm.linked_target
        if eff == "light_toggle":
            if linked is None or linked.obm.role != "LIGHT" or not linked.obm.light_dynamic or not linked.visible_get():
                issues.append({"severity": "error", "object": t.name, "message": f"Trigger {t.name} (Toggle Light) must link to a visible Dynamic Light."})
        elif eff == "unlock":
            if linked is None or linked.obm.role not in {"DOOR", "PS2_DOOR"} or not linked.visible_get():
                issues.append({"severity": "error", "object": t.name, "message": f"Trigger {t.name} (Unlock Door) requires a linked door object."})

    # Validate sound WAV paths & autoplay cameras
    for s in sounds:
        if s.obm.sound_preset == "wav":
            wav = repo_bridge._resolve_blender_path(s.obm.sound_wav)
            if wav is None or not wav.is_file():
                issues.append({"severity": "error", "object": s.name, "message": f"Sound {s.name} is set to Custom WAV but file was not found."})

    autoplay_cams = [c for c in cameras if c.obm.camera_autoplay]
    if len(autoplay_cams) > 1:
        issues.append({"severity": "error", "object": autoplay_cams[1].name, "message": "Only one CAMERA can have 'Play at Mission Start' enabled."})

    # Check texture budget
    budget = external_wizard.update_budget_cache(context)
    if not budget["texture_budget_ok"]:
        issues.append({"severity": "error", "object": "", "message": f"Too many unique textures ({budget['images']}; Glacier limit is <2048)."})

    # Only the highest-priority routine runs.
    from . import routines, smart_objects
    names = _unique_actor_names([o for o in visible if o.obm.role in routines.ACTORS])
    for obj in visible:
        if obj.obm.role == "STATION" and obj.obm.station_preset != "point":
            try:
                smart_objects.spec(obj)
            except ValueError as exc:
                issues.append(dict(object=obj.name, severity="error", message=str(exc)))
        if obj.obm.role not in ("GUARD", "WORKER", "TARGET"):
            continue
        if obj.obm.actor_lua:
            continue
        if obj.obm_routine:
            try:
                routines.compile_graph(obj, names)
            except ValueError as exc:
                issues.append(dict(object=obj.name, severity="error", message=str(exc)))
        elif obj.obm.patrol_curve:
            pts = extract_patrol_points(obj, keep_start=True)
            if not 2 <= len(pts) <= 64:
                issues.append({"severity": "error", "object": obj.name, "message": f"{obj.name} needs 2 to 64 patrol points."})

    if navs:
        from . import navigation
        issues.extend(navigation.analyze(scene))
    scene.obm.diagnostics_json = json.dumps(issues)
    return issues


def _find_enclosing_room_name(point_g: tuple[float, float, float], room_boxes: list[tuple[str, tuple, tuple]]) -> str:
    """Return the smallest room stem enclosing Glacier point (x, y, z), or ''."""
    best_vol = None
    best_name = ""
    px, py, pz = point_g
    for rname, lo, hi in room_boxes:
        if lo[0] <= px <= hi[0] and lo[1] <= py <= hi[1] and lo[2] <= pz <= hi[2]:
            vol = max(1.0, (hi[0] - lo[0]) * (hi[1] - lo[1]) * (hi[2] - lo[2]))
            if best_vol is None or vol < best_vol:
                best_vol = vol
                best_name = rname
    return best_name


def atmosphere(scene):
    def fog(settings):
        return dict(distance=max(2,settings.fog_end*100),
                    color=sum(round(channel*255) << shift for channel,shift in zip(settings.fog_color,(16,8,0))))

    settings = scene.obm
    result = dict(weather=settings.weather, weatherIntensity=settings.weather_intensity,
                  timeOfDay=settings.time_of_day, shaderPreset=settings.shader_preset)
    if settings.haze:
        result["haze"] = settings.haze
    if settings.fog_end:
        result["fog"] = fog(settings)
    volumes = []
    for obj in scene.objects:
        if obj.obm.role != "ROOM" or not obj.obm.room_environment or not obj.visible_get():
            continue
        lo, hi = _world_aabb_glacier(obj)
        volumes.append(dict(lo=list(lo), hi=list(hi), tint=list(obj.obm.room_tint),
                            fog=fog(obj.obm) if obj.obm.fog_end else False,
                            haze=obj.obm.room_haze, sheltered=obj.obm.room_sheltered))
    if volumes:
        result["volumes"] = sorted(volumes, key=lambda v: math.prod(b-a for a,b in zip(v["lo"], v["hi"])))
    return result


def _build_runtime_project_dict(context, include_custom_actors: bool = True) -> dict:
    """Convert Blender scene stealth sandbox, pickups, triggers, lights, sounds, cameras, and rules into the editor runtime schema."""
    from tools.port.editor import sound as sound_mod

    context.view_layer.update()
    scene = context.scene
    obm_s = scene.obm
    objects = []
    audio_sources: dict[str, str] = {}

    visible = [o for o in scene.objects if o.visible_get()]
    custom_actor_objs = [o for o in visible if o.obm.role in ("GUARD", "WORKER", "TARGET")]
    actor_key_map = _unique_actor_names(custom_actor_objs)

    def base_item(obj, kind: str) -> dict:
        gx, gy, gz = coords.blender_to_glacier(obj.matrix_world.translation)
        yaw = coords.marker_yaw_from_object(obj)
        return {
            "id": _stable_id(obj.name),
            "name": obj.name[:64],
            "kind": kind,
            "x": round(gx, 2),
            "y": round(gy, 2),
            "z": round(gz, 2),
            "yaw": yaw,
            **({"ownModel": True} if obj.obm.own_model else {}),
        }

    for obj in visible:
        role = obj.obm.role
        if role == "ROOM":
            lo, hi = _world_aabb_glacier(obj)
            it = base_item(obj, "Room")
            it.update(
                x=round((lo[0] + hi[0]) * 0.5, 2),
                y=round(lo[1], 2),
                z=round((lo[2] + hi[2]) * 0.5, 2),
                length=max(200.0, min(50000.0, round(hi[0] - lo[0], 1))),
                width=max(200.0, min(50000.0, round(hi[2] - lo[2], 1))),
                height=max(210.0, min(50000.0, round(hi[1] - lo[1], 1))),
                yaw=0.0,
                material="Limestone",
                zone=obj.obm.room_zone,
                outdoor=bool(obj.obm.room_outdoor),
            )
            if obj.obm.custom_access:
                it["allowedOutfits"] = json.loads(obj.obm.allowed_outfits)
            objects.append(it)
        elif include_custom_actors and role in ("GUARD", "WORKER", "TARGET"):
            kind = {"GUARD": "Guard", "WORKER": "Worker", "TARGET": "Target"}[role]
            it = base_item(obj, kind)
            it["actorKey"] = actor_key_map[obj.name]
            objects.append(it)
        elif role == "PICKUP":
            it = base_item(obj, "Pickup")
            it["pickup"] = obj.obm.pickup_custom_template.strip() or obj.obm.pickup_template or "Item_Coin_01"
            objects.append(it)
        elif role == "DISGUISE":
            it = base_item(obj, "Disguise")
            outfit = obj.obm.disguise_custom_outfit.strip() or obj.obm.disguise_outfit or "Clothbundles!HMAS_ChileanGuard_01"
            it.update(outfit=outfit, prompt=(obj.obm.disguise_prompt or "Change Disguise")[:90])
            objects.append(it)
        elif role == "CCTV":
            it = base_item(obj, "SecurityCamera")
            it.update(
                yaw=coords.sandbox_yaw_from_object(obj),
                range=max(150.0, min(4000.0, round(obj.obm.cctv_range * 100.0, 1))),
                fov=max(15.0, min(120.0, round(obj.obm.cctv_fov, 1))),
                sweepAngle=max(0.0, min(120.0, round(obj.obm.cctv_sweep, 1))),
                sweepSpeed=max(0.0, min(90.0, round(obj.obm.cctv_speed, 1))),
                alertAction=obj.obm.cctv_alert,
            )
            if obj.obm.linked_target is not None:
                it["recorderId"] = _stable_id(obj.obm.linked_target.name)
            objects.append(it)
        elif role == "DOOR":
            it = base_item(obj, "Panel")
            travel = obj.obm.panel_slide
            if obj.obm.panel_motion != "SLIDE":
                it["hinge"] = obj.obm.panel_motion
                it["side"] = {"AWAY": 0, "PLUS": 1, "MINUS": -1}[obj.obm.panel_swing]
                travel = 1.0  # Direction of the panel's local X axis.
            delta = obj.matrix_world.to_quaternion() @ Vector((travel, 0, 0))
            it.update(delta=list(coords.blender_to_glacier(delta)), locked=obj.obm.panel_locked,
                      width=round(obj.dimensions.x * 100, 2), height=round(obj.dimensions.z * 100, 2),
                      opened=obj.obm.panel_open, delay=obj.obm.panel_delay)
            objects.append(it)
        elif role == "SWITCH":
            it = base_item(obj, "Switch")
            target = obj.obm.linked_target
            it.update(prompt=obj.obm.switch_label or obj.name, action=obj.obm.switch_action,
                      once=obj.obm.switch_once, target=_stable_id(target.name) if target else "",
                      role=target.obm.role if target else "")
            objects.append(it)
        elif role == "CONTAINER":
            it = base_item(obj, "Container")
            it.update(style=obj.obm.container_style, allowPlayerHide=obj.obm.container_hide and obj.obm.container_style == "Closet",
                      capacity=max(1, min(4, int(obj.obm.container_capacity))))
            objects.append(it)
        elif role == "CLIMBABLE":
            it = base_item(obj, "Climbable")
            it.update(
                yaw=coords.sandbox_yaw_from_object(obj),
                climbType=obj.obm.climb_type,
                height=max(100.0, min(2000.0, round(obj.obm.climb_height * 100.0, 1))),
            )
            objects.append(it)
        elif role == "DEVICE":
            it = base_item(obj, "Device")
            it.update(deviceType=obj.obm.device_type)
            if obj.obm.linked_target is not None:
                linked = obj.obm.linked_target
                if linked.obm.role == "LIGHT":
                    it["targetLightId"] = _stable_id(linked.name)
                elif linked.obm.role == "PS2_DOOR" and linked.obm.ps2_source:
                    it["targetDoorSource"] = linked.obm.ps2_source
                else:
                    it["targetDoorId"] = _stable_id(linked.name)
            objects.append(it)
        elif role == "ACCIDENT":
            it = base_item(obj, "Accident")
            it.update(accidentType=obj.obm.accident_type, radius=max(60.0, min(1200.0, round(obj.obm.accident_radius * 100.0, 1))))
            if obj.obm.linked_target is not None:
                linked = obj.obm.linked_target
                if linked.obm.role in ("GUARD", "WORKER", "TARGET"):
                    it["linkedTargetId"] = _stable_id(linked.name)
                else:
                    it["triggerDeviceId"] = _stable_id(linked.name)
            objects.append(it)
        elif role == "ELEVATOR":
            it = base_item(obj, "Elevator")
            n_floors = max(2, min(12, int(obj.obm.elevator_floors)))
            fh = max(100.0, round(obj.obm.elevator_floor_height * 100.0, 1))
            cab = [o for o in obj.children_recursive if o.type == "MESH" and o.visible_get() and external_wizard.lift_of(o) == obj]
            if cab:
                bounds = [_world_aabb_glacier(o) for o in cab]
                for key, axis in (("width", 0), ("depth", 2)):
                    size = max(hi[axis] for _, hi in bounds) - min(lo[axis] for lo, _ in bounds)
                    it[key] = round(min(max(size, 100.0), 500.0), 1)
            base_y = it["y"]
            it.update(
                floors=[round(base_y + i * fh, 1) for i in range(n_floors)],
                hasRoofHatch=bool(obj.obm.elevator_roof_hatch), speed=obj.obm.lift_speed*100, movingCab=True,
                customCab=bool(cab),
            )
            objects.append(it)
        elif role == "TRIGGER":
            lo, hi = _world_aabb_glacier(obj)
            it = base_item(obj, "Trigger")
            # Lua tests in the yaw-aligned frame. Measure the transformed corners
            # in that frame too, including parent scale and off-centre origins.
            angle = math.radians(it["yaw"])
            c, s = math.cos(angle), math.sin(angle)
            corners = [coords.blender_to_glacier(obj.matrix_world @ Vector(v)) for v in obj.bound_box]
            along = [x*c + z*s for x, _, z in corners]
            across = [z*c - x*s for x, _, z in corners]
            edge = _TRIGGER_EDGE_MAP.get(obj.obm.trigger_activation, "enter")
            effect = _TRIGGER_EFFECT_MAP.get(obj.obm.trigger_effect, "info")
            freq = "once" if (obj.obm.trigger_once or effect in ("optional", "required", "fail")) else "repeat"
            it.update(
                x=round((lo[0] + hi[0]) * 0.5, 2),
                y=round(lo[1], 2),
                z=round((lo[2] + hi[2]) * 0.5, 2),
                length=max(80.0, min(5000.0, round(max(along) - min(along), 1))),
                width=max(80.0, min(5000.0, round(max(across) - min(across), 1))),
                height=max(120.0, min(5000.0, round(hi[1] - lo[1], 1))),
                edge=edge,
                effect=effect,
                message=(obj.obm.trigger_message or obj.name)[:180],
                frequency=freq,
            )
            if edge == "use":
                it["prompt"] = (obj.obm.trigger_prompt or obj.name)[:90]
                it["key"] = "E"
            linked = obj.obm.linked_target
            if linked is not None:
                if effect == "light_toggle" and linked.obm.role == "LIGHT":
                    it["lightId"] = _stable_id(linked.name)
                elif effect == "unlock":
                    if linked.obm.role == "PS2_DOOR" and linked.obm.ps2_source:
                        it["doorSource"] = linked.obm.ps2_source
                    else:
                        it["doorId"] = _stable_id(linked.name)
            objects.append(it)
        elif role == "LIGHT" and obj.obm.light_dynamic and obj.type == "LIGHT":
            it = base_item(obj, "Light")
            c = obj.data.color
            cone_deg = 45.0
            yaw_l = 0.0
            pitch_l = 0.0
            if obj.data.type == "SPOT":
                cone_deg = max(5.0, min(85.0, round(math.degrees(obj.data.spot_size) * 0.5, 1)))
                yaw_l, pitch_l = coords.spot_yaw_pitch_from_object(obj)
            it.update(
                lighting="dynamic",
                lamp="spot" if obj.data.type == "SPOT" else "point",
                enabled=bool(obj.obm.light_on_start),
                color=[max(0.0, min(1.0, round(float(c[0]), 3))),
                       max(0.0, min(1.0, round(float(c[1]), 3))),
                       max(0.0, min(1.0, round(float(c[2]), 3)))],
                brightness=max(0.0, min(25.0, round(float(obj.data.energy) / 100.0, 2))),
                range=max(40.0, min(50000.0, round(obj.obm.light_range * 100.0, 1))),
                yaw=yaw_l,
                pitch=pitch_l,
                cone=cone_deg,
            )
            objects.append(it)
        elif role == "SOUND":
            it = base_item(obj, "Sound")
            clip_key = obj.obm.sound_preset if obj.obm.sound_preset in ("hum", "alarm") else "hum"
            clip_label = sound_mod.PRESETS.get(clip_key, "Sound")
            if obj.obm.sound_preset == "wav":
                wav_path = repo_bridge._resolve_blender_path(obj.obm.sound_wav)
                if wav_path is not None and wav_path.is_file():
                    clip_key, b64_wav, _ = sound_mod.import_clip(wav_path)
                    audio_sources[clip_key] = b64_wav
                    clip_label = wav_path.stem[:80]
            it.update(
                clip=clip_key,
                clipName=clip_label,
                spread="room" if obj.obm.sound_ambient else "point",
                volume=max(0.0, min(2.0, round(float(obj.obm.sound_volume), 3))),
                range=max(20.0, min(50000.0, round(obj.obm.sound_range * 100.0, 1))),
                fade=0.5,
                loop=bool(obj.obm.sound_loop),
                enabled=True,
            )
            objects.append(it)
        elif role == "CAMERA":
            it = base_item(obj, "Camera")
            cyaw, cpitch = coords.spot_yaw_pitch_from_object(obj)
            fov_deg = 55.0
            if obj.type == "CAMERA" and obj.data is not None:
                fov_deg = max(15.0, min(125.0, round(math.degrees(obj.data.angle), 1)))
            it.update(
                yaw=cyaw,
                autoplay=bool(obj.obm.camera_autoplay),
                hideHud=bool(obj.obm.camera_hide_hud),
                skippable=bool(obj.obm.camera_skippable),
                keys=[{
                    "x": 0.0,
                    "y": 0.0,
                    "z": 0.0,
                    "pan": 0.0,
                    "tilt": max(-89.9, min(89.9, round(-cpitch, 2))),
                    "fov": fov_deg,
                    "seconds": max(0.5, min(120.0, round(float(obj.obm.camera_duration), 2))),
                    "blend": "smooth",
                }],
            )
            linked = obj.obm.linked_target
            if linked is not None:
                if linked.obm.role == "START":
                    it["track"] = "player"
                elif linked.obm.role in ("GUARD", "WORKER", "TARGET"):
                    it["track"] = _stable_id(linked.name)
            objects.append(it)

    try:
        zone_rules = json.loads(obm_s.zone_rules_json or "{}")
    except Exception:
        zone_rules = {}

    has_fail_rules = bool(obm_s.suit_only or obm_s.no_alarms or obm_s.silent_assassin_only or int(obm_s.time_limit) > 0)
    rules = {
        "timeLimit": max(0, min(7200, int(obm_s.time_limit))),
        "suitOnly": bool(obm_s.suit_only),
        "noAlarms": bool(obm_s.no_alarms),
    }
    if obm_s.silent_assassin_only:
        rules["noWitnesses"] = True
        rules["noBodiesFound"] = True
    if has_fail_rules:
        rules["failOnRuleBreak"] = True

    proj = {
        "version": 2,
        "projectId": _stable_id(f"project:{obm_s.level_title}:{obm_s.scene_code}"),
        "mode": "new-world",
        "mission": "CUSTOM",
        "nativeInteractions": scene.obm.mode == "CUSTOM",
        "title": (obm_s.level_title or "Custom Contract")[:80],
        "briefing": [obm_s.briefing_text or "Eliminate the marked targets and reach the exit."],
        "intelHints": [h.strip()[:240] for h in (obm_s.intel_hints or "").splitlines() if h.strip()][:12],
        "objects": objects,
        "missionRules": rules,
        "atmosphere": atmosphere(scene),
        "zoneDisguises": zone_rules,
        "customLua": obm_s.custom_lua or "",
        "useScripts": {_stable_id(o.name): o.obm.use_script.as_string() for o in visible
                       if o.obm.role in ("DOOR", "SWITCH", "CONTAINER", "ELEVATOR") and o.obm.use_script},
    }
    if audio_sources:
        proj["audioSources"] = audio_sources
    return proj


def _write_pause_map_png(path: Path, rooms: list, actors: list, start_pt, exit_pt):
    """Render a clean top-down tactical pause map PNG (256x256) matching the Blender rooms."""
    from tools.port.scene.paint import Canvas

    w, h = 256, 256
    c = Canvas(w, h, (18, 24, 28, 255))
    pts = []
    for r in rooms:
        for corner in r.bound_box:
            p = r.matrix_world @ Vector(corner)
            pts.append((p.x, p.y))
    if not pts:
        pts = [(-10.0, -10.0), (10.0, 10.0)]
    min_x = min(p[0] for p in pts) - 2.0
    max_x = max(p[0] for p in pts) + 2.0
    min_y = min(p[1] for p in pts) - 2.0
    max_y = max(p[1] for p in pts) + 2.0
    span = max(max_x - min_x, max_y - min_y, 1.0)

    def to_px(x, y):
        u = int(20 + (x - min_x) / span * (w - 40))
        v = int(h - 20 - (y - min_y) / span * (h - 40))
        return max(4, min(w - 5, u)), max(4, min(h - 5, v))

    for r in rooms:
        corners = [r.matrix_world @ Vector(co) for co in r.bound_box]
        x0, y0 = to_px(min(p.x for p in corners), max(p.y for p in corners))
        x1, y1 = to_px(max(p.x for p in corners), min(p.y for p in corners))
        c.rect(min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1), (56, 68, 76, 255))
        c.line(x0, y0, x1, y0, (140, 165, 175, 255), 2)
        c.line(x1, y0, x1, y1, (140, 165, 175, 255), 2)
        c.line(x1, y1, x0, y1, (140, 165, 175, 255), 2)
        c.line(x0, y1, x0, y0, (140, 165, 175, 255), 2)

    if start_pt is not None:
        sx, sy = to_px(start_pt.x, start_pt.y)
        c.ellipse(sx, sy, 5, 5, (50, 220, 110))
    if exit_pt is not None:
        ex, ey = to_px(exit_pt.x, exit_pt.y)
        c.ellipse(ex, ey, 5, 5, (180, 90, 235))
    for a in actors:
        ax, ay = to_px(a.matrix_world.translation.x, a.matrix_world.translation.y)
        col = (230, 60, 60) if a.obm.role == "TARGET" else (240, 175, 50)
        c.ellipse(ax, ay, 4, 4, col)

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(c.png())


def _surface_materials(doc):
    """Keep Principled constants when Blender can't export procedural inputs."""
    for record in doc.get("materials", []):
        mat = bpy.data.materials.get(record.get("name", ""))
        if not mat or not mat.node_tree:
            continue
        bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
        if not bsdf:
            continue
        pbr = record.setdefault("pbrMetallicRoughness", {})
        rough = bsdf.inputs["Roughness"]
        if rough.is_linked and "metallicRoughnessTexture" not in pbr:
            pbr["roughnessFactor"] = float(rough.default_value)
        normal = bsdf.inputs["Normal"]
        if not normal.is_linked:
            continue
        bump = normal.links[0].from_node
        if bump.type != "BUMP":
            continue
        # Blender may treat a height input as an RGB tangent-space normal.
        # Only derive relief from albedo when that exact image drives height.
        record.pop("normalTexture", None)
        base = bsdf.inputs["Base Color"]
        while bump.type == "BUMP":
            height = bump.inputs["Height"]
            if (height.is_linked and base.is_linked and height.links[0].from_node.type == "TEX_IMAGE"
                    and height.links[0].from_node == base.links[0].from_node):
                record.setdefault("extras", {})["obm_height"] = (
                    float(bump.inputs["Strength"].default_value) * float(bump.inputs["Distance"].default_value))
                break
            if not bump.inputs["Normal"].is_linked:
                break
            bump = bump.inputs["Normal"].links[0].from_node


def _check_world_budget(scene, writer):
    """Measure the final GLB using the standalone loader's allocation rules."""
    doc = writer.doc
    geometry, textures, _ = external_wizard.world_limits(scene.obm)
    detailed = getattr(scene.obm, "detailed_surfaces", False)
    images = set()
    triangles = room_vertices = texture_bytes = legacy_triangles = 0
    material_ids = set()
    atlases = set()
    for node in doc["nodes"]:
        name = node.get("name", "")
        if "mesh" not in node or name.startswith("portal_"):
            continue
        for prim in doc["meshes"][node["mesh"]]["primitives"]:
            positions = prim["attributes"]["POSITION"]
            if name.startswith("room_"):
                room_vertices += doc["accessors"][positions]["count"]
                continue
            count = doc["accessors"][prim.get("indices", positions)]["count"] // 3
            triangles += count
            extras = node.get("extras", {})
            if "obm_lightmap" in extras:
                atlases.add(extras["obm_lightmap"]["index"])
            if not extras.get("obm_surface") or (extras.get("collide", True) and not name.startswith("nocol_")):
                legacy_triangles += count
            material_ids.add(prim.get("material"))
    atlases.update(probe["index"] for probe in doc.get("extras", {}).get("obm_probes", []))
    # Indexed surfaces share images across materials and texture slots.
    # Legacy meshes use one RGBA allocation per material.
    for index in atlases:
        image = doc["images"][doc["textures"][index]["source"]]
        view = doc["bufferViews"][image["bufferView"]]
        width, height = struct.unpack_from(">II", writer.bin, view.get("byteOffset", 0) + 16)
        texture_bytes += width * height * 4
    for index in material_ids:
        material = doc["materials"][index] if index is not None else {}
        if material.get("extras", {}).get("obm_texture_source"):
            continue
        pbr = material.get("pbrMetallicRoughness", {})
        maps = [pbr.get("baseColorTexture")]
        if detailed:
            maps += [pbr.get("metallicRoughnessTexture"), material.get("normalTexture")]
        if not maps[0]:
            texture_bytes += 8 * 8 * 4
        for texture in filter(None, maps):
            image = doc["images"][doc["textures"][texture["index"]]["source"]]
            if detailed and image["bufferView"] in images:
                continue
            images.add(image["bufferView"])
            view = doc["bufferViews"][image["bufferView"]]
            start = view.get("byteOffset", 0)
            if writer.bin[start:start+8] != b"\x89PNG\r\n\x1a\n":
                raise ValueError(f"Expected an embedded PNG for {material.get('name', 'world material')}")
            width, height = struct.unpack_from(">II", writer.bin, start + 16)
            texture_bytes += width * height * 4
    budget = json.loads(scene.obm.budget_cache_json or "{}")
    budget.pop("glb_bytes", None)
    budget.pop("triangle_limit", None)
    limit = (geometry * 3 - room_vertices) // 3
    budget.update(triangles=triangles, room_vertices=room_vertices, texture_bytes=texture_bytes, exported=True)
    scene.obm.budget_cache_json = json.dumps(budget)
    if triangles > limit:
        raise ValueError(f"World has {triangles:,} triangles. Reduce by {triangles - limit:,} to fit the room and geometry budget.")
    if detailed and legacy_triangles > external_wizard.WORLD_TRIANGLES:
        raise ValueError("Too many collision and legacy triangles. Disable collision on detail meshes and use separate colliders.")
    if texture_bytes > textures * 1024**2:
        raise ValueError(f"World textures use {texture_bytes / 1024**2:.2f} MiB. "
                         f"Reduce decoded textures to {textures} MiB or less.")


def _export_scene_geometry_glb(context, raw_glb_path: Path, runtime_project: dict, start_override=None):
    """Export visible geometry, rooms, portals, navmesh, collision, and static lights to .glb,
    then inject canonical gltf_level marker nodes (start, exit, actors, routes) and procedural sandbox props.
    """
    from tools.port.editor import gallery, sandbox_meshes
    from tools.port.scene import glb

    context.view_layer.update()
    scene = context.scene
    prev_sel = list(context.selected_objects)
    prev_active = context.view_layer.objects.active
    prev_mode = prev_active.mode if prev_active else "OBJECT"
    ops_create.ensure_object_mode(context)

    vl_names = set(context.view_layer.objects.keys())

    live = runtime_project.get("live", {})
    movers = live.get("movers", {})
    export_objs = list(external_wizard.export_objects(context))
    colliders = []

    # Tag canonical gltf_level node names via custom properties so we never rename user objects.
    # Preserve any pre-existing custom properties on touched objects so export is non-destructive.
    saved_props: list[tuple[bpy.types.Object, str, bool, object]] = []

    def _set_temp_prop(target, key: str, value):
        existed = key in target
        old_val = target[key] if existed else None
        saved_props.append((target, key, existed, old_val))
        target[key] = value

    try:
        used_exp_names: set[str] = set()

        def _unique_exp(name: str) -> str:
            cand = name
            suffix = 2
            while cand.casefold() in used_exp_names:
                cand = f"{name}_{suffix}"
                suffix += 1
            used_exp_names.add(cand.casefold())
            return cand

        for obj in export_objs:
            role = obj.obm.role
            clean = _sanitize_ident(obj.name)
            if role == "ROOM":
                exp_name = _unique_exp(f"room_{_room_stem(obj)}")
            elif role == "PORTAL":
                if obj.obm.portal_room_a and obj.obm.portal_room_b:
                    ra = _strip_room_prefix(obj.obm.portal_room_a)
                    rb = _strip_room_prefix(obj.obm.portal_room_b)
                    exp_name = _unique_exp(f"portal_{ra}_{rb}")
                else:
                    base = clean if clean.lower().startswith("portal_") else f"portal_{clean}"
                    exp_name = _unique_exp(base)
            elif role == "NAV":
                base = clean if clean.lower().startswith("nav_") else f"nav_{clean}"
                exp_name = _unique_exp(base)
            elif role == "COL":
                base = clean if clean.lower().startswith("col_") else f"col_{clean}"
                exp_name = _unique_exp(base)
            elif role in ("NONE", "MESH") and not obj.obm.collide:
                exp_name = _unique_exp(f"nocol_geo_{clean}")
            else:
                exp_name = _unique_exp(f"geo_{clean}")
            lift = external_wizard.lift_of(obj)
            if lift:
                _set_temp_prop(obj, "obm_mover", _stable_id(lift.name))
                _set_temp_prop(obj, "obm_travel", (lift.obm.elevator_floors - 1) * lift.obm.elevator_floor_height)
            elif role == "DOOR" or obj.name in movers or (live and role == "SWITCH"):
                _set_temp_prop(obj, "obm_mover", _stable_id(obj.name))
            _set_temp_prop(obj, "_obm_export_name", exp_name)
            if role == "ROOM" and obj.obm.room_part_of:
                _set_temp_prop(obj, "room", room_name(obj))
            elif role == "ROOM" and obj.obm.room_zone_only:
                _set_temp_prop(obj, "zone", True)
            _set_temp_prop(obj, "collide", bool(obj.obm.collide) if role in ("NONE", "MESH") else role != "SWITCH")
            materials = {slot.material for slot in obj.material_slots if slot.material}
            for mat in materials:
                kind = surface_types.resolve(mat)
                if kind and "surface" not in mat:
                    _set_temp_prop(mat, "surface", kind)
            if obj.obm.sight != "AUTO":
                _set_temp_prop(obj, "sight", obj.obm.sight == "BLOCK")
            if not obj.obm.stops_shots:
                _set_temp_prop(obj, "shots", False)
            if obj.obm.breakable and role in ("NONE", "MESH") and obj.obm.collide:
                _set_temp_prop(obj, "breakable", True)
            if obj.obm.railing and role in ("NONE", "MESH", "COL"):
                _set_temp_prop(obj, "railing", True)
            if (scene.obm.detailed_surfaces and obj.type == "MESH"
                    and role in {"NONE", "MESH", "DOOR", "SWITCH"}):
                _set_temp_prop(obj, "obm_surface", True)
                if obj["collide"] and any(m.type == "BEVEL" and m.show_viewport for m in obj.modifiers):
                    # Preserve the shape, hierarchy and door ID, but keep cosmetic
                    # edge loops out of the triangle collision tree.
                    proxy = obj.copy()
                    colliders.append(proxy)
                    context.scene.collection.objects.link(proxy)
                    for modifier in list(proxy.modifiers):
                        if modifier.type in {"BEVEL", "WEIGHTED_NORMAL"}:
                            proxy.modifiers.remove(modifier)
                    del proxy["obm_surface"]
                    # The loader does not guess from the material of a collider.
                    if obj.obm.sight == "AUTO" and materials and all(map(surface_types.see_through, materials)):
                        proxy["sight"] = False
                    proxy["_obm_export_name"] = _unique_exp(f"col_{clean}")
                    obj["collide"] = False
            if obj.type == "LIGHT" and obj.data.type in ("POINT", "SPOT"):
                _set_temp_prop(obj, "range", float(obj.obm.light_range))

        # The game shows these names on the map.
        map_floors = external_wizard.map_floors(context) if scene.obm.pause_map else []
        for obj in map_floors:
            _set_temp_prop(obj, "_obm_export_name", "map_" + re.sub(r"\.\d{3}$", "", obj.name[4:]))

        # Include ancestor parent EMPTY objects so parented hierarchies (e.g. imported glTF/FBX roots)
        # preserve their full world transforms during export_scene.gltf(use_selection=True).
        export_set = set(export_objs)
        parent_empties = set()
        for obj in export_objs:
            cur = obj.parent
            while cur is not None:
                if (
                    cur not in export_set
                    and cur not in parent_empties
                    and cur.type == "EMPTY"
                    and cur.visible_get()
                    and cur.name in vl_names
                ):
                    _set_temp_prop(cur, "_obm_export_name", _unique_exp(f"grp_{_sanitize_ident(cur.name)}"))
                    parent_empties.add(cur)
                cur = cur.parent

        bpy.ops.object.select_all(action="DESELECT")
        for obj in export_objs:
            obj.select_set(True)
        for obj in colliders:
            obj.select_set(True)
        for p in (*parent_empties, *map_floors):
            p.select_set(True)
        if export_objs:
            context.view_layer.objects.active = export_objs[0]

        # Non-destructively swap any non-PNG textures to packed PNG images for glb.py
        from . import interior, lighting, lightmaps, reflections, surfaces
        atlases = {}
        for obj in export_objs:
            if lighting.visible_geometry(obj) and lighting.has_bake(obj):
                _set_temp_prop(obj, "obm_baked_light", True)
                if scene.obm.detailed_surfaces and obj.obm.lightmap and not obj.obm.source_mesh:
                    atlases[obj["_obm_export_name"]] = (obj.obm.lightmap, obj.data.uv_layers.find(lightmaps.UV_NAME))
        with (interior.complete_shells(context), surfaces.references(export_objs),
              lighting.export_layers(export_objs), temporary_png_textures(export_objs)):
            bpy.ops.export_scene.gltf(
                filepath=str(raw_glb_path),
                export_format="GLB",
                use_selection=True,
                export_apply=True,
                export_yup=True,
                export_texcoords=True,
                export_normals=True,
                export_vertex_color="ACTIVE",
                export_active_vertex_color_when_no_material=True,
                export_all_vertex_colors=False,
                export_materials="EXPORT",
                export_image_format="AUTO",
                export_lights=True,
                export_extras=True,
            )
    finally:
        for proxy in colliders:
            bpy.data.objects.remove(proxy, do_unlink=True)
        for obj, key, existed, old_val in reversed(saved_props):
            try:
                if existed:
                    obj[key] = old_val
                elif key in obj:
                    del obj[key]
            except ReferenceError:
                pass
        bpy.ops.object.select_all(action="DESELECT")
        for obj in prev_sel:
            if obj.name in vl_names:
                obj.select_set(True)
        if prev_active and prev_active.name in vl_names:
            context.view_layer.objects.active = prev_active
            if prev_mode != "OBJECT":
                try:
                    bpy.ops.object.mode_set(mode=prev_mode)
                except Exception:
                    pass

    # Post-process GLB: apply canonical node names and append Start, Exit, Actors, Routes, and Sandbox meshes
    g = glb.Gltf.load(raw_glb_path)
    writer = gallery.scene_writer(g)
    # Blender serialises the scene's PropertyGroup into glTF extras. Keep
    # viewport choices, cached diagnostics and local paths out of the mod.
    for gltf_scene in writer.doc.get("scenes", []):
        extras = gltf_scene.get("extras")
        if extras and "obm" in extras:
            del extras["obm"]
            if not extras:
                del gltf_scene["extras"]
    from . import workflow
    for item in runtime_project["objects"]:
        if item["kind"] == "Panel":
            dx, _, dz = item["delta"]
            door = dict(width=item["width"], height=item["height"], angle=math.degrees(math.atan2(-dx, dz)))
            if item.get("hinge"):
                door["hinge"] = item["hinge"]
                if item.get("side"):
                    door["side"] = item["side"]
            gallery.set_marker(writer, "object_Door_" + item["id"], [item["x"], item["y"], item["z"]],
                               0, dict(door=door))
    if live:
        gallery.set_marker(writer, "object_Session_"+live["token"], [0,0,0], 0)
        gallery.set_marker(writer, "object_EditorPreview", [0,0,0], 0)
        gallery.set_marker(writer, "object_EditorTrace", [0,0,0], 0)
        for key, pos in live["anchors"].items():
            gallery.set_marker(writer, "object_Edit_"+key, pos, 0)
    writer.doc.setdefault("extras", {})["obm_sky"] = {
        key: [round(float(c), 4) for c in colour] for key, colour in zip(("zenith", "horizon", "ground"),
                                                                              sky_colours(scene.obm))}
    if not scene.obm.pause_map:
        writer.doc["extras"]["obm_map"] = False
    refs = workflow.placements(scene, movers)
    if refs:
        writer.doc.setdefault("extras", {})["obm_assets"] = refs
    for node in writer.doc.get("nodes", []):
        extras = node.get("extras") or {}
        extras.pop("obm_bake_pose", None)
        if "_obm_export_name" in extras:
            node["name"] = extras.pop("_obm_export_name")

    # Blender's glTF exporter emits KHR_lights_punctual in SI photometric units
    # (683 lm/W: SUN energy * 683 lux, POINT/SPOT energy * 683 / (4*pi) candela).
    # Convert back to Glacier's bake_vertex scale so Blender's natural light energies
    # (SUN ~2-3, POINT ~50-100 W) bake to balanced PS2 vertex brightness (PS2_ONE = 1.0)
    # instead of blowing out to 2.0x overbright white.
    light_scale = float(scene.obm.light_scale)
    khr_lights = writer.doc.get("extensions", {}).get("KHR_lights_punctual", {}).get("lights", [])
    for light in khr_lights:
        raw_i = float(light.get("intensity", 1.0))
        ltype = light.get("type", "point")
        if ltype == "directional":
            blender_energy = raw_i / 683.0
            light["intensity"] = blender_energy * 0.25 * light_scale
        else:
            blender_watts = raw_i / (683.0 / (4.0 * math.pi))
            light["intensity"] = blender_watts

    # Start marker
    start_obj = next((o for o in scene.objects if o.visible_get() and o.obm.role == "START"), None)
    if start_override is not None:
        start_g = list(start_override)
        start_yaw = coords.marker_yaw_from_object(start_obj) if start_obj else 180.0
    else:
        start_g = list(coords.blender_to_glacier(start_obj.matrix_world.translation))
        start_yaw = coords.marker_yaw_from_object(start_obj)
    gallery.set_marker(writer, "start", start_g, start_yaw)

    for name, exported in exit_names(scene).items():
        exit_obj = scene.objects[name]
        gallery.set_marker(writer, f"object_{exported}", list(coords.blender_to_glacier(exit_obj.matrix_world.translation)),
                           coords.marker_yaw_from_object(exit_obj))

    # Only appearance and placement live in the GLB. Lua owns routines.
    presets = gallery.PRESETS
    target_presets = ("target_don", "target_son", "target_agent")
    targets_meta = []
    actor_objs = [o for o in scene.objects if o.visible_get() and o.obm.role in ("GUARD", "WORKER", "TARGET")]
    actor_names = _unique_actor_names(actor_objs)
    for aobj in actor_objs:
        aname = actor_names[aobj.name]
        apos = list(coords.blender_to_glacier(aobj.matrix_world.translation))
        ayaw = coords.marker_yaw_from_object(aobj)
        tpl_key = aobj.obm.actor_template
        if aobj.obm.role == "TARGET":
            if tpl_key in target_presets:
                preset_name = tpl_key
            else:
                preset_name = target_presets[len(targets_meta) % len(target_presets)]
        elif aobj.obm.role == "WORKER":
            preset_name = "worker"
        else:
            preset_name = presets.get(tpl_key, "guard_patrol")
        extras = {"type": preset_name, "role": aobj.obm.actor_role}
        appearance = workflow.reference(aobj, "actor")
        if appearance:
            extras["appearance"] = appearance
        gallery.set_marker(writer, f"actor_{aname}", apos, ayaw, extras)

        if aobj.obm.role == "TARGET":
            targets_meta.append({
                "actor": aname,
                "preset": preset_name,
                "who": aobj.name,
                "objective": aobj.obm.objective_title or f"Eliminate {aobj.name}",
                "detail": aobj.obm.objective_detail or f"Eliminate {aobj.name}.",
            })

    # Procedural 3D meshes for stealth sandbox items (Disguise, CCTV, Container, Climbable, Device, Accident, Elevator)
    from tools.port.editor import sandbox
    if any(it["kind"] in sandbox.SANDBOX_KINDS for it in runtime_project["objects"]):
        mats = {}
        sandbox_meshes.add_gltf_sandbox_meshes(writer, runtime_project, mats)

    if scene.obm.detailed_surfaces:
        writer.doc.setdefault("extras", {})["obm_surfaces"] = 1
        lightmaps.embed(writer, atlases)
        if scene.obm.reflections:
            reflections.embed(context, writer)
        _surface_materials(writer.doc)
    _check_world_budget(scene, writer)
    writer.write(raw_glb_path)
    size = raw_glb_path.stat().st_size
    budget = json.loads(scene.obm.budget_cache_json)
    budget["glb_bytes"] = size
    scene.obm.budget_cache_json = json.dumps(budget)
    glb_limit = external_wizard.world_limits(scene.obm)[2]
    if size > glb_limit * 1024**2:
        raise ValueError(f"World GLB is {size / 1024**2:.2f} MiB. "
                         f"Reduce the file to {glb_limit} MiB or less.")
    return targets_meta, start_obj, actor_objs


def _sound_room_map(runtime_project: dict, rooms: list) -> dict[str, str]:
    """Map each Sound emitter id to the stem of its enclosing (or nearest) Blender ROOM."""
    from tools.port.editor import sound

    emitters = sound.emitters(runtime_project)
    if not emitters or not rooms:
        return {}
    room_bounds = [(room_name(r), *_world_aabb_glacier(r)) for r in rooms]
    out: dict[str, str] = {}
    for item in emitters:
        sx, sy, sz = float(item["x"]), float(item["y"]), float(item["z"])
        found = ""
        for stem, lo, hi in room_bounds:
            if lo[0] <= sx <= hi[0] and lo[1] - 20.0 <= sy <= hi[1] + 20.0 and lo[2] <= sz <= hi[2]:
                found = stem
                break
        if not found:
            found = min(
                room_bounds,
                key=lambda rb: (
                    ((rb[1][0] + rb[2][0]) * 0.5 - sx) ** 2
                    + ((rb[1][1] + rb[2][1]) * 0.5 - sy) ** 2
                    + ((rb[1][2] + rb[2][2]) * 0.5 - sz) ** 2
                ),
            )[0]
        if found:
            out[item["id"]] = found
    return out


def write_mission_logic(context, path, level_id, project, rooms):
    """Rebuild only Lua, both for source export and a live logic reload."""
    from . import workflow, smart_objects
    from tools.port.editor import mission_logic, triggers
    scene = context.scene
    actors = [obj for obj in scene.objects if obj.visible_get() and obj.obm.role in ("GUARD", "WORKER", "TARGET")]
    names = _unique_actor_names(actors)
    targets = [names[obj.name] for obj in actors if obj.obm.role == "TARGET"]
    goals = triggers.objective_rows(project)
    graph = workflow.event_chains(scene)
    project["useGraph"] = [e["object"] for e in graph if e["event"]=="use"]
    mission_logic.write_logic(path, targets, False, goals, any(g["type"] == "R" for g in goals),
                              graph=graph, standalone=True, actors=actor_scripts(actors, names),
                              stations=smart_objects.definitions(scene), scripted=bool(project["customLua"].strip()),
                              exits=list(exit_names(scene).values()),
                              live=bool(project.get("live")))
    if triggers.needs_script(project):
        script = triggers.trigger_script(project, bool(goals or project["customLua"].strip()), level_id,
                                         rooms=_sound_room_map(project, rooms))
        with path.open("ab") as fh:
            fh.write(b"\n" + script.encode("utf-8") + b"\n")


def _copy_mod_files(source: str, target: Path):
    if not source:
        return
    folder = repo_bridge._resolve_blender_path(source)
    if not folder.is_dir():
        raise ValueError(f"Mod Files folder not found: {folder}")
    if (folder / "mod.json").exists():
        raise ValueError(f"The export writes mod.json. Remove it from {folder}")
    shutil.copytree(folder, target, dirs_exist_ok=True, ignore=shutil.ignore_patterns(".*", "__pycache__", "*.blend*"))


def _copy_level_picture(source: str, target: Path):
    picture = repo_bridge._resolve_blender_path(source)
    if not picture.is_file():
        raise ValueError(f"Picture not found: {picture}")
    data = picture.read_bytes()
    if len(data) < 24 or not data.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError(f"The level's picture must be a PNG: {picture}")
    if max(struct.unpack(">II", data[16:24])) > 4096:
        raise ValueError(f"The level's picture may have up to 4096 pixels a side: {picture}")
    target.write_bytes(data)


def export_level_mod(context, destination: Path, start_override=None, allow_overwrite=False, live=None) -> dict:
    """Write an ordinary mod. Neither exporting nor installing needs game data."""
    repo_bridge.ensure_sys_path(context)
    from tools.port.editor import sound

    scene = context.scene
    errors = [i for i in validate_custom_scene(context) if i["severity"] == "error"]
    if errors:
        raise ValueError("; ".join(e["message"] for e in errors[:4]))

    destination = Path(destination)
    if destination.exists() and not allow_overwrite:
        raise ValueError(f"Destination already exists: {destination}. Choose a new folder name or empty location.")
    title = scene.obm.level_title or "Custom Contract"
    level_id = _sanitize_ident(title).lower()
    mod_id = f"openblood.{level_id}"
    if len(mod_id) >= 64:
        raise ValueError("Choose a shorter level title")
    destination.parent.mkdir(parents=True, exist_ok=True)
    staging = destination.parent / f".{destination.name}.staging-{os.getpid()}"
    staging.mkdir()
    try:
        folder = staging / "levels" / level_id
        folder.mkdir(parents=True)
        project = _build_runtime_project_dict(context, include_custom_actors=True)
        if live:
            project["live"] = live
        _export_scene_geometry_glb(context, folder / "world.glb", project, start_override=start_override)
        rooms = [o for o in scene.objects if o.visible_get() and o.obm.role == "ROOM"]
        write_mission_logic(context, folder / "mission.lua", level_id, project, rooms)
        sound.write_clips(project, folder / "sounds")
        level = dict(id=level_id, title=title, briefing=scene.obm.briefing_text,
                     world=f"levels/{level_id}/world.glb", mission=f"levels/{level_id}/mission.lua")
        if scene.obm.level_picture:
            _copy_level_picture(scene.obm.level_picture, folder / "picture.png")
            level["picture"] = f"levels/{level_id}/picture.png"
        manifest = dict(schema_version=1, id=mod_id, name=title, version="1.0.0", category="level", levels=[level])
        (staging / "mod.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        _copy_mod_files(scene.obm.mod_files, staging)
        animation.write_animations(context, staging / "animations")
        _swap_dir_atomically(staging, destination)
    except Exception:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    return {"mod_id": mod_id, "level_id": level_id, "out_dir": destination}


class OBM_OT_validate_scene(bpy.types.Operator):
    bl_idname = "obm.validate_scene"
    bl_label = "Validate Level"
    bl_description = "Check the Blender scene for missing spawns/targets/exits/navmesh and Glacier engine caps"

    def execute(self, context):
        from . import builder_campaign

        if context.scene.obm.mode == "CAMPAIGN":
            issues = builder_campaign.validate_campaign_scene(context)
        else:
            issues = validate_custom_scene(context)
        errs = sum(1 for i in issues if i["severity"] == "error")
        warns = sum(1 for i in issues if i["severity"] == "warning")
        if errs:
            msg = f"Validation failed: {errs} error(s), {warns} warning(s)"
            context.scene.obm.last_status = msg
            self.report({"ERROR"}, msg)
        elif warns:
            msg = f"Validation passed with {warns} warning(s)"
            context.scene.obm.last_status = msg
            self.report({"WARNING"}, msg)
        else:
            msg = "Validation passed — ready to build & playtest!"
            context.scene.obm.last_status = msg
            self.report({"INFO"}, msg)
        return {"FINISHED"}


class OBM_OT_export_level_mod(bpy.types.Operator):
    bl_idname = "obm.export_level_mod"
    bl_label = "Export Level Mod"
    bl_description = "Export an editable mod folder with mod.json, GLB and Lua"

    directory: bpy.props.StringProperty(subtype="DIR_PATH")
    package: bpy.props.BoolProperty(name="Also write a mod ZIP", default=True)

    def invoke(self, context, event):
        context.window_manager.fileselect_add(self)
        return {"RUNNING_MODAL"}

    def execute(self, context):
        base_dir = repo_bridge._resolve_blender_path(self.directory)
        if base_dir is None:
            self.report({"ERROR"}, "Choose an output directory first.")
            return {"CANCELLED"}
        target = base_dir / _sanitize_ident(context.scene.obm.level_title or "recipe").lower()
        try:
            export_level_mod(context, target)
            if self.package:
                with zipfile.ZipFile(target.with_suffix(".zip"), "x", zipfile.ZIP_DEFLATED) as archive:
                    for path in sorted(target.rglob("*")):
                        if path.is_file():
                            archive.write(path, path.relative_to(target).as_posix())
            context.scene.obm.last_status = f"Exported mod to {target}"
            self.report({"INFO"}, context.scene.obm.last_status)
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


class OBM_OT_build_and_playtest(bpy.types.Operator):
    bl_idname = "obm.build_and_playtest"
    bl_label = "Playtest in Open Blood Money"
    bl_description = "Build the level from Blender and launch Open Blood Money in an isolated playtest profile"

    from_cursor: bpy.props.BoolProperty(name="Play From 3D Cursor", default=False)
    build_only: bpy.props.BoolProperty(name="Build Only (Do Not Launch)", default=False)

    def execute(self, context):
        from . import builder_campaign

        scene = context.scene
        try:
            iso = repo_bridge.resolve_iso(context) if scene.obm.mode == "CAMPAIGN" or not self.build_only else None
            broot = repo_bridge.build_root(context)
            mods_dir = broot / "mods"
            mods_dir.mkdir(parents=True, exist_ok=True)
            start_override = coords.blender_to_glacier(scene.cursor.location) if self.from_cursor else None

            if scene.obm.mode == "CAMPAIGN":
                mod_dir = mods_dir / f"blender_campaign_{scene.obm.mission_code.lower()}"
                meta = builder_campaign.build_campaign_mod(context, mod_dir, iso, start_override=start_override)
            else:
                slug = _sanitize_ident(scene.obm.level_title or "custom").lower()
                mod_dir = mods_dir / slug
                if scene.obm.live_edit and not self.build_only:
                    from . import live
                    meta = live.export_playtest(context, start_override)
                    mod_dir = meta["out_dir"]
                else:
                    meta = export_level_mod(context, mod_dir, start_override=start_override, allow_overwrite=True)

            scene.obm.last_build_dir = str(mod_dir)
            if self.build_only:
                scene.obm.last_status = f"Exported playable mod at {mod_dir}"
                self.report({"INFO"}, scene.obm.last_status)
                return {"FINISHED"}

            game_exe = repo_bridge.resolve_game_exe(context)
            user_dir = broot / "playtest-user"
            slot = meta.get("mission_slot", 13)
            env = {"OPENBLOOD_DEBUG_SERVER": str(scene.obm.live_port)} if scene.obm.live_edit else {}
            repo_bridge.launch_playtest(game_exe, iso, mod_dir, meta["mod_id"], user_dir, mission_slot=slot, extra_env=env)
            scene.obm.last_status = f"Launched Open Blood Money ({meta['mod_id']})"
            self.report({"INFO"}, scene.obm.last_status)
            return {"FINISHED"}
        except Exception as exc:
            scene.obm.last_status = f"Build error: {exc}"
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


CLASSES = (
    OBM_OT_validate_scene,
    OBM_OT_export_level_mod,
    OBM_OT_build_and_playtest,
)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
