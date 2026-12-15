"""Blender-side material baking, environment tools and playtest controls."""
import json
import time
from contextlib import contextmanager

import bpy
import numpy as np
from mathutils import Vector

from . import builder_custom as builder, coords, lighting, live, ops_create, workflow


def select(context, obj):
    for other in context.selected_objects:
        other.select_set(False)
    obj.select_set(True)
    context.view_layer.objects.active = obj


def material(name):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    return mat


@contextmanager
def reflection_view(scene,obj):
    """Include view-dependent glossy and transmitted light from an authored vantage point."""
    probe = obj.obm.reflection_probe
    if not probe:
        yield
        return
    old_camera, previous = scene.camera, scene.render.bake.view_from
    data = bpy.data.cameras.new("OBM Bake View")
    camera = bpy.data.objects.new("OBM Bake View",data)
    try:
        scene.collection.objects.link(camera)
        camera.location = probe.matrix_world.translation
        center = obj.matrix_world @ (sum(map(Vector,obj.bound_box), Vector())/8)
        camera.rotation_euler = (center-camera.location).to_track_quat("-Z","Y").to_euler()
        scene.camera = camera
        scene.render.bake.view_from = "ACTIVE_CAMERA"
        yield
    finally:
        scene.render.bake.view_from = previous
        scene.camera = old_camera
        bpy.data.objects.remove(camera,do_unlink=True)
        bpy.data.cameras.remove(data)


def bake_map(context, obj):
    """Bake into a private mesh so that undo, restore and failures preserve source UVs."""
    geometry = set(lighting.surfaces(context))
    if obj not in geometry or obj.obm.source_mesh or obj.hide_render:
        raise ValueError("Select visible static scenery without an existing texture bake")
    if obj.modifiers or obj.data.shape_keys or any(slot.link != "DATA" for slot in obj.material_slots):
        raise ValueError("Make a static copy with applied modifiers and mesh-linked materials first")
    source = obj.data
    if any(m and m.get("obm_preview") for m in source.materials):
        raise ValueError("Game surface references use vertex lighting. Choose an original material for texture baking")
    mesh = source.copy()
    size = int(context.scene.obm.map_size)
    margin = max(3, size//128)
    image = bpy.data.images.new("Light · "+obj.name, size, size, alpha=False)
    temporary = []
    obj.obm.source_mesh = source
    obj.data = mesh
    try:
        with lighting.bake_setup(context, [obj], geometry), reflection_view(context.scene,obj):
            if not mesh.materials:
                mesh.materials.append(None)
            for i, original in enumerate(source.materials or [None]):
                mat = original.copy() if original else material("Bake source")
                temporary.append(mat)
                if not mat.node_tree:
                    mat.use_nodes = True
                    mat.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = mat.diffuse_color
                mesh.materials[i] = mat
                nodes = mat.node_tree.nodes
                target = nodes.new("ShaderNodeTexImage")
                target.image = image
                nodes.active = target
            uv = mesh.uv_layers.new(name="OBM Lightmap", do_init=False)
            if not uv:
                raise ValueError("No UV slot available")
            mesh.uv_layers.active = uv
            uv_name = uv.name
            bpy.ops.object.mode_set(mode="EDIT")
            try:
                bpy.ops.mesh.select_all(action="SELECT")
                bpy.ops.uv.smart_project(island_margin=margin/size, margin_method="FRACTION")
            finally:
                bpy.ops.object.mode_set(mode="OBJECT")
            result = bpy.ops.object.bake(type="COMBINED", uv_layer=uv_name, target="IMAGE_TEXTURES",
                                         use_selected_to_active=False, use_clear=True, margin=margin,
                                         pass_filter={"DIRECT","INDIRECT","COLOR","DIFFUSE","GLOSSY","TRANSMISSION","EMIT"})
            if "FINISHED" not in result:
                raise ValueError("Cycles cancelled the texture bake")
        pixels = np.empty(size*size*4, dtype=np.float32)
        image.pixels.foreach_get(pixels)
        if pixels.reshape(-1,4)[:,:3].max() < .01:
            raise ValueError("Texture came out black. Check static lights, normals and UVs")
        image.pack()
        mat = material("Baked · "+obj.name)
        tree = mat.node_tree
        tex = tree.nodes.new("ShaderNodeTexImage")
        tex.image = image
        tex.location.x = -550
        tree.links.new(tex.outputs["Color"], tree.nodes.get("Principled BSDF").inputs["Base Color"])
        mesh.materials.clear()
        mesh.materials.append(mat)
        for layer in list(mesh.uv_layers)[::-1]:
            if layer.name != uv_name:
                mesh.uv_layers.remove(layer)
        mesh.uv_layers[0].active_render = True
        colors = mesh.color_attributes
        if lighting.LAYER in colors:
            colors.remove(colors[lighting.LAYER])
        white = colors.new(name=lighting.LAYER, type="BYTE_COLOR", domain="CORNER")
        white.data.foreach_set("color", np.ones(len(white.data)*4, dtype=np.float32))
        mesh.update()
        obj["obm_bake_pose"] = lighting.pose(obj)
    except Exception:
        obj.data = source
        obj.obm.source_mesh = None
        bpy.data.meshes.remove(mesh)
        bpy.data.images.remove(image)
        raise
    finally:
        for mat in temporary:
            if not mat.users:
                bpy.data.materials.remove(mat)


class OBM_OT_texture_bake(bpy.types.Operator):
    bl_idname = "obm.texture_bake"
    bl_label = "Bake Active to Texture"
    bl_description = "Unwrap and bake light, colour and static reflections on opaque scenery. Wait for Cycles to finish"
    bl_options = {"REGISTER","UNDO"}

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and context.active_object and not bpy.app.is_job_running("OBJECT_BAKE")

    def execute(self, context):
        try:
            bake_map(context, context.active_object)
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        return {"FINISHED"}


class OBM_OT_restore_materials(bpy.types.Operator):
    bl_idname = "obm.restore_materials"
    bl_label = "Restore Pre-bake Mesh"
    bl_description = "Replace this baked mesh with the original geometry, materials and UVs"
    bl_options = {"REGISTER","UNDO"}

    def execute(self, context):
        obj = context.active_object
        if not obj or not obj.obm.source_mesh or context.mode != "OBJECT":
            return {"CANCELLED"}
        obj.data = obj.obm.source_mesh
        obj.obm.source_mesh = None
        if "obm_bake_pose" in obj:
            del obj["obm_bake_pose"]
        return {"FINISHED"}


class OBM_OT_room_sound(bpy.types.Operator):
    bl_idname = "obm.room_sound"
    bl_label = "Add Room Ambience"
    bl_options = {"REGISTER","UNDO"}

    def execute(self, context):
        room = context.active_object
        if not room or room.obm.role != "ROOM":
            return {"CANCELLED"}
        pos = room.matrix_world @ (sum(map(Vector, room.bound_box), Vector())/8)
        obj = ops_create.spawn_entity("SOUND", "Ambient_"+room.name, pos)
        obj.obm.sound_ambient = True
        obj.obm.sound_range = max(room.dimensions)/2
        select(context, obj)
        return {"FINISHED"}


class OBM_OT_add_probe(bpy.types.Operator):
    bl_idname = "obm.add_probe"
    bl_label = "Add Light Probe at Cursor"
    bl_options = {"REGISTER","UNDO"}
    kind: bpy.props.EnumProperty(name="Type", items=[
        ("bounce","Character fill","Sample nearby baked corners into a dynamic fill light"),
        ("reflection","Reflection viewpoint","Place at eye height and assign to glass or wet surfaces before texture baking")])

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        p = context.scene.cursor.location.copy()
        if self.kind == "reflection":
            data = bpy.data.lightprobes.new("Reflection", "SPHERE")
            obj = bpy.data.objects.new("Reflection", data)
            context.collection.objects.link(obj)
            obj.location = p
        else:
            samples = []
            for other in lighting.surfaces(context):
                if not lighting.has_bake(other) or other.obm.source_mesh:
                    continue
                mesh = other.data
                color = mesh.color_attributes[lighting.LAYER]
                for i in range(0,len(mesh.loops),max(1,len(mesh.loops)//128)):
                    co = other.matrix_world @ mesh.vertices[mesh.loops[i].vertex_index].co
                    if (p-co).length < 5:
                        samples.append(color.data[i].color[:3])
            if not samples:
                self.report({"WARNING"}, "Bake some vertex lighting within five metres first")
                return {"CANCELLED"}
            obj = ops_create.spawn_entity("LIGHT", "Bounce", p)
            obj.obm.light_dynamic = True
            obj.obm.light_range = 4
            obj.data.energy = 80
            obj.data.color = np.sqrt(np.mean(samples, axis=0)).tolist()
        select(context, obj)
        return {"FINISHED"}


def tools(context, layout):
    row = layout.row(align=True)
    row.operator("obm.studio", text="Walk from Cursor").action = "walk"
    row.operator("obm.studio", text="Play from Active").action = "start"


def connected_tools(context, layout, link):
    box = layout.box()
    def pair(*actions):
        row = box.row(align=True)
        for action, text in actions:
            row.operator("obm.studio", text=text).action = action
    pair(("view","View in Game"), ("release","Release Camera"))
    pair(("frame","Show Game Frame"), ("pick","Select in Crosshair"))
    pair(("stream","Stop Frame Updates" if link.stream else "Update Frame Every Second"))
    pair(("environment","Preview Sky"), ("light","Push Light"))
    obj = context.active_object
    if obj and obj.name in link.data["movers"]:
        pair(("prop","Push Mesh & Material"), ("revert","Revert Preview"))
    pair(("mark","Mark Position"), ("restore","Return to Mark"))
    pair(("checkpoint","Save Poses & Doors"), ("rollback","Restore Poses & Doors"))
    if link.track:
        pair(("stop","Stop " + link.track["mode"].title()))
    else:
        pair(("record","Record Route"), ("replay","Replay Route"))


def position(link):
    return link.call("return obm.world.get_pos(obm.player.get().ref)")


def jump(link, pos):
    if len(pos)!=3 or not all(isinstance(v,(float,int)) and np.isfinite(v) for v in pos):
        raise ValueError("Invalid player position")
    link.call("assert(obm.world.set_pos(obm.player.get().ref," + ",".join(str(float(v)) for v in pos) + "))")


def tick_route(link):
    track = link.track
    t = time.monotonic() - track["start"]
    points = track["points"]
    if track["mode"] == "record":
        points.append([round(t,3), *position(link)])
        if len(points) >= 7200:
            stop_route(link)
    else:
        while track["index"] < len(points) and points[track["index"]][0] <= t:
            track["index"] += 1
        if track["index"]:
            jump(link, points[track["index"]-1][1:])
        if track["index"] == len(points):
            link.track = None


def stop_route(link):
    if link.track and link.track["mode"] == "record":
        (link.root/"route.json").write_text(json.dumps(link.track["points"]),encoding="utf-8")
    link.track = None


def snapshot(context,link):
    doors = [builder._stable_id(o.name) for o in context.scene.objects if o.obm.role=="DOOR" and o.visible_get()]
    return link.call("local names="+live.literal(list(link.names.values()))+
                     "\nlocal doors="+live.literal(doors)+"""
local s={actors={},doors={}}
local p=obm.player.get()
s.position={p.x,p.y,p.z}
s.yaw=math.deg(math.atan(p.fx,p.fz))
for _,name in ipairs(names) do
 local r=obm.mission.actor(name)
 local a=r and obm.world.actor(r)
 if a and a.alive then s.actors[name]={a.x,a.y,a.z} end
end
for _,id in ipairs(doors) do
 local r=obm.world.ref("Door_"..id)
 local d=r and obm.world.door(r)
 if d then s.doors[id]={open=d.open or d.opening,locked=d.locked} end
end
return s""")[0]


def rollback(link):
    if not link.snapshot:
        raise ValueError("Save the player, actor positions and doors first")
    link.call("local s="+live.literal(link.snapshot)+"""
local p=obm.player.get()
assert(obm.world.set_pos(p.ref,table.unpack(s.position)))
obm.world.set_yaw(p.ref,s.yaw)
for name,pos in pairs(s.actors) do
 local r=obm.mission.actor(name)
 local a=r and obm.world.actor(r)
 if a and a.alive then obm.world.set_pos(r,table.unpack(pos)) end
end
for id,d in pairs(s.doors) do
 local r=obm.world.ref("Door_"..id)
 if r then
  obm.world.set_door(r,"unlock")
  obm.world.set_door(r,d.open and "open" or "close")
  if d.locked then obm.world.set_door(r,"lock") end
 end
end""")


def show_frame(context, link, refresh=False):
    from tools.port.editor.playtest import request
    link.call("return true")
    path = link.root/"view.png"
    path.write_bytes(request(link.port, "screenshot"))
    image = bpy.data.images.load(str(path),check_existing=True)
    image.reload()
    if context.screen and not bpy.app.background:
        area = next((a for a in context.screen.areas if a.type=="IMAGE_EDITOR"), None)
        if not area and refresh:
            link.stream = False
            return image
        if not area:
            old = set(context.screen.areas)
            bpy.ops.screen.area_split(direction="VERTICAL", factor=.60)
            area = next((a for a in context.screen.areas if a not in old), None)
            if not area:
                raise ValueError("Open an Image Editor to display the game frame")
            area.type = "IMAGE_EDITOR"
        area.spaces.active.image = image
    return image


def pick(context, link):
    # Skip the character at the centre of the third-person camera.
    hit = link.call("""local c=obm.camera.get_pose()
local p=obm.player.get()
local function cast(d)
 return obm.world.raycast(c.x+d*c.fx,c.y+d*c.fy,c.z+d*c.fz,c.x+8000*c.fx,c.y+8000*c.fy,c.z+8000*c.fz)
end
local h=cast(0)
if h and h.ref==p.ref then h=cast(h.dist+90) end
return h""")[0]
    if not hit:
        raise ValueError("Nothing under the crosshair")
    name = hit.get("name","")
    for obj in context.scene.objects:
        key = builder._stable_id(obj.name)
        if (link.names.get(obj.name)==name or name in {"Door_"+key,"Edit_"+key,"prop:edit_"+key}
                or name.startswith("Panel_"+key+"_")):
            select(context,obj)
            return
    # Static scenery is merged by the renderer. Resolve its hit point
    # against Blender's evaluated surfaces, ignoring room and nav volumes.
    p = Vector(coords.glacier_to_blender([hit[k] for k in ("x","y","z")]))
    depsgraph = context.evaluated_depsgraph_get()
    best, distance = None, .20
    for obj in lighting.surfaces(context):
        world = obj.matrix_world
        ok, v, _, _ = obj.evaluated_get(depsgraph).closest_point_on_mesh(world.inverted_safe() @ p)
        if ok and (world @ v - p).length < distance:
            best, distance = obj, (world @ v - p).length
    if best is None:
        raise ValueError("No matching Blender object at this hit")
    select(context,best)


def preview_light(context, link, obj):
    from tools.port.editor.lighting import light_rows
    if not obj or obj.obm.role != "LIGHT" or not obj.obm.light_dynamic:
        raise ValueError("Select a dynamic game light")
    row = light_rows(builder._build_runtime_project_dict(context))[builder._stable_id(obj.name)]
    link.call("local l="+live.literal(row)+"""
local c,d=l.color,l.direction
if not l.on then obm.lights.remove(l.key)
elseif l.spot then
 assert(obm.lights.add_spot(l.key,l.x,l.y,l.z,d[1],d[2],d[3],c[1],c[2],c[3],l.range,l.cone,l.intensity,true))
else assert(obm.lights.add_point(l.key,l.x,l.y,l.z,c[1],c[2],c[3],l.range,l.intensity,true)) end""")


def preview_prop(context, link, obj, revert):
    """Update a single decorative GLB. The navigation mesh stays unchanged."""
    import uuid
    from mathutils import Matrix
    if not obj or obj.name not in link.data["movers"]:
        raise ValueError("Choose scenery marked movable at launch")
    key = builder._stable_id(obj.name)
    identifier = "edit_"+key
    pos = live.location(obj)
    if revert:
        link.call(live._MOVE+f'obm.props.remove("{identifier}")\n'+live.move_command(obj.name,pos,link.data))
        link.props.pop(obj.name,None)
        return
    if obj.obm.collide or not lighting.visible_geometry(obj) or len(obj.material_slots)>1:
        raise ValueError("Preview supports one material on non-colliding scenery. Reload geometry for solid or multi-material edits")
    link.call("return true")
    name = "preview_"+uuid.uuid4().hex+".glb"
    path = link.path.parent/name
    selected, active = list(context.selected_objects), context.view_layer.objects.active
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(context.evaluated_depsgraph_get()))
    proxy = bpy.data.objects.new("OBM preview", mesh)
    try:
        # Raw prop vertices use centimetres. The prop loader ignores glTF
        # node transforms, so bake rotation, scaling and handedness here.
        matrix = Matrix.Diagonal((100.,-100.,100.,1.)) @ obj.matrix_world.to_3x3().to_4x4()
        mesh.transform(matrix)
        if matrix.determinant()<0:
            mesh.flip_normals()
        mat = obj.active_material
        shader = next((n for n in mat.node_tree.nodes if n.type=="BSDF_PRINCIPLED"),None) if mat and mat.node_tree else None
        if shader and not shader.inputs["Base Color"].is_linked:
            layer = mesh.color_attributes.new(name="Tint",type="FLOAT_COLOR",domain="CORNER")
            rgb = shader.inputs["Base Color"].default_value
            layer.data.foreach_set("color",np.tile(np.asarray(rgb,dtype=np.float32),len(layer.data)))
            mesh.color_attributes.render_color_index = mesh.color_attributes.find(layer.name)
        context.scene.collection.objects.link(proxy)
        context.view_layer.update()
        select(context,proxy)
        result = bpy.ops.export_scene.gltf(filepath=str(path), export_format="GLB", use_selection=True,
                    export_yup=True,export_vertex_color="ACTIVE",export_materials="EXPORT",export_image_format="AUTO")
        if "FINISHED" not in result:
            raise ValueError("Mesh preview export cancelled")
    finally:
        bpy.data.objects.remove(proxy,do_unlink=True)
        bpy.data.meshes.remove(mesh)
        for old in selected:
            old.select_set(True)
        context.view_layer.objects.active = active
    rel = path.relative_to(link.root/"mods"/link.key).as_posix()
    link.call(live._MOVE+f'assert(obm.props.spawn("{identifier}","{rel}",{",".join(map(str,pos))},0,0,0,1,false))\n'
              +f'move("{key}",0,-100000,0)')
    link.props[obj.name] = identifier
    link.last[obj.name] = pos


class OBM_OT_studio(bpy.types.Operator):
    bl_idname = "obm.studio"
    bl_label = "Level Preview"
    action: bpy.props.EnumProperty(items=workflow.choices("walk","start","view","release","frame","pick","stream","checkpoint","rollback",
        "environment","light","prop","revert","mark","restore","record","replay","stop"))

    def execute(self, context):
        scene, obj, action = context.scene, context.active_object, self.action
        try:
            if action=="walk":
                view = context.space_data.region_3d
                view.view_perspective="PERSP"
                view.view_location = scene.cursor.location + Vector((0,0,1.65))
                view.view_rotation = Vector((0,1,0)).to_track_quat("-Z","Y")
                view.view_distance = 0
                region = next(r for r in context.area.regions if r.type=="WINDOW")
                with context.temp_override(region=region):
                    bpy.ops.view3d.walk("INVOKE_DEFAULT")
                return {"FINISHED"}
            if action=="start":
                if not obj:
                    raise ValueError("Choose a start point")
                old = scene.cursor.location.copy()
                try:
                    scene.cursor.location = obj.matrix_world.translation
                    return bpy.ops.obm.build_and_playtest(from_cursor=True)
                finally:
                    scene.cursor.location = old
            link = live.connected(context)
            if action=="view":
                link.stop_preview()
                inv = context.space_data.region_3d.view_matrix.inverted()
                pos = coords.blender_to_glacier(inv.translation)
                target = coords.blender_to_glacier(inv @ Vector((0,0,-1)))
                link.call("obm.camera.set_override("+",".join(map(str,pos+target))+",1,{render_only=true})")
                link.camera = True
            elif action=="release":
                link.stop_preview()
                link.call("obm.camera.clear_override()")
                link.camera = False
            elif action=="frame":
                show_frame(context,link)
            elif action=="stream":
                if not link.stream:
                    show_frame(context,link)
                link.stream = not link.stream
            elif action=="checkpoint":
                link.snapshot = snapshot(context,link)
            elif action=="rollback":
                rollback(link)
            elif action=="pick":
                pick(context,link)
            elif action=="environment":
                from tools.port.editor import sandbox
                from pathlib import Path
                code = Path(sandbox.__file__).with_name("environment.lua").read_text(encoding="utf-8")
                sky = dict(builder.atmosphere(scene),preview=True)
                link.call(code+"\nsbEnvironment("+live.literal(sky)+",obm.player.get(),true)")
            elif action=="light":
                preview_light(context, link, obj)
            elif action in {"prop","revert"}:
                preview_prop(context, link, obj, action=="revert")
            elif action=="mark":
                link.bookmark = position(link)
            elif action=="restore":
                if not link.bookmark:
                    raise ValueError("Mark a position first")
                jump(link,link.bookmark)
            elif action=="stop":
                stop_route(link)
            elif action in {"record","replay"}:
                path = link.root/"route.json"
                if action=="replay" and not path.is_file():
                    raise ValueError("Record a route first")
                points = json.loads(path.read_text(encoding="utf-8")) if action=="replay" else []
                link.track = dict(mode=action, start=time.monotonic(), points=points, index=0)
                tick_route(link)
            scene.obm.last_status = "Live · "+action.title()
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


CLASSES = (OBM_OT_texture_bake, OBM_OT_restore_materials, OBM_OT_room_sound, OBM_OT_add_probe, OBM_OT_studio)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
