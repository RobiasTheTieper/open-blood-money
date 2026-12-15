"""Explicit, session-scoped connection to a local Blender playtest."""
from hashlib import sha256
import json
from pathlib import Path
import shutil
import tempfile
import time
import uuid

import bpy
from bpy.app.handlers import persistent
from bpy.props import EnumProperty, StringProperty
from mathutils import Vector

from . import builder_custom as builder, coords, repo_bridge, routines, workflow

INTERACTIVE = {"DOOR", "SWITCH", "CONTAINER", "ELEVATOR", "DEVICE", "ACCIDENT", "CLIMBABLE", "CCTV", "DISGUISE"}
_link = None
_handle = None
_clips = []


def location(obj):
    return [round(x, 3) for x in coords.blender_to_glacier(obj.matrix_world.translation)]


def level_key(scene):
    return builder._sanitize_ident(scene.obm.level_title or "Custom Contract").lower()


def folder(context):
    return repo_bridge.build_root(context) / "live" / level_key(context.scene)


def export_playtest(context, start_override=None):
    context.view_layer.update()
    scene = context.scene
    actors, movers, anchors = [], {}, {}
    for obj in scene.objects:
        if not obj.visible_get():
            continue
        role = obj.obm.role
        if role in routines.ACTORS:
            actors.append(obj)
        elif role in INTERACTIVE:
            anchors[builder._stable_id(obj.name)] = location(obj)
        elif obj.type == "MESH" and role in {"NONE", "MESH"} and obj.name != "OBM_Scale_Agent47":
            if scene.obm.live_scope == "ALL" or (scene.obm.live_scope == "SELECTED" and obj.select_get()):
                movers[obj.name] = location(obj)
    data = dict(token=uuid.uuid4().hex, actors=builder._unique_actor_names(actors),
                movers=movers, anchors=anchors, source=bpy.data.filepath)
    root = folder(context)
    meta = builder.export_level_mod(context, root/"mods"/level_key(scene), start_override, True, live=data)
    (root/"session.json").write_text(json.dumps(data), encoding="utf-8")
    return meta


def scripts(scene):
    values = [scene.obm.custom_lua]
    for obj in scene.objects:
        for text in (obj.obm.actor_lua, obj.obm.use_script):
            if text:
                values.extend((obj.name, text.name, text.as_string()))
    return sha256(json.dumps(values).encode()).digest()


def literal(value):
    from tools.port.editor.mission_logic import lua_table
    return lua_table(value)


def move_command(name, xyz, data):
    key = builder._stable_id(name)
    if name in data["actors"]:
        return f'assert(obm.world.set_pos(obm.mission.actor({literal(data["actors"][name])}), {", ".join(map(str,xyz))}))'
    if key in data["anchors"]:
        return f'assert(obm.world.set_pos(obm.world.ref("Edit_{key}"), {", ".join(map(str,xyz))}))'
    delta = [v-b for v,b in zip(xyz, data["movers"][name])]
    return f'move("{key}", {", ".join(map(str,delta))})'


_MOVE = """
local function move(id,x,y,z)
  for i=1,2048 do
    local r=obm.world.ref("Panel_"..id.."_"..i)
    if not r or r==0 then assert(i>1,"Missing mesh. Reload geometry") break end
    assert(obm.world.set_pos(r,x,y,z))
  end
end
"""

_SAMPLE = """
local result={}
for _,name in ipairs(names) do
  local actor=obm.mission.actor(name)
  if actor then
    local x,y,z=obm.world.get_pos(actor)
    local s=obm.ai.state(actor)
    if x and s then result[name]={x,y,z,s.behaviour,s.state} end
  end
end
return result
"""


class Link:
    def __init__(self, context):
        scene = context.scene
        self.scene_id = scene.as_pointer()
        self.key = level_key(scene)
        self.port = scene.obm.live_port
        self.root = folder(context)
        self.path = self.root/"mods"/self.key/"levels"/self.key/"mission.lua"
        if not scene.obm.live_edit or not (self.root/"session.json").is_file() or not self.path.is_file():
            raise ValueError("Launch this level with Live playtest enabled")
        self.data = json.loads((self.root/"session.json").read_text(encoding="utf-8"))
        if self.data["source"] != bpy.data.filepath:
            raise ValueError("Launch the playtest from this Blender project")
        if uuid.UUID(hex=self.data["token"]).hex != self.data["token"]:
            raise ValueError("Invalid live session")
        self.names = dict(self.data["actors"])
        self.samples, self.last = {}, {}
        for obj in scene.objects:
            if obj.name in self.names:
                self.last[obj.name] = location(obj)
            elif obj.name in self.data["movers"]:
                self.last[obj.name] = self.data["movers"][obj.name]
            elif builder._stable_id(obj.name) in self.data["anchors"]:
                self.last[obj.name] = self.data["anchors"][builder._stable_id(obj.name)]
        self.checkpoint(scene)
        self.player = None
        self.preview = None
        self.retries = 0
        self.camera = False
        self.track = None
        self.props = {}
        self.bookmark = None
        self.snapshot = None
        self.stream = False
        self.next_frame = 0

    def checkpoint(self, scene):
        self.steps = [a["node"] for e in workflow.event_chains(scene) for a in e["actions"] if "node" in a]
        self.last_step = None
        self.texts = scripts(scene)
        self.modified = self.path.stat().st_mtime_ns
        self.changed = None

    def matches(self, context):
        scene = context.scene
        return (scene.as_pointer() == self.scene_id and level_key(scene) == self.key and scene.obm.live_edit
                and self.port == scene.obm.live_port and self.data["source"] == bpy.data.filepath)

    def call(self, body, timeout=4):
        guard = (f'local session=obm.world.ref("Session_{self.data["token"]}")\n'
                 f'assert(obm.level.active()=={literal(self.key)} and session and session~=0,"Launch this live playtest first")\n')
        return workflow.request(self.port, "lua", guard+body, timeout)["results"]

    def sample(self, scene, timeout=4):
        moves = {}
        for name, pos in self.last.items():
            obj = scene.objects.get(name)
            if obj and location(obj) != pos:
                moves[name] = location(obj)
        code = [_MOVE] if moves else []
        for name, pos in moves.items():
            if name in self.props:
                code.append(f'assert(obm.props.set_transform("{self.props[name]}",{",".join(map(str,pos))},0,0,0,1,false))')
            else:
                code.append(move_command(name, pos, self.data))
        code.append("local names="+literal(list(self.names.values()))+_SAMPLE)
        rows = self.call("\n".join(code), timeout)[0] or {}
        self.samples = {name: rows[key] for name,key in self.names.items() if key in rows}
        self.last.update(moves)
        if self.steps:
            result = self.call('return obm.world.get_pos(obm.world.ref("EditorTrace"))', timeout)
            if len(result) >= 2 and result[0] and 1 <= int(result[0]) <= len(self.steps):
                self.last_step = self.steps[int(result[0])-1]
                self.step_value = result[1]

    def reload(self, context, external=False):
        self.call("return true")
        if not external:
            project = builder._build_runtime_project_dict(context)
            project["live"] = self.data
            rooms = [o for o in context.scene.objects if o.visible_get() and o.obm.role == "ROOM"]
            with tempfile.TemporaryDirectory(dir=self.path.parent) as tmp:
                temp = Path(tmp)/"mission.lua"
                builder.write_mission_logic(context, temp, self.key, project, rooms)
                self.preserve_script()
                temp.replace(self.path)
        self.stop_preview()
        self.call("obm.reload()")
        self.checkpoint(context.scene)

    def watch(self, context):
        scene = context.scene
        if not scene.obm.watch_lua:
            return
        current = scripts(scene), self.path.stat().st_mtime_ns
        if current == (self.texts, self.modified):
            self.changed = None
        elif not self.changed or self.changed[0] != current:
            self.changed = (current, time.monotonic())
        elif time.monotonic()-self.changed[1] > .65:
            if current[0] != self.texts and current[1] != self.modified:
                raise ValueError("Lua changed both on disk and in Blender. Resolve the edits before reloading")
            self.reload(context, external=current[1] != self.modified)
            scene.obm.last_status = "Reloaded Lua"

    def preserve_script(self):
        # The playtest folder is disposable, but keep the author's last
        # hand-edited Lua outside it when regenerating from Blender.
        if self.path.is_file():
            shutil.copyfile(self.path, self.root/"previous-mission.lua")

    def rebuild(self, context):
        self.stop_preview()
        pos = self.call("return obm.world.get_pos(obm.world.player().ref)")
        self.preserve_script()
        export_playtest(context, pos)
        new = Link(context)
        if not self.call("return obm.mission.restart()")[0]:
            raise RuntimeError("Could not restart the scene")
        new.player, new.deadline = pos, time.monotonic()+35
        return new

    def tick(self, context):
        if self.player:
            if time.monotonic() > self.deadline:
                raise RuntimeError("Timed out waiting for the refreshed level")
            try:
                status = workflow.request(self.port, "status", timeout=.35)
                if not status.get("gameplay"):
                    return
                if not self.call('return obm.world.set_pos(obm.world.player().ref,'+','.join(map(str,self.player))+')', .35)[0]:
                    return
            except (OSError, RuntimeError, ValueError):
                return
            self.player = None
            context.scene.obm.last_status = "World refreshed at player position"
        self.sample(context.scene, .35)
        self.watch(context)
        if self.track:
            from . import studio
            studio.tick_route(self)
        if self.stream and time.monotonic() >= self.next_frame:
            from . import studio
            studio.show_frame(context, self, refresh=True)
            self.next_frame = time.monotonic()+1

    def actor(self, obj):
        if not obj or obj.name not in self.names:
            raise ValueError("Select an NPC in the active playtest")
        return f'obm.mission.actor({literal(self.names[obj.name])})'

    def pull(self, obj):
        if not obj or obj.name not in self.last:
            raise ValueError("Select a live object first")
        if obj.name in self.props:
            raise ValueError("Revert the mesh preview before pulling its position")
        key = builder._stable_id(obj.name)
        if obj.name in self.names:
            ref = self.actor(obj)
        elif key in self.data["anchors"]:
            ref = f'obm.world.ref("Edit_{key}")'
        else:
            ref = f'obm.world.ref("Panel_{key}_1")'
        xyz = self.call(f"return obm.world.get_pos({ref})")
        if obj.name in self.data["movers"]:
            xyz = [x+b for x,b in zip(xyz, self.data["movers"][obj.name])]
        matrix = obj.matrix_world.copy()
        matrix.translation = coords.glacier_to_blender(xyz)
        obj.matrix_world = matrix
        self.last[obj.name] = [round(x,3) for x in xyz]

    def close(self):
        try:
            from . import studio
            studio.stop_route(self)
            if self.props:
                cmds = [_MOVE]
                for name,identifier in self.props.items():
                    cmds.append(f'obm.props.remove("{identifier}")')
                    cmds.append(move_command(name,self.last[name],self.data))
                self.call("\n".join(cmds),.5)
            if self.camera:
                self.call("obm.camera.clear_override()", .5)
            self.stop_preview()
        except (OSError, RuntimeError, ValueError):
            pass

    def stop_preview(self):
        if self.preview:
            self.call(f'obm.camera.clear_override() obm.ai.release({self.preview}) obm.world.set_pos(obm.world.ref("EditorPreview"),0,0,0)')
            self.preview = None

    def play(self, obj, name):
        self.stop_preview()
        actor = self.actor(obj)
        result = self.call(f'local a={actor} obm.ai.stop(a) local ok,msg=obm.ai.play_anim(a,{literal(name)},'
                           '''{lock=true,loop=true})
                           if ok then
                             obm.world.set_pos(obm.world.ref("EditorPreview"),a,0,0)
                             local x,y,z=obm.world.get_pos(a)
                             local dx,dz=110,230
                             for i=1,4 do
                               if not obm.world.raycast(x,y+100,z,x+dx,y+130,z+dz) then break end
                               dx,dz=dz,-dx
                             end
                             obm.camera.set_override(x+dx,y+130,z+dz,x,y+90,z,1,{render_only=true})
                           end
                           return ok,msg''')
        if not result[0]:
            raise ValueError(result[1] or "Animation unavailable")
        self.preview = actor


def draw():
    import blf
    from bpy_extras.view3d_utils import location_3d_to_region_2d
    context = bpy.context
    if not _link or not _link.matches(context) or not context.region_data:
        return
    blf.size(0, 14)
    blf.color(0, .35, 1, .84, 1)
    for name, row in _link.samples.items():
        p = Vector(coords.glacier_to_blender(row[:3]))
        xy = location_3d_to_region_2d(context.region, context.region_data, p)
        if xy is not None:
            blf.position(0, xy.x, xy.y, 0)
            blf.draw(0, f"• {name}  {row[3]} / {row[4]}")


@persistent
def disconnect(*args):
    global _link
    old, _link = _link, None
    if old:
        old.close()
    if bpy.app.timers.is_registered(poll):
        bpy.app.timers.unregister(poll)


def poll():
    global _link
    context = bpy.context
    if not _link or not _link.matches(context):
        if _link:
            _link.close()
        _link = None
        return None
    try:
        _link.tick(context)
        _link.retries = 0
    except Exception as exc:
        _link.retries += 1
        if _link.retries < 3 and isinstance(exc, OSError):
            return .6
        context.scene.obm.last_status = f"Disconnected · {exc}"
        _link.close()
        _link = None
        return None
    for area in context.screen.areas if context.screen else ():
        if area.type in {"VIEW_3D", "NODE_EDITOR"}:
            area.tag_redraw()
    return .25


def connected(context):
    if not _link or not _link.matches(context) or _link.player:
        raise ValueError("Connect to the live playtest first")
    return _link


class OBM_OT_sync(bpy.types.Operator):
    bl_idname = "obm.sync"
    bl_label = "Live Playtest"
    command: EnumProperty(items=workflow.choices("connect", "disconnect", "pull", "world", "play", "stop"))

    def execute(self, context):
        global _link
        scene = context.scene
        try:
            if self.command == "disconnect":
                disconnect()
            elif self.command == "connect":
                disconnect()
                link = Link(context)
                link.sample(scene)
                _link = link
                bpy.app.timers.register(poll, first_interval=.25)
            else:
                link = connected(context)
                obj = context.active_object
                if self.command == "world":
                    _link = link.rebuild(context)
                elif self.command == "play":
                    link.play(obj, scene.obm.preview_clip)
                elif self.command == "stop":
                    link.stop_preview()
                elif self.command == "pull":
                    link.pull(obj)
                    context.view_layer.update()
            scene.obm.last_status = "Live · "+self.command.title()
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


class OBM_OT_find_animation(bpy.types.Operator):
    bl_idname = "obm.find_animation"
    bl_label = "Search Actor Animations"
    bl_property = "clip"
    clip: EnumProperty(items=lambda self, context: _clips, options={"SKIP_SAVE"})
    node: StringProperty(options={"SKIP_SAVE"})
    phase: StringProperty(options={"SKIP_SAVE"})

    def invoke(self, context, event):
        try:
            link = connected(context)
            obj = context.active_object
            actor = link.actor(obj.obm.station_actor if self.phase else obj)
            names = link.call(f"return obm.ai.anims({actor})")[0]
            _clips[:] = [(n,n,n) for n in names]
            context.window_manager.invoke_search_popup(self)
            return {"RUNNING_MODAL"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}

    def execute(self, context):
        context.scene.obm.preview_clip = self.clip
        if self.phase in {"enter", "idle", "exit"}:
            setattr(context.active_object.obm, "station_" + self.phase, self.clip)
        elif self.node:
            context.space_data.node_tree.nodes[self.node].animation = self.clip
        return {"FINISHED"}


def controls(context, layout):
    row = layout.row(align=True)
    if not _link or not _link.matches(context):
        row.operator("obm.sync", text="Connect Live", icon="LINKED").command = "connect"
        return
    row.operator("obm.sync", text="Disconnect", icon="UNLINKED").command = "disconnect"
    if _link.player:
        layout.label(text="Refreshing geometry and navigation…")
        return
    layout.prop(context.scene.obm, "watch_lua")
    from . import studio
    studio.connected_tools(context, layout, _link)
    layout.operator("obm.sync", text="Reload Geometry & Navigation", icon="FILE_REFRESH").command = "world"
    layout.label(text="Scene resets at player position")
    obj = context.active_object
    if obj and obj.name in _link.last:
        layout.operator("obm.sync", text="Use Live Position").command = "pull"
    if _link.preview:
        layout.operator("obm.sync", text="Release Camera & Actor", icon="PAUSE").command = "stop"
    if obj and obj.name in _link.names:
        box = layout.box()
        box.operator("obm.find_animation", icon="VIEWZOOM")
        box.prop(context.scene.obm, "preview_clip", text="")
        row = box.row(align=True)
        row.operator("obm.sync", text="Play in Game", icon="PLAY").command = "play"



def register():
    global _handle
    for cls in (OBM_OT_sync, OBM_OT_find_animation):
        bpy.utils.register_class(cls)
    bpy.app.handlers.load_pre.append(disconnect)
    _handle = bpy.types.SpaceView3D.draw_handler_add(draw, (), "WINDOW", "POST_PIXEL")


def unregister():
    disconnect()
    bpy.app.handlers.load_pre.remove(disconnect)
    bpy.types.SpaceView3D.draw_handler_remove(_handle, "WINDOW")
    for cls in (OBM_OT_find_animation, OBM_OT_sync):
        bpy.utils.unregister_class(cls)
