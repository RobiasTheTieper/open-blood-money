"""Actor node graphs compile to ordinary mission Lua."""
import json
import math

import bpy
from bpy.props import BoolProperty, EnumProperty, FloatProperty, PointerProperty, StringProperty
from mathutils import Vector

from . import coords, ops_create, workflow

ACTORS = {"GUARD", "WORKER", "TARGET"}


class OBM_RoutineTree(bpy.types.NodeTree):
    bl_idname = "OBM_RoutineTree"
    bl_label = "Blood Money NPC Routine"
    bl_icon = "ARMATURE_DATA"


class OBM_RoutineStart(bpy.types.Node):
    bl_idname = "OBM_RoutineStart"
    bl_label = "Start Routine"
    repeat: BoolProperty(name="Loop", default=True)
    interrupt: EnumProperty(name="On alert", items=workflow.choices("pause","restart","stop","continue"))

    @classmethod
    def poll(cls, tree):
        return tree.bl_idname == "OBM_RoutineTree"

    def init(self, context):
        self.outputs.new("NodeSocketFloat", "Next").link_limit = 1

    def draw_buttons(self, context, layout):
        layout.prop(self, "repeat")
        layout.prop(self, "interrupt")


class OBM_RoutineStep(bpy.types.Node):
    bl_idname = "OBM_RoutineStep"
    bl_label = "Routine Step"
    kind: EnumProperty(items=workflow.choices("visit", "wait", "animation", "say", "signal", "await", "meet", "at_time", "use_object"))
    participants: bpy.props.IntProperty(name="People", default=2, min=2, max=64)
    timeout: FloatProperty(name="Timeout (s)", default=45, min=1, max=600)
    distance: FloatProperty(name="Talk within", default=4, min=.5, max=15, subtype="DISTANCE")
    target: PointerProperty(type=bpy.types.Object)
    seconds: FloatProperty(name="Seconds", default=3, min=.2, max=3600)
    radius: FloatProperty(name="Arrival", default=.4, min=.1, max=5, subtype="DISTANCE")
    run: BoolProperty(name="Run")
    animation: StringProperty(name="Animation")
    line: StringProperty(name="Line")
    channel: StringProperty(name="Signal")

    @classmethod
    def poll(cls, tree):
        return tree.bl_idname == "OBM_RoutineTree"

    def init(self, context):
        self.width = 230
        self.inputs.new("NodeSocketFloat", "After").hide_value = True
        self.outputs.new("NodeSocketFloat", "Next").link_limit = 1

    def draw_buttons(self, context, layout):
        layout.prop(self, "kind", text="")
        if self.kind == "use_object":
            layout.prop(self, "target", text="Station")
            layout.prop(self, "run")
            layout.prop(self, "seconds", text="Use for (s)")
            layout.prop(self, "timeout", text="Wait up to (s)")
            return
        if self.kind == "visit":
            layout.prop(self, "target", text="Station")
            layout.prop(self, "radius")
            layout.prop(self, "run")
        if self.kind in {"visit", "animation"}:
            layout.prop(self, "animation")
            if context.scene.obm.live_edit:
                op = layout.operator("obm.find_animation", text="Choose from Playtest", icon="VIEWZOOM")
                op.node = self.name
        if self.kind == "say":
            layout.prop(self, "target", text="Listener")
            layout.prop(self, "line")
            layout.prop(self, "distance")
            layout.prop(self, "timeout")
        if self.kind in {"signal", "await", "meet"}:
            layout.prop(self, "channel")
            if self.kind == "meet":
                layout.prop(self,"participants")
                layout.prop(self,"timeout")
        else:
            layout.prop(self, "seconds",text="Mission second" if self.kind=="at_time" else "Seconds")


def compile_graph(obj, names):
    from tools.port.editor.mission_logic import lua_table
    tree = obj.obm_routine
    roots = [n for n in tree.nodes if n.bl_idname == "OBM_RoutineStart"]
    if len(roots) != 1:
        raise ValueError(f"{obj.name} needs one routine start")
    node = roots[0]
    seen, steps = set(), []
    while node.outputs[0].links:
        node = node.outputs[0].links[0].to_node
        if node in seen or node.bl_idname != "OBM_RoutineStep":
            raise ValueError(f"{obj.name} needs a linear chain of steps. Use Loop on Start")
        seen.add(node)
        step = dict(kind=node.kind)
        if node.kind == "use_object":
            target = node.target
            if (not target or target.obm.role != "STATION" or target.obm.station_preset == "point"
                    or target.name not in bpy.context.scene.objects or not target.visible_get()):
                raise ValueError(f"{obj.name} needs a visible station with an activity for {node.name}")
            step.update(object=target.name, timeout=node.timeout, run=node.run)
        if node.kind == "visit":
            target = node.target
            if not target or target.obm.role != "STATION" or target.name not in bpy.context.scene.objects:
                raise ValueError(f"{obj.name} needs an interaction point for {node.name}")
            x, y, z = coords.blender_to_glacier(target.matrix_world.translation)
            forward = target.matrix_world.to_quaternion() @ Vector((0, 1, 0))
            step.update(x=x, y=y, z=z, radius=node.radius*100, run=node.run,
                        yaw=math.degrees(math.atan2(forward.x, forward.y)))
        if node.kind == "say":
            if not node.target or node.target == obj or node.target.name not in names or not node.line.strip():
                raise ValueError(f"{obj.name} needs another actor and a line for {node.name}")
            step.update(partner=names[node.target.name], speaker=obj.name, line=node.line,
                        distance=node.distance*100, timeout=node.timeout)
        if node.kind in {"visit", "animation"} and node.animation.strip():
            step["animation"] = node.animation.strip()
        elif node.kind == "animation":
            raise ValueError(f"{obj.name} needs an animation for {node.name}")
        if node.kind in {"signal", "await", "meet"}:
            if not node.channel.strip():
                raise ValueError(f"{obj.name} needs a signal name for {node.name}")
            step["key"] = node.channel.strip()
            if node.kind=="meet":
                step.update(participants=node.participants, timeout=node.timeout)
        else:
            step["seconds"] = node.seconds
        steps.append(step)
    if not steps or len(seen) != sum(n.bl_idname == "OBM_RoutineStep" for n in tree.nodes):
        raise ValueError(f"Connect every step in {obj.name}'s routine")
    return f"return routine({lua_table(steps)}, {lua_table(roots[0].repeat)}, {lua_table(roots[0].interrupt)})"


class OBM_OT_routine(bpy.types.Operator):
    bl_idname = "obm.routine"
    bl_label = "Edit Routine Nodes"
    bl_options = {"UNDO"}

    @classmethod
    def poll(cls, context):
        obj = context.active_object
        return obj and obj.obm.role in ACTORS and not obj.obm.actor_lua

    def execute(self, context):
        obj = context.active_object
        if not obj.obm_routine:
            tree = bpy.data.node_groups.new(obj.name+" Routine", "OBM_RoutineTree")
            obj.obm_routine = tree
            start = tree.nodes.new("OBM_RoutineStart")
            step = tree.nodes.new("OBM_RoutineStep")
            step.kind = "wait"
            step.location.x = 205
            tree.links.new(start.outputs[0], step.inputs[0])
        if context.area:
            context.area.type = "NODE_EDITOR"
            context.area.ui_type = "OBM_RoutineTree"
            context.area.spaces.active.node_tree = obj.obm_routine
        return {"FINISHED"}


class OBM_OT_station(bpy.types.Operator):
    bl_idname = "obm.station"
    bl_label = "Add Interaction Point"
    bl_description = "At the cursor, facing local +Y. Attach to the selected chair, desk or other prop"
    bl_options = {"UNDO"}
    kind: EnumProperty(items=workflow.choices("chair", "desk", "point"))

    def execute(self, context):
        parent = context.active_object
        obj = bpy.data.objects.new(self.kind.title()+" Station", None)
        context.collection.objects.link(obj)
        obj.obm.role = "STATION"
        obj.obm.station_preset = self.kind
        obj.empty_display_type, obj.empty_display_size = "ARROWS", .55
        obj.location = context.scene.cursor.location
        obj.show_name = True
        if parent and parent.select_get() and parent.obm.role in {"MESH", "NONE"}:
            obj.parent = parent
            obj.matrix_parent_inverse = parent.matrix_world.inverted_safe()
            d = parent.matrix_world.translation - obj.location
            if d.xy.length > .01:
                obj.rotation_euler.z = math.atan2(-d.x, d.y)
        ops_create.select_only(context, obj)
        return {"FINISHED"}


def permissions(scene):
    result = {"HitmanTemplate": "Suit"}
    for obj in scene.objects:
        if obj.obm.role == "DISGUISE" and obj.visible_get():
            key = obj.obm.disguise_custom_outfit.strip() or obj.obm.disguise_outfit or "Clothbundles!HMAS_ChileanGuard_01"
            result[key] = obj.name
    return result


class OBM_OT_permission(bpy.types.Operator):
    bl_idname = "obm.permission"
    bl_label = "Toggle Room Permission"
    bl_options = {"UNDO"}
    outfit: StringProperty()

    def execute(self, context):
        settings = context.active_object.obm
        allowed = set(json.loads(settings.allowed_outfits))
        allowed.symmetric_difference_update([self.outfit])
        settings.allowed_outfits = json.dumps(sorted(allowed))
        return {"FINISHED"}


def draw_permissions(context, layout, settings):
    layout.prop(context.scene.obm, "show_zones")
    if settings.room_zone == "Public":
        return
    layout.prop(settings, "custom_access")
    if settings.custom_access:
        allowed = set(json.loads(settings.allowed_outfits))
        outfits = permissions(context.scene)
        for key in sorted(allowed - outfits.keys()):
            outfits[key] = key
        for key, name in outfits.items():
            icon = "CHECKBOX_HLT" if key in allowed else "CHECKBOX_DEHLT"
            layout.operator("obm.permission", text=name, icon=icon, emboss=False).outfit = key


def draw_zones(context, shader, batch):
    colors = {"Staff": (.95,.72,.05), "Guarded": (1,.38,.04),
              "Restricted": (1,.08,.08), "Forbidden": (.8,.06,1)}
    for obj in context.visible_objects:
        if obj.obm.role != "ROOM" or obj.obm.room_zone not in colors:
            continue
        verts = [obj.matrix_world @ Vector(v) for v in obj.bound_box]
        shader.bind()
        rgb = colors[obj.obm.room_zone]
        shader.uniform_float("color", (*rgb,.11))
        batch(shader, "TRIS", {"pos": verts}, indices=[(0,3,7),(0,7,4),(1,2,6),(1,6,5)]).draw(shader)
        shader.uniform_float("color", (*rgb,.95))
        batch(shader, "LINES", {"pos": verts}, indices=[(i,i+4) for i in range(4)] +
              [(i+k,(i+1)%4+k) for k in (0,4) for i in range(4)]).draw(shader)


def menu(self, context):
    if getattr(context.space_data, "tree_type", "") == "OBM_RoutineTree":
        for cls in (OBM_RoutineStep, OBM_RoutineStart):
            op = self.layout.operator("node.add_node", text=cls.bl_label)
            op.type, op.use_transform = cls.bl_idname, True


_CLASSES = (OBM_RoutineTree, OBM_RoutineStart, OBM_RoutineStep, OBM_OT_routine, OBM_OT_station, OBM_OT_permission)


def register():
    for cls in _CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Object.obm_routine = PointerProperty(type=OBM_RoutineTree, name="Routine")
    bpy.types.NODE_MT_add.append(menu)


def unregister():
    bpy.types.NODE_MT_add.remove(menu)
    del bpy.types.Object.obm_routine
    for cls in reversed(_CLASSES):
        bpy.utils.unregister_class(cls)
