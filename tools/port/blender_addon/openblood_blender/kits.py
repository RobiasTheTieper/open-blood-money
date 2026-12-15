"""Editable furniture, interactions and ready-to-edit actor graphs."""
import bpy
import bmesh
from mathutils import Vector
from . import ops_create as create, routines, workflow

KITS = ("double_door","wardrobe","chair","desk","reception","telephone","street_lamp","stairs")
JOBS = ("receptionist","bartender","waiter","conversation","gathering","use_object")
PALETTE = {"Walnut":(.19,.064,.029), "Inlay":(.41,.19,.05), "Brass":(.74,.46,.12),
           "Leather":(.13,.027,.016), "Iron":(.043,.056,.059), "Opal":(.97,.78,.49)}


def fixture(role, name, location, pieces):
    obj = create.spawn_entity(role, name, location)
    mesh = obj.data
    mesh.clear_geometry()
    mesh.materials.clear()
    bm = bmesh.new()
    slots = {}
    for key, x,y,z,w,d,h in pieces:
        if key not in slots:
            slots[key] = len(slots)
            mesh.materials.append(create.get_or_make_material("OBM "+key, (*PALETTE[key],1)))
        vertices = bmesh.ops.create_cube(bm,size=1)["verts"]
        for v in vertices:
            v.co = Vector((v.co.x*w+x,v.co.y*d+y,v.co.z*h+z+h/2))
            for face in v.link_faces:
                face.material_index = slots[key]
    layer = bm.loops.layers.uv.new("UVMap")
    bm.normal_update()
    for f in bm.faces:
        axes = sorted(range(3),key=lambda j:abs(f.normal[j]))[:2]
        for loop in f.loops:
            loop[layer].uv = tuple(loop.vert.co[j] for j in axes)
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()
    return obj


def station(parent, name, x,y, angle=0):
    p = bpy.data.objects.new(name, None)
    parent.users_collection[0].objects.link(p)
    p.parent = parent
    p.location = x,y,0
    p.rotation_euler.z = angle
    p.obm.role = "STATION"
    p.empty_display_type, p.empty_display_size = "ARROWS",.36
    p.show_name = True
    return p


class OBM_OT_kit(bpy.types.Operator):
    bl_idname = "obm.place_kit"
    bl_label = "Place Gameplay Prefab"
    bl_options = {"UNDO","REGISTER"}
    kind: bpy.props.EnumProperty(items=workflow.choices(*KITS))

    def execute(self, context):
        p = context.scene.cursor.location.copy()
        k = self.kind
        if k == "stairs":
            return bpy.ops.obm.add_stairs()
        if k == "double_door":
            pieces = []
            for side in (-1,1):
                pieces.append(("Walnut",side*.55,0,0,1.10,.08,2.4))
                for face in (-1,1):
                    for z,h in ((.13,.7),(.94,1.32)):
                        pieces.append(("Inlay",side*.55,face*.048,z,.89,.02,h))
                    pieces.append(("Brass",side*.115,face*.074,.92,.043,.075,.34))
            obj = fixture("DOOR","Double Door",p,pieces)
            obj.obm.panel_motion = "DOUBLE"
            obj.obm.panel_delay = 4
        elif k == "wardrobe":
            obj = create.spawn_entity("CONTAINER","Wardrobe",p)
            obj.obm.container_style = "Closet"
            obj.obm.container_hide = True
        elif k in {"chair","desk","reception"}:
            chair = k=="chair"
            w,d,h = (.48,.49,.43) if chair else (2.35,.76,1.02) if k=="reception" else (1.55,.7,.76)
            pieces = [("Leather" if chair else "Walnut",0,0,h,w,d,.065)]
            for a in (-1,1):
                for b in (-1,1):
                    pieces.append(("Walnut",a*(w/2-.05),b*(d/2-.05),0,.072,.072,h))
            if chair:
                pieces.append(("Leather",0,.215,h+.06,.48,.06,.47))
            else:
                pieces.append(("Inlay",0,-d/2+.065,.12,w-.16,.045,h-.15))
            obj = fixture("MESH",k.title(),p,pieces)
            point = station(obj,"Seat approach" if chair else "Staff position",0,-.70 if chair else .87,0 if chair else 3.141593)
            if chair:
                point.obm.station_preset = "chair"
            if k=="reception":
                for n in range(3):
                    station(obj,f"Queue {n+1}",0,-.84-n*.84)
        elif k == "telephone":
            obj = fixture("SWITCH","Telephone",p+Vector((0,0,.91)),[
                ("Iron",0,0,0,.24,.21,.08),("Brass",0,-.026,.08,.105,.10,.018),
                ("Iron",0,.052,.13,.30,.055,.04),
                ("Iron",-.115,.052,.08,.066,.08,.055),("Iron",.115,.052,.08,.066,.08,.055)])
            obj.obm.switch_action = "script"
            obj.obm.switch_label = "Answer telephone"
            text = bpy.data.texts.new("Telephone.lua")
            text.write('obm.dialogue.say("Switchboard", "One moment, please.", "", 3)\nreturn true\n')
            obj.obm.use_script = text
        else:
            obj = fixture("MESH","Street lamp",p,[("Iron",0,0,0,.29,.29,.38),("Iron",0,0,.38,.095,.095,3),
                         ("Brass",0,0,3.38,.35,.35,.05),("Opal",0,0,3.43,.30,.30,.39),("Iron",0,0,3.82,.43,.43,.07)])
            lamp = create.spawn_entity("LIGHT","Lantern pool",p)
            lamp.parent, lamp.location = obj, (0,-.27,3.42)
            lamp.data.color, lamp.data.energy = (1,.69,.38), 170
            lamp.obm.light_dynamic, lamp.obm.light_range = True, 6
            switch = create.spawn_entity("SWITCH","Lamp switch",p)
            switch.parent, switch.location = obj,(0,-.09,1.10)
            switch.obm.switch_label, switch.obm.linked_target = "Switch lamp",lamp
        create.select_only(context,obj)
        return {"FINISHED"}


def make_routine(actor, steps):
    tree = bpy.data.node_groups.new(actor.name+" Routine", "OBM_RoutineTree")
    actor.obm_routine = tree
    prev = tree.nodes.new("OBM_RoutineStart")
    for i, (kind, fields) in enumerate(steps,1):
        node = tree.nodes.new("OBM_RoutineStep")
        node.kind = kind
        node.location.x = 265*i
        for key,value in fields.items():
            setattr(node, key, value)
        tree.links.new(prev.outputs[0],node.inputs[0])
        prev = node


class OBM_OT_cast(bpy.types.Operator):
    bl_idname = "obm.cast_routine"
    bl_label = "Assign Selected Actors"
    bl_options = {"UNDO"}
    kind: bpy.props.EnumProperty(items=workflow.choices(*JOBS))

    def execute(self,context):
        actors = sorted([o for o in context.selected_objects if o.obm.role in routines.ACTORS],key=lambda o:o.name)
        points = sorted([o for o in context.selected_objects if o.obm.role=="STATION"],key=lambda o:o.name)
        meeting = self.kind in ("conversation","gathering")
        if not actors or any(o.obm.actor_lua or o.obm_routine for o in actors):
            self.report({"ERROR"},"Select actors without an existing Lua script or routine")
            return {"CANCELLED"}
        if self.kind == "use_object":
            # Accept a prefab selected by its visible mesh as well as a marker.
            if not points:
                points = sorted((p for obj in context.selected_objects for p in obj.children
                                 if p.obm.role == "STATION" and p.obm.station_preset != "point"),
                                key=lambda p: p.name)
            if not points or any(p.obm.station_preset == "point" or not p.visible_get() for p in points):
                self.report({"ERROR"}, "Select NPCs and a visible station with an activity")
                return {"CANCELLED"}
            for actor in actors:
                make_routine(actor, [("use_object", dict(target=p, seconds=6)) for p in points])
            return {"FINISHED"}
        if meeting and (len(actors)<2 or self.kind=="conversation" and len(actors)!=2 or points and len(points)!=len(actors)):
            self.report({"ERROR"},"Choose two speakers or a group, optionally with one station per person")
            return {"CANCELLED"}
        if not meeting and (len(actors)!=1 or not points):
            self.report({"ERROR"},"Choose one worker and at least one station")
            return {"CANCELLED"}
        channel = "Meet " + actors[0].name
        for i,actor in enumerate(actors):
            steps = []
            def add(kind,**props):
                steps.append((kind,props))
            if meeting:
                if points:
                    add("visit",target=points[i],seconds=.5)
                add("meet",channel=channel,participants=len(actors))
                if self.kind=="conversation":
                    if i:
                        add("await",channel=channel+" reply")
                    add("say",target=actors[1-i],line="Good evening." if not i else "Evening. How was the journey?")
                    add("signal",channel=channel+(" done" if i else " reply"))
                    if not i:
                        add("await",channel=channel+" done")
                else:
                    add("animation",animation="/Ambient_02/UB_Greeting_02",seconds=2)
                add("wait",seconds=20)
            else:
                pause,animation = {"bartender":(6,"/UpperBody/LookLeftRight"), "receptionist":(14,"/UpperBody/LookWatch"),
                                   "waiter":(4,"/Ambient_02/UB_Greeting_02")}[self.kind]
                for point in points:
                    add("visit",target=point,seconds=pause)
                    add("animation",animation=animation,seconds=1.6)
            make_routine(actor,steps)
        return {"FINISHED"}


def controls(layout):
    box = layout.box()
    box.label(text="Gameplay Prefabs")
    grid = box.grid_flow(columns=2,align=True)
    for k in KITS:
        grid.operator("obm.place_kit",text=k.replace("_"," ").title()).kind=k
    box.label(text="Select actors and stations")
    grid = box.grid_flow(columns=2,align=True)
    for k in JOBS:
        grid.operator("obm.cast_routine",text=k.replace("_"," ").title()).kind=k


def register():
    bpy.utils.register_class(OBM_OT_kit)
    bpy.utils.register_class(OBM_OT_cast)


def unregister():
    bpy.utils.unregister_class(OBM_OT_cast)
    bpy.utils.unregister_class(OBM_OT_kit)
