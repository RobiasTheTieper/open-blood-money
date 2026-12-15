"""Source prop browser, mission nodes and localhost playtest controls."""
from http.client import HTTPConnection
import json

import bpy
from bpy.props import BoolProperty, EnumProperty, FloatProperty, PointerProperty, StringProperty

from . import builder_custom, coords, ops_create, previews, repo_bridge


# Store references, never extracted mesh data, in a distributed world.
ROLES = {"GUARD": "actor", "WORKER": "actor", "TARGET": "actor", "PICKUP": "pickup", "DISGUISE": "outfit"}


def reference(obj, kind):
    if obj.get("obm_kind") != kind or "obm_geom" not in obj:
        return None
    return dict(kind=kind, mission=obj["obm_source"], name=obj["obm_resource"], geom=obj["obm_geom"])


def placements(scene, movers=None):
    result = []
    for obj in scene.objects:
        if not obj.visible_get():
            continue
        if obj.get("obm_library_drop"):
            raise ValueError(f"Place {obj.name} with the Asset Browser set to Append")
        if obj.get("obm_asset"):
            ref = reference(obj, "prop")
            if not ref:
                raise ValueError(f"Place {obj.name} again to give this older preview a source ID")
            scale = obj.matrix_world.to_scale()
            if min(scale) <= 0 or obj.matrix_world.determinant() <= 0:
                raise ValueError(f"{obj.name} needs positive scale")
            if movers and obj.name in movers:
                ref["mover"] = builder_custom._stable_id(obj.name)
            ref.update(matrix=[list(row) for row in obj.matrix_world], solid=bool(obj.get("obm_solid", True)))
            result.append(ref)
        elif obj.obm.role in ("PICKUP", "DISGUISE"):
            ref = reference(obj, ROLES[obj.obm.role])
            if ref:
                result.append(ref)
    return result


# Blender borrows the enum strings for the duration of a search.
_items = []
_choices = {}


def scan(context, kind="prop"):
    from .props import MISSION_ITEMS
    source = repo_bridge.resolve_iso(context)
    from tools.port.editor import world_catalog
    from tools.port.scene.pc_source import PcInstall
    if not isinstance(source, PcInstall):
        raise ValueError("Select the installed PC game folder in the extension preferences")
    selected = context.scene.obm.asset_mission
    _items.clear()
    _choices.clear()
    for code, title, _ in MISSION_ITEMS:
        if selected not in ("ALL", code):
            continue
        try:
            rows = world_catalog.entries(source, code)[kind]
        except FileNotFoundError:
            if selected != "ALL":
                raise
            continue
        for number, name, _ in sorted(rows, key=lambda row: row[1].casefold()):
            key = f"{code}:{number}"
            _choices[key] = (code, number, name, kind)
            short = name.split("!")[-1] or name
            _items.append((key, f"{short}   ·   {title}   #{number}", name))
    if not _items:
        raise ValueError(f"No {kind} entries in {selected}. Try All missions.")


def remember(obj, code, number, name, kind):
    obj["obm_source"], obj["obm_geom"] = code, number
    obj["obm_resource"], obj["obm_kind"] = name, kind


class OBM_OT_place_asset(bpy.types.Operator):
    bl_idname = "obm.place_asset"
    bl_label = "Search Game Library"
    bl_property = "asset"
    bl_options = {"UNDO"}
    asset: EnumProperty(items=lambda self, context: _items, options={"SKIP_SAVE"})
    new_role: StringProperty(options={"SKIP_SAVE", "HIDDEN"})
    kind: StringProperty(default="prop", options={"SKIP_SAVE", "HIDDEN"})

    def invoke(self, context, event):
        try:
            scan(context, self.kind)
            context.window_manager.invoke_search_popup(self)
            return {"RUNNING_MODAL"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}

    def execute(self, context):
        try:
            code, number, name, kind = _choices[self.asset]
            if kind != self.kind:
                raise ValueError("Search again to select an asset")
            if kind == "prop":
                mesh = previews.preview_mesh(context, code, number, name, kind)
                obj = bpy.data.objects.new(name, mesh)
                obj.location = context.scene.cursor.location
                obj["obm_asset"], obj["obm_solid"] = name, True
                context.collection.objects.link(obj)
                ops_create.select_only(context, obj)
            else:
                obj = context.active_object
                if self.new_role:
                    if ROLES.get(self.new_role) != kind:
                        raise ValueError("Select a matching asset type")
                    obj = ops_create.spawn_entity(self.new_role, name.split("!")[-1], context.scene.cursor.location)
                    ops_create.select_only(context, obj)
                if not obj or ROLES.get(obj.obm.role) != kind:
                    raise ValueError("Select the matching marker first")
                if kind == "pickup":
                    obj.obm.pickup_custom_template = name
                elif kind == "outfit":
                    obj.obm.disguise_custom_outfit = name
            remember(obj, code, number, name, kind)
            if kind != "prop":
                try:
                    previews.refresh(context, obj)
                except (ValueError, KeyError, RuntimeError) as exc:
                    previews.restore_proxy(obj)
                    self.report({"WARNING"}, f"Using marker for {name}: {exc}")
                    return {"FINISHED"}
            self.report({"INFO"}, f"{code} / {name}")
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


class OBM_OT_clear_asset(bpy.types.Operator):
    bl_idname = "obm.clear_asset"
    bl_label = "Reset to local template"
    bl_options = {"UNDO"}

    def execute(self, context):
        obj = context.active_object
        previews.restore_proxy(obj)
        for key in ("obm_kind", "obm_geom", "obm_resource", "obm_source"):
            if key in obj:
                del obj[key]
        if obj.obm.role == "PICKUP":
            obj.obm.pickup_custom_template = "Item_Coin_01"
        elif obj.obm.role == "DISGUISE":
            obj.obm.disguise_custom_outfit = "HitmanTemplate"
        return {"FINISHED"}


def draw_source(layout, context, obj):
    kind = ROLES.get(obj.obm.role)
    if not kind or context.scene.obm.mode != "CUSTOM":
        return False
    box = layout.box()
    box.prop(context.scene.obm, "asset_mission")
    label = {"actor": "Choose Character", "pickup": "Choose Pickup", "outfit": "Choose Outfit"}[kind]
    box.operator("obm.place_asset", text=label, icon="VIEWZOOM").kind = kind
    ref = reference(obj, kind)
    if ref:
        box.label(text=ref["mission"] + " / " + ref["name"].split("!")[-1])
        box.operator("obm.clear_asset", icon="LOOP_BACK")
    return True


class OBM_OT_create_actor_lua(bpy.types.Operator):
    bl_idname = "obm.create_actor_lua"
    bl_label = "Create Actor Lua"
    bl_description = "Copy the current routine into an editable text block. Unlink it to use the nodes or curve again"
    bl_options = {"UNDO"}

    @classmethod
    def poll(cls, context):
        obj = context.active_object
        return obj and ROLES.get(obj.obm.role) == "actor" and not obj.obm.actor_lua

    def execute(self, context):
        obj = context.active_object
        try:
            repo_bridge.ensure_sys_path(context)
            if obj.obm_routine:
                script = builder_custom.actor_scripts([obj], builder_custom._unique_actor_names(
                    [o for o in context.scene.objects if o.visible_get() and ROLES.get(o.obm.role) == "actor"]))[0]["script"]
            else:
                script = builder_custom.curve_script(obj)
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        text = bpy.data.texts.new(f"{obj.name}.lua")
        text.write("-- Runs once at mission start with actor (ref) and mission.\n"
                   "-- Optionally return a function(actor, dt, state) for each awake frame.\n"
                   + (script or "-- Idle. Add your own Lua here.") + "\n")
        obj.obm.actor_lua = text
        for area in context.screen.areas:
            if area.type == "TEXT_EDITOR":
                area.spaces.active.text = text
        self.report({"INFO"}, f"Edit {text.name} in Blender's Text Editor")
        return {"FINISHED"}


class OBM_MissionTree(bpy.types.NodeTree):
    bl_idname = "OBM_MissionTree"
    bl_label = "Blood Money Mission"
    bl_icon = "NODETREE"


class MissionNode:
    @classmethod
    def poll(cls, tree):
        return tree.bl_idname == "OBM_MissionTree"

    def init(self, context):
        self.width = 215
        if self.bl_idname == "OBM_Action":
            self.inputs.new("NodeSocketFloat", "After").hide_value = True
        self.outputs.new("NodeSocketFloat", "Next").link_limit = 1


def choices(*names):
    return [(v, v.replace("_", " ").title(), "") for v in names]


class OBM_Event(MissionNode, bpy.types.Node):
    bl_idname = "OBM_Event"
    bl_label = "Mission Event"
    event: EnumProperty(items=choices("start", "time", "enter_room", "body_found", "target_killed", "all_targets_killed","use"))
    seconds: FloatProperty(name="Seconds", default=10, min=0)
    room: PointerProperty(type=bpy.types.Object)
    once: BoolProperty(name="First entry only", default=True)

    def draw_buttons(self, context, layout):
        layout.prop(self, "event", text="")
        if self.event == "use":
            layout.prop(self,"room",text="Interactable")
        if self.event == "enter_room":
            layout.prop(self, "room", text="Room")
            layout.prop(self, "once")
        if self.event == "time":
            layout.prop(self, "seconds")


class OBM_Branch(MissionNode, bpy.types.Node):
    bl_idname = "OBM_Branch"
    bl_label = "Mission Condition"
    test: EnumProperty(items=choices("flag", "inventory", "counter_at_least"))
    value: StringProperty(name="Name")
    threshold: bpy.props.IntProperty(name="At least", default=1)

    def init(self, context):
        self.width = 215
        self.inputs.new("NodeSocketFloat","After").hide_value = True
        for label in ("True","False"):
            self.outputs.new("NodeSocketFloat",label).link_limit = 1

    def draw_buttons(self, context, layout):
        layout.prop(self,"test",text="")
        layout.prop(self,"value",text="Item" if self.test=="inventory" else "Name")
        if self.test=="counter_at_least":
            layout.prop(self,"threshold")
        trace_node(self, layout)


def trace_node(node, layout):
    from . import live
    link = live._link
    if link and getattr(link, "last_step", None) == node.name:
        layout.label(text=f"Last run · {link.step_value:g}", icon="PLAY")


class OBM_Action(MissionNode, bpy.types.Node):
    bl_idname = "OBM_Action"
    bl_label = "Mission Action"
    kind: EnumProperty(items=choices("text", "warning", "flag", "require", "move", "patrol", "stop_patrol",
                                     "animation", "objective", "fail", "wait", "add", "clear_flag", "dialogue", "door", "signal"))
    amount: FloatProperty(name="Amount", default=1)
    duration: FloatProperty(name="Seconds", default=3, min=.05, max=3600)
    operation: EnumProperty(items=choices("open", "close", "lock", "unlock"))
    value: StringProperty(name="Value")
    actor: PointerProperty(type=bpy.types.Object)
    destination: PointerProperty(type=bpy.types.Object)
    run: BoolProperty(name="Run")
    wait: FloatProperty(name="Wait per stop", default=1.5, min=0, max=300)

    def draw_buttons(self, context, layout):
        layout.prop(self, "kind", text="")
        trace_node(self, layout)
        if self.kind == "door":
            layout.prop(self,"destination",text="Door")
            layout.prop(self,"operation",text="")
        elif self.kind == "wait":
            layout.prop(self,"duration")
        elif self.kind in {"add","clear_flag","signal"}:
            layout.prop(self,"value",text="Name")
            if self.kind == "add":
                layout.prop(self,"amount")
        elif self.kind == "dialogue":
            layout.prop(self,"actor",text="Speaker")
            layout.prop(self,"value",text="Line")
            layout.prop(self,"duration")
        elif self.kind in ("move", "patrol", "stop_patrol", "animation"):
            layout.prop(self, "actor", text="NPC")
            if self.kind in ("move", "patrol"):
                layout.prop(self, "destination", text="Curve" if self.kind == "patrol" else "To")
                layout.prop(self, "run")
            if self.kind == "patrol":
                layout.prop(self, "wait")
            if self.kind == "animation":
                layout.prop(self, "value", text="Animation")
        else:
            title = {"flag": "Set flag", "require": "Require flag", "objective": "Objective #", "fail": "Reason"}
            layout.prop(self, "value", text=title.get(self.kind, "Text"))


def event_chains(scene):
    tree = scene.obm_mission
    if not tree:
        return []
    actors = builder_custom._unique_actor_names([o for o in scene.objects if o.visible_get() and
                                                 o.obm.role in ("GUARD", "WORKER", "TARGET")])
    result, visited = [], set()
    def chain(socket, depth=0):
        if depth > 24:
            raise ValueError("Mission conditions exceed 24 nested branches")
        actions = []
        while socket.links:
            node = socket.links[0].to_node
            if node.bl_idname not in {"OBM_Action","OBM_Branch"} or node.name in visited:
                raise ValueError("Each mission action needs a single incoming path without cycles")
            visited.add(node.name)
            if node.bl_idname == "OBM_Branch":
                if not node.value.strip() or not any(out.links for out in node.outputs):
                    raise ValueError(f"{node.name} needs a name and a connected output")
                actions.append(dict(kind="branch", test=node.test, threshold=node.threshold, value=node.value, node=node.name))
                actions.extend(chain(node.outputs[0],depth+1))
                actions.append(dict(kind="otherwise"))
                actions.extend(chain(node.outputs[1],depth+1))
                actions.append(dict(kind="end_branch"))
                break
            action = dict(kind=node.kind, value=node.value, node=node.name)
            if node.kind == "door":
                if not node.destination or node.destination.obm.role != "DOOR" or not node.destination.visible_get():
                    raise ValueError(f"{node.name} needs a door")
                action.update(value=builder_custom._stable_id(node.destination.name), operation=node.operation)
            elif node.kind == "wait":
                action["seconds"] = node.duration
            elif node.kind == "dialogue":
                if not node.actor or node.actor.name not in actors or not node.value.strip():
                    raise ValueError(f"{node.name} needs a speaker and a line")
                action.update(speaker=node.actor.name, seconds=node.duration)
            elif node.kind == "add":
                if not node.value.strip():
                    raise ValueError(f"{node.name} needs a counter name")
                action["amount"] = node.amount
            elif node.kind in ("move", "patrol", "stop_patrol", "animation"):
                if not node.actor or node.actor.name not in actors:
                    raise ValueError(f"{node.name} needs a visible NPC")
                action.update(value=actors[node.actor.name], run=node.run)
                dest = node.destination
                if node.kind == "move":
                    if not dest:
                        raise ValueError(f"{node.name} needs a destination")
                    action["point"] = coords.blender_to_glacier(dest.matrix_world.translation)
                if node.kind == "patrol":
                    if not dest or dest.type != "CURVE" or not dest.data.splines:
                        raise ValueError(f"{node.name} needs a patrol curve")
                    spline = dest.data.splines[0]
                    points = spline.bezier_points if spline.type == "BEZIER" else spline.points
                    action["points"] = []
                    for point in points:
                        pos = dest.matrix_world @ point.co.to_3d()
                        if dest == node.actor.obm.patrol_curve:
                            pos.z -= .08  # ops_create lifts patrol curves for visibility
                        x, y, z = coords.blender_to_glacier(pos)
                        action["points"].append(dict(x=x, y=y, z=z, wait=node.wait))
                if node.kind == "animation":
                    if not node.value:
                        raise ValueError(f"{node.name} needs an animation name")
                    action["animation"] = node.value
            elif not node.value:
                raise ValueError(f"{node.name} needs a value")
            actions.append(action)
            socket = node.outputs[0]
        return actions

    for node in tree.nodes:
        if node.bl_idname != "OBM_Event":
            continue
        event = dict(event=node.event, seconds=node.seconds, once=node.once, actions=chain(node.outputs[0]))
        if node.event == "enter_room":
            if not node.room or node.room.obm.role != "ROOM" or not node.room.visible_get():
                raise ValueError(f"{node.name} needs a visible room")
            event["room"] = builder_custom._room_stem(node.room)
        if node.event == "use":
            obj = node.room
            if not obj or obj.obm.role not in {"DOOR","SWITCH","CONTAINER","ELEVATOR"} or not obj.visible_get():
                raise ValueError(f"{node.name} needs a visible door, switch, container or lift")
            event["object"] = builder_custom._stable_id(obj.name)
        if not event["actions"]:
            raise ValueError("Connect an action to each mission event")
        result.append(event)
    if any(n.bl_idname in {"OBM_Action","OBM_Branch"} and n.name not in visited for n in tree.nodes):
        raise ValueError("An action is disconnected or part of a cycle")
    return result


class OBM_OT_edit_mission(bpy.types.Operator):
    bl_idname = "obm.edit_mission"
    bl_label = "Edit Mission Graph"

    def execute(self, context):
        scene = context.scene
        if not scene.obm_mission:
            tree = bpy.data.node_groups.new("Mission", "OBM_MissionTree")
            scene.obm_mission = tree
            event, action = tree.nodes.new("OBM_Event"), tree.nodes.new("OBM_Action")
            action.location.x = 300
            action.value = scene.obm.level_title
            tree.links.new(event.outputs[0], action.inputs[0])
        if context.area:
            context.area.type = "NODE_EDITOR"
            context.area.ui_type = "OBM_MissionTree"
            context.area.spaces.active.node_tree = scene.obm_mission
        return {"FINISHED"}


def add_nodes(self, context):
    if getattr(context.space_data, "tree_type", "") == "OBM_MissionTree":
        for cls in (OBM_Event, OBM_Action, OBM_Branch):
            op = self.layout.operator("node.add_node", text=cls.bl_label)
            op.type = cls.bl_idname
            op.use_transform = True


def request(port, endpoint, code=None, timeout=4):
    connection = HTTPConnection("127.0.0.1", port, timeout=timeout)
    try:
        connection.request("POST", "/" + endpoint, code.encode() if code else None)
        data = json.loads(connection.getresponse().read())
        if not data["ok"]:
            raise RuntimeError(data.get("error", "Playtest request failed"))
        return data
    finally:
        connection.close()


class OBM_OT_live(bpy.types.Operator):
    bl_idname = "obm.live"
    bl_label = "Control Playtest"
    command: EnumProperty(items=choices("status", "pull", "jump", "reload", "pause", "resume"))

    def execute(self, context):
        scene = context.scene
        port = scene.obm.live_port
        try:
            status = request(port, "status")
            if not status.get("gameplay"):
                raise ValueError("Wait for the mission to load")
            if self.command == "pull":
                xyz = request(port, "lua", "return obm.world.get_pos(obm.world.player().ref)")["results"]
                scene.cursor.location = coords.glacier_to_blender(xyz)
            elif self.command == "jump":
                xyz = ", ".join(map(str, coords.blender_to_glacier(scene.cursor.location)))
                request(port, "lua", f"return obm.world.set_pos(obm.world.player().ref, {xyz})")
            elif self.command in ("pause", "resume"):
                request(port, self.command)
            elif self.command == "reload":
                from . import live
                live.connected(context).reload(context)
            scene.obm.last_status = f"{status['scene']} at frame {status['frame']}"
            self.report({"INFO"}, scene.obm.last_status)
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


class OBM_PT_workflow(bpy.types.Panel):
    bl_label = "Mission & Playtest"
    bl_idname = "OBM_PT_workflow"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"

    @classmethod
    def poll(cls, context):
        return context.scene.obm.mode == "CUSTOM"

    def draw(self, context):
        layout = self.layout
        settings = context.scene.obm
        layout.operator("obm.edit_mission", icon="NODETREE")
        from . import studio
        studio.tools(context, layout)
        layout.prop(settings, "live_edit")
        if settings.live_edit:
            from . import live
            layout.prop(settings, "live_port")
            layout.prop(settings, "live_scope")
            live.controls(context, layout)
            for actions in ((("status", "Status"), ("reload", "Reload Logic")),
                            (("pause", "Pause"), ("resume", "Resume")),
                            (("pull", "Cursor to Player"), ("jump", "Player to Cursor"))):
                row = layout.row(align=True)
                for key, title in actions:
                    row.operator("obm.live", text=title).command = key


CLASSES = (OBM_MissionTree, OBM_Event, OBM_Action, OBM_Branch, OBM_OT_edit_mission, OBM_OT_place_asset, OBM_OT_clear_asset, OBM_OT_create_actor_lua, OBM_OT_live, OBM_PT_workflow)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Scene.obm_mission = PointerProperty(type=OBM_MissionTree)
    bpy.types.NODE_MT_add.append(add_nodes)


def unregister():
    _choices.clear()
    _items.clear()
    bpy.types.NODE_MT_add.remove(add_nodes)
    del bpy.types.Scene.obm_mission
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
