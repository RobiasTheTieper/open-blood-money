"""Animations of people: 47 with the game's skeleton, its stock animations as Actions, and
Actions as animation files of the mod (`animations/<name>.anm`, docs/modding/animations.md).

The rig comes from the player's own copy of the game. Scripts can call `add_person`,
`import_animation`, `new_animation` and `write_animations` directly.
"""

from __future__ import annotations

import json
import math
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix

from . import builder_campaign, ops_create, props, repo_bridge

SKELETON = "obm_skeleton"          # custom property of the armature: what the export needs of the game's bones
CONTROLS = {                       # control: (bone that follows it, bone whose end reaches it)
    "LEFT_HAND_CONTROL": ("LEFT_HAND", "LEFT_FOREARM"), "RIGHT_HAND_CONTROL": ("RIGHT_HAND", "RIGHT_FOREARM"),
    "LEFT_FOOT_CONTROL": ("LEFT_FOOT", "LEFT_CALF"), "RIGHT_FOOT_CONTROL": ("RIGHT_FOOT", "RIGHT_CALF")}
JOINTS = {                         # control: (limb control, upper bone) of the elbow or knee that points at it
    "LEFT_ELBOW_CONTROL": ("LEFT_HAND_CONTROL", "LEFT_UPPER_ARM"), "RIGHT_ELBOW_CONTROL": ("RIGHT_HAND_CONTROL", "RIGHT_UPPER_ARM"),
    "LEFT_KNEE_CONTROL": ("LEFT_FOOT_CONTROL", "LEFT_THIGH"), "RIGHT_KNEE_CONTROL": ("RIGHT_FOOT_CONTROL", "RIGHT_THIGH")}
JOINT_REACH = .35                  # metres from the elbow or knee to its control
BODY_ITEMS = [
    ("WHOLE", "Whole body", "The person does nothing else meanwhile. Moving the GROUND bone moves the person"),
    ("UPPER", "Upper body", "Chest, head, arms and hands. The legs keep standing, walking or sitting"),
    ("ARMS", "Both arms", "Arms and hands only"),
    ("LEFT_ARM", "Left arm", "The left arm and hand only"),
    ("RIGHT_ARM", "Right arm", "The right arm and hand only"),
    ("HEAD", "Head", "Neck and head only"),
]
_PEOPLE = {}


def _modules(context=None):
    repo_bridge.ensure_sys_path(context)
    from tools.port.scene import anim_file, anim_pose, anim_rig
    return anim_file, anim_pose, anim_rig


def _parts(body):
    _, anim_pose, _ = _modules()
    left, right = ("left_arm", "left_hand"), ("right_arm", "right_hand")
    return dict(WHOLE=tuple(anim_pose.PARTS), UPPER=anim_pose.UPPER_BODY, ARMS=left + right,
                LEFT_ARM=left, RIGHT_ARM=right, HEAD=("head",))[body]


def read_person(context, mission):
    """47 and the animations of a mission, read once."""
    _, _, anim_rig = _modules(context)
    source = repo_bridge.resolve_iso(context)
    key = (str(source), mission)
    if key not in _PEOPLE:
        _PEOPLE[key] = anim_rig.read_person(source, mission)
    return _PEOPLE[key]


def people(scene):
    return [o for o in scene.objects if o.type == "ARMATURE" and SKELETON in o]


def person_of(context):
    """The rig in use: the active one, or the scene's first."""
    active = context.view_layer.objects.active
    while active and SKELETON not in active:
        active = active.parent
    return active or next(iter(people(context.scene)), None)


def _skeleton(rig):
    _, anim_pose, _ = _modules()
    saved = json.loads(rig[SKELETON])
    return anim_pose.Skeleton(saved["names"], saved["ids"], saved["parents"],
                              np.array(saved["quats"]), np.array(saved["positions"]))


# ---------------------------------------------------------------------------
# The rig

def add_person(context, person, mission=""):
    """An armature with the person's bones and body. `person` is an anim_rig.Person or a mission code."""
    if isinstance(person, str):
        person, mission = read_person(context, person), person
    _, anim_pose, anim_rig = _modules(context)
    skeleton = person.skeleton
    scene = context.scene
    if not people(scene) and not any(a.users for a in bpy.data.actions):
        scene.render.fps, scene.render.fps_base = anim_rig.FPS, 1.0
    ops_create.ensure_object_mode(context)
    collection = ops_create.ensure_collection("Animation")
    data = bpy.data.armatures.new("Person")
    rig = bpy.data.objects.new("Person", data)
    rig.obm.role = "PERSON"
    rig.show_in_front = True
    data.display_type = "STICK"
    ops_create.link_exclusively(rig, collection)
    ops_create.select_only(context, rig)
    rest = anim_rig.bones_to_blender(skeleton, *anim_pose.rest_pose(skeleton))[0]
    lengths = [max((float(skeleton.positions[c][0]) for c, p in enumerate(skeleton.parents) if p == bone), default=0.0)
               for bone in range(len(skeleton))]
    bpy.ops.object.mode_set(mode="EDIT")
    groups = {name: data.collections.new(name) for name in ("Body", "Fingers", "Controls", "Other")}
    groups["Other"].is_visible = False

    def add(name, matrix, length, group, parent=None):
        bone = data.edit_bones.new(name)
        bone.tail = (0.0, length, 0.0)
        bone.matrix = Matrix(matrix.tolist())
        bone.length = length
        bone.parent = parent
        groups[group].assign(bone)
        return bone

    made = []
    for i, (name, number, parent) in enumerate(zip(skeleton.names, skeleton.ids, skeleton.parents)):
        group = "Body" if number < 26 or number == anim_pose.GROUND else "Fingers" if number < anim_pose.STATE_BONES else "Other"
        made.append(add(name, rest[i], max(lengths[i] / 100.0, 0.025), group, made[parent] if parent >= 0 else None))
    for name, (hand, _) in CONTROLS.items():
        add(name, rest[skeleton.names.index(hand)], 0.12, "Controls", made[0])
    for name, (limb, upper) in JOINTS.items():
        lower = skeleton.names.index(CONTROLS[limb][1])
        add(name, _joint_control(rest[skeleton.names.index(upper)], rest[lower]), 0.06, "Controls", made[0])
    bpy.ops.object.mode_set(mode="OBJECT")
    for bone in rig.pose.bones:
        bone.rotation_mode = "QUATERNION"
    for name, (hand, reach) in CONTROLS.items():
        lower = rig.pose.bones[reach]
        lower.lock_ik_x = lower.lock_ik_y = True      # elbows and knees are hinges
        follow = lower.constraints.new("IK")
        follow.target, follow.subtarget, follow.chain_count = rig, name, 2
        follow.pole_target, follow.pole_subtarget = rig, next(j for j, (limb, _) in JOINTS.items() if limb == name)
        follow.pole_angle = math.pi
        follow.iterations = 500
        turn = rig.pose.bones[hand].constraints.new("COPY_ROTATION")
        turn.target, turn.subtarget = rig, name
    for side in ("LEFT", "RIGHT"):
        # The game works these out, so they are only for the look of the sleeve.
        for name in (f"{side}_FORETWIST", f"{side}_FORETWIST1"):
            twist = rig.pose.bones.get(name)
            if twist is None:
                continue
            if twist.parent.name != f"{side}_FOREARM":
                follow = twist.constraints.new("COPY_ROTATION")
                follow.target, follow.subtarget = rig, f"{side}_FOREARM"
    rig[SKELETON] = json.dumps(dict(
        names=skeleton.names, ids=[int(i) for i in skeleton.ids], parents=[int(p) for p in skeleton.parents],
        quats=skeleton.quats.tolist(), positions=skeleton.positions.tolist(), mission=mission,
        stand=[a[0].tolist() for a in anim_pose.fit(skeleton, person.stand)]))
    if person.parts:
        _add_body(rig, person, mission, collection)
    pose_as(rig, *stand_pose(rig))
    return rig


def _joint_control(upper, lower):
    """Where the control of an elbow or knee is: off the joint, in the plane the limb bends in."""
    out = np.array(upper, float)
    out[..., :3, 3] = lower[..., :3, 3] - upper[..., :3, 0] * JOINT_REACH
    return out


def _add_body(rig, person, mission, collection):
    vertices = np.concatenate([p["positions"] for p in person.parts])[:, (0, 2, 1)] / 100.0
    first = np.cumsum([0] + [len(p["positions"]) for p in person.parts[:-1]])
    triangles = np.concatenate([p["triangles"][:, (0, 2, 1)] + n for p, n in zip(person.parts, first)])
    slots = np.concatenate([np.full(len(p["triangles"]), i) for i, p in enumerate(person.parts)])
    uvs = np.concatenate([p["uvs"] for p in person.parts]) * (1.0, -1.0) + (0.0, 1.0)
    mesh = bpy.data.meshes.new("Person_Body")
    mesh.from_pydata(vertices.tolist(), [], triangles.tolist())
    layer = mesh.uv_layers.new(name="UVMap")
    layer.data.foreach_set("uv", uvs[triangles.reshape(-1)].astype(np.float32).reshape(-1))
    for part in person.parts:
        mesh.materials.append(builder_campaign._make_blender_material_for_tex(mission, part["texture"], person.images, {}))
    mesh.polygons.foreach_set("material_index", slots.astype(np.int32))
    mesh.shade_smooth()
    body = bpy.data.objects.new("Person_Body", mesh)
    body.obm.role = "PERSON"
    body.hide_select = True
    body.parent = rig
    ops_create.link_exclusively(body, collection)
    bones = np.concatenate([p["bones"] for p in person.parts])
    weights = np.concatenate([p["weights"] for p in person.parts])
    for bone in np.unique(bones[weights > 0]):
        group = body.vertex_groups.new(name=person.skeleton.names[bone])
        share = np.where(bones == bone, weights, 0.0).sum(1)
        for vertex in np.nonzero(share)[0]:
            group.add([int(vertex)], float(share[vertex]), "REPLACE")
    body.modifiers.new("Person", "ARMATURE").object = rig


# ---------------------------------------------------------------------------
# Poses and Actions

def stand_pose(rig, frames=1):
    """Bones of a person who stands and does nothing."""
    quats, positions = (np.repeat(np.array(a)[None], frames, 0) for a in json.loads(rig[SKELETON])["stand"])
    quats[:, 0], positions[:, 0] = (0.0, 0.0, 0.0, 1.0), 0.0
    return quats, positions


def _basis(rig, quats, positions):
    """{bone name: (rotations w x y z, locations)} that pose the rig and its controls."""
    _, _, anim_rig = _modules()
    skeleton = _skeleton(rig)
    posed = anim_rig.bones_to_blender(skeleton, quats, positions)
    index = {name: i for i, name in enumerate(skeleton.names)}
    joints = [_joint_control(posed[:, index[upper]], posed[:, index[CONTROLS[limb][1]]]) for limb, upper in JOINTS.values()]
    posed = np.concatenate((posed, np.stack(joints, 1)), 1)
    index.update({control: index[hand] for control, (hand, _) in CONTROLS.items()})
    index.update({control: len(skeleton) + i for i, control in enumerate(JOINTS)})
    out = {}
    for name, i in index.items():
        bone = rig.data.bones[name]
        rest = np.array(bone.matrix_local)
        local = posed[:, i]
        if bone.parent:
            rest = np.linalg.inv(np.array(bone.parent.matrix_local)) @ rest
            local = np.linalg.inv(posed[:, index[bone.parent.name]]) @ local
        basis = np.linalg.inv(rest) @ local
        turns = anim_rig.quaternions(basis)
        flips = np.cumprod(np.concatenate(([1.0], np.where(np.sum(turns[1:] * turns[:-1], -1) < 0, -1.0, 1.0))))
        out[name] = ((turns * flips[:, None])[:, (3, 0, 1, 2)], basis[:, :3, 3])
    return out


def pose_as(rig, quats, positions, frame=0):
    for name, (turns, places) in _basis(rig, quats[frame:frame + 1], positions[frame:frame + 1]).items():
        rig.pose.bones[name].rotation_quaternion, rig.pose.bones[name].location = turns[0], places[0]


def _curves(rig, action):
    """The Action's F-curves for the rig, in any Blender from 4.2 on."""
    if hasattr(action, "fcurves"):
        return action.fcurves
    from bpy_extras import anim_utils
    slot = next((s for s in action.slots if s.target_id_type == "OBJECT"), None) or action.slots.new("OBJECT", rig.name)
    return anim_utils.action_ensure_channelbag_for_slot(action, slot).fcurves


def use_action(rig, action):
    data = rig.animation_data or rig.animation_data_create()
    data.action = action
    if action and hasattr(data, "action_slot") and data.action_slot is None and len(action.slots):
        data.action_slot = action.slots[0]


def _key_poses(rig, action, quats, positions, extra=(), first=1.0):
    """Keys for every frame of the bones a body state moves, the controls and the `extra` bones."""
    _, anim_pose, anim_rig = _modules()
    skeleton = _skeleton(rig)
    curves = _curves(rig, action)
    step = bpy.context.scene.render.fps / bpy.context.scene.render.fps_base / anim_rig.FPS
    times = first + np.arange(len(quats)) * step
    moved = {skeleton.names[skeleton.index[i]] for i in (anim_pose.GROUND, 0, 1, 2, 3, *extra)} | {*CONTROLS, *JOINTS}
    turned = moved | {n for n, i in zip(skeleton.names, skeleton.ids) if i < anim_pose.STATE_BONES}
    for name, (turns, places) in _basis(rig, quats, positions).items():
        tracks = [("rotation_quaternion", turns)] if name in turned and name not in JOINTS else []
        if name in moved:
            tracks.append(("location", places))
        for path, values in tracks:
            for axis in range(values.shape[1]):
                curve = curves.new(f'pose.bones["{name}"].{path}', index=axis)
                curve.keyframe_points.add(len(times))
                curve.keyframe_points.foreach_set("co", np.stack((times, values[:, axis]), -1).astype(np.float32).reshape(-1))
                for point in curve.keyframe_points:
                    point.interpolation = "LINEAR" if len(times) > 1 else "BEZIER"
                    point.handle_left_type = point.handle_right_type = "AUTO_CLAMPED"
                curve.update()


def _new_action(rig, name, body, export):
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    action.obm.export, action.obm.body = export, body
    return action


def import_animation(context, rig, name, person=None):
    """A stock animation, `Hero/Hero#Unlock_Door`, as an Action on the rig. It is a copy to look
    at or start from, and does not go into the mod until `action.obm.export` is set."""
    _, anim_pose, _ = _modules(context)
    person = person or read_person(context, json.loads(rig[SKELETON])["mission"])
    header = person.find(name)
    quats, positions, clip = person.bones_of(header)
    ours, theirs = _skeleton(rig), person.skeleton
    if ours.ids != theirs.ids:
        raise ValueError("The animation comes from another mission than the person")
    upper = not clip.present.intersection(anim_pose.PARTS["torso"][1])
    action = _new_action(rig, name.split("#")[-1], "UPPER" if upper else "WHOLE", False)
    action.obm.blend = header["m_BlendFrames"] / 25.0
    _key_poses(rig, action, quats, positions, [i for i in clip.bones if i in ours.index])
    use_action(rig, action)
    scene = context.scene
    scene.frame_start, scene.frame_end = (round(v) for v in action.frame_range)
    scene.frame_set(scene.frame_start)
    return action


def new_animation(context, rig, name, body="WHOLE"):
    """An Action of the mod that starts with the person standing, keyed on frame 1."""
    action = _new_action(rig, name, body, True)
    _key_poses(rig, action, *stand_pose(rig))
    use_action(rig, action)
    context.scene.frame_set(1)
    return action


# ---------------------------------------------------------------------------
# Export

def _mentioned(rig, action):
    """The bones an Action has curves for."""
    out = set()
    for curve in _curves(rig, action):
        if curve.data_path.startswith('pose.bones["'):
            out.add(curve.data_path.split('"')[1])
    return out


def read_action(context, rig, action):
    """What the file takes of an Action as it plays, constraints included: dict for anim_file.build."""
    anim_file, anim_pose, anim_rig = _modules(context)
    scene, skeleton = context.scene, _skeleton(rig)
    first, last = action.frame_range
    step = scene.render.fps / scene.render.fps_base / anim_rig.FPS
    frames = round((last - first) / step) + 1
    if frames < 2:
        raise ValueError(f"The animation '{action.name}' has no length: key a second pose")
    if not rig.visible_get():
        raise ValueError(f"Show '{rig.name}' to export its animations")
    data = rig.animation_data or rig.animation_data_create()
    before = (data.action, getattr(data, "action_slot", None), data.use_nla, scene.frame_current, scene.frame_subframe)
    pose = {b.name: (b.location.copy(), b.rotation_quaternion.copy(), b.scale.copy()) for b in rig.pose.bones}
    posed = np.empty((frames, len(skeleton), 4, 4))
    try:
        data.use_nla = False
        use_action(rig, action)
        # A bone the Action leaves alone stands, whatever the last one did with it.
        pose_as(rig, *stand_pose(rig))
        for i in range(frames):
            at = first + i * step
            scene.frame_set(int(at // 1), subframe=float(at % 1))
            bones = rig.evaluated_get(context.evaluated_depsgraph_get()).pose.bones
            posed[i] = [bones[name].matrix for name in skeleton.names]
    finally:
        data.use_nla = before[2]
        data.action = before[0]
        if before[0] and before[1]:
            data.action_slot = before[1]
        for name, (place, turn, scale) in pose.items():
            bone = rig.pose.bones[name]
            bone.location, bone.rotation_quaternion, bone.scale = place, turn, scale
        scene.frame_set(before[3], subframe=before[4])
    quats, positions = anim_rig.bones_from_blender(skeleton, posed)
    settings = action.obm
    ground = None
    if settings.body == "WHOLE":
        ground = quats[:, 0].copy(), positions[:, 0].copy()
        if settings.in_place:
            ground = tuple(np.repeat(track[:1], frames, 0) for track in ground)
    named = _mentioned(rig, action)
    extra = [i for n, i in zip(skeleton.names, skeleton.ids) if i > anim_pose.GROUND and n in named]
    clip = anim_pose.clip_from_bones(skeleton, quats, positions, _parts(settings.body), ground, extra)
    return dict(name=anim_file.check_name(settings.file_name or action.name), clip=clip, blend=settings.blend * anim_rig.FPS,
                bone_names=dict(zip(skeleton.ids, skeleton.names)))


def exported_actions():
    return sorted((a for a in bpy.data.actions if a.obm.export), key=lambda a: a.name.casefold())


def write_animations(context, folder, rig=None, actions=None):
    """Write `<name>.anm` for every Action of the mod into the folder. Returns the paths."""
    actions = exported_actions() if actions is None else actions
    if not actions:
        return []
    anim_file, _, _ = _modules(context)
    rig = rig or person_of(context)
    if rig is None:
        raise ValueError("The scene has animations to export but no person to play them. Add a person")
    written = {}
    for action in actions:
        animation = read_action(context, rig, action)
        path = Path(folder) / f"{animation['name']}.anm"
        if path.name.casefold() in written:
            raise ValueError(f"Two animations have the name '{animation['name']}'")
        written[path.name.casefold()] = path
        anim_file.write(path, [animation])
    return list(written.values())


# ---------------------------------------------------------------------------
# Interface

class OBM_ActionSettings(bpy.types.PropertyGroup):
    export: bpy.props.BoolProperty(
        name="Part of the mod", default=False,
        description="Write this animation to the mod's animations folder with every export")
    body: bpy.props.EnumProperty(name="Plays on", items=BODY_ITEMS, default="WHOLE")
    file_name: bpy.props.StringProperty(name="File", description="Name of its file; the Action's name if empty")
    blend: bpy.props.FloatProperty(
        name="Blend in", default=.32, min=0, max=5, subtype="TIME_ABSOLUTE",
        description="Seconds from what the person did before to this animation")
    in_place: bpy.props.BoolProperty(
        name="Stay in place", default=False, description="Leave out the movement of the GROUND bone")


class _Operator:
    bl_options = {"REGISTER", "UNDO"}

    def execute(self, context):
        try:
            text = self.run(context)
        except (KeyError, OSError, RuntimeError, ValueError) as exc:
            self.report({"ERROR"}, str(exc.args[0] if exc.args else exc))
            return {"CANCELLED"}
        self.report({"INFO"}, text)
        return {"FINISHED"}


class OBM_OT_add_person(_Operator, bpy.types.Operator):
    bl_idname = "obm.add_person"
    bl_label = "Add Person"
    bl_description = "Add 47 with the game's skeleton, to look at a mission's animations and make new ones"

    mission: bpy.props.EnumProperty(name="Mission", items=props.MISSION_ITEMS, default="M01",
                                    description="Whose animations to choose from")

    def invoke(self, context, _event):
        return context.window_manager.invoke_props_dialog(self)

    def run(self, context):
        rig = add_person(context, self.mission)
        return f"Added {rig.name}"


_NAMES = []        # Blender does not keep the strings of a computed list alive


def _stock_items(_self, context):
    rig = person_of(context) if context else None
    try:
        names = read_person(context, json.loads(rig[SKELETON])["mission"]).names() if rig else []
    except (OSError, RuntimeError, ValueError):
        names = []
    if [n for n, _, _ in _NAMES] != names:
        _NAMES[:] = [(name, name, "") for name in names]
    return _NAMES


class _OnPerson(_Operator):
    @classmethod
    def poll(cls, context):
        return person_of(context) is not None


class OBM_OT_import_animation(_OnPerson, bpy.types.Operator):
    bl_idname = "obm.import_animation"
    bl_label = "Import Game Animation"
    bl_description = "Copy one of the mission's animations to the person, as a start for a new one"
    bl_property = "animation"

    animation: bpy.props.EnumProperty(name="Animation", items=_stock_items)

    def invoke(self, context, _event):
        context.window_manager.invoke_search_popup(self)
        return {"RUNNING_MODAL"}

    def run(self, context):
        action = import_animation(context, person_of(context), self.animation)
        return f"Imported {action.name}"


class OBM_OT_new_animation(_OnPerson, bpy.types.Operator):
    bl_idname = "obm.new_animation"
    bl_label = "New Animation"
    bl_description = "Start an animation of the mod with the person standing"

    name: bpy.props.StringProperty(name="Name", default="new_animation")
    body: bpy.props.EnumProperty(name="Plays on", items=BODY_ITEMS, default="WHOLE")

    def invoke(self, context, _event):
        return context.window_manager.invoke_props_dialog(self)

    def run(self, context):
        action = new_animation(context, person_of(context), self.name, self.body)
        return f"Pose the person and key it. {action.name} plays as animations/{action.name}.anm"


class OBM_OT_export_animations(_OnPerson, bpy.types.Operator):
    bl_idname = "obm.export_animations"
    bl_label = "Export Animations"
    bl_description = "Write the mod's animations to a folder. Exporting the level writes them too"

    directory: bpy.props.StringProperty(subtype="DIR_PATH")

    def invoke(self, context, _event):
        context.window_manager.fileselect_add(self)
        return {"RUNNING_MODAL"}

    def run(self, context):
        written = write_animations(context, self.directory)
        if not written:
            raise ValueError("No animation is part of the mod. Tick 'Part of the mod' on one")
        return "Wrote " + ", ".join(p.name for p in written)


class OBM_OT_limb_controls(_OnPerson, bpy.types.Operator):
    bl_idname = "obm.limb_controls"
    bl_label = "Hand and Foot Controls"
    bl_description = "Switch between moving hands and feet by their controls and turning the limbs' own bones"

    def run(self, context):
        rig = person_of(context)
        on = not controls_on(rig)
        for hand, reach in CONTROLS.values():
            for constraint in (*rig.pose.bones[hand].constraints, *rig.pose.bones[reach].constraints):
                constraint.mute = not on
        return "Hands and feet follow their controls" if on else "Limbs follow their own bones"


def controls_on(rig):
    return any(not c.mute for _, reach in CONTROLS.values() for c in rig.pose.bones[reach].constraints)


class OBM_PT_animation(bpy.types.Panel):
    bl_label = "Animations"
    bl_idname = "OBM_PT_animation"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"
    bl_options = {"DEFAULT_CLOSED"}

    def draw(self, context):
        layout = self.layout
        rig = person_of(context)
        layout.operator("obm.add_person", icon="OUTLINER_OB_ARMATURE")
        if rig is None:
            return
        layout.operator("obm.import_animation", icon="IMPORT")
        layout.operator("obm.new_animation", icon="ADD")
        layout.operator("obm.limb_controls", icon="CONSTRAINT_BONE", depress=controls_on(rig))
        action = rig.animation_data and rig.animation_data.action
        if action:
            box = layout.box()
            box.label(text=action.name, icon="ACTION")
            box.prop(action.obm, "export")
            box.prop(action.obm, "body")
            if action.obm.body == "WHOLE":
                box.prop(action.obm, "in_place")
            box.prop(action.obm, "blend")
            box.prop(action.obm, "file_name")
        for other in exported_actions():
            layout.label(text=f"animations/{other.obm.file_name or other.name}.anm", icon="CHECKMARK")
        layout.operator("obm.export_animations", icon="EXPORT")


CLASSES = (OBM_ActionSettings, OBM_OT_add_person, OBM_OT_import_animation, OBM_OT_new_animation,
           OBM_OT_export_animations, OBM_OT_limb_controls, OBM_PT_animation)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Action.obm = bpy.props.PointerProperty(type=OBM_ActionSettings)


def unregister():
    del bpy.types.Action.obm
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
    _PEOPLE.clear()
