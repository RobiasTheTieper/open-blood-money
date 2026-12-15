"""Smart object presets and station export. Clips use the actor's animation library."""

import math

from mathutils import Vector

from . import coords

# Keep existing identifiers in order so saved EnumProperty values remain stable.
SEAT = "/Sit/SitDownFront"
RISE = "/Sit/GetUpFront"
PRESETS = {
    "point": ("Interaction Point Only", "", "", ""),
    "chair": ("Chair · Relax", SEAT, "/Sit/SitRelaxed", RISE),
    "desk": ("Desk · Lean Forward", SEAT, "/Sit/SitRelaxed_Lean", RISE),
    "nap": ("Chair · Nap", SEAT, "/Sit/SitSleeping", RISE),
    "coffee": ("Coffee Break", "", "/Eat_Drink/UB_Drink_Coffee", ""),
    "bar": ("Bar · Drink", "/PickPut/Bar_PickUp_Glass", "/Eat_Drink/UB_Drink_Drink", "/PickPut/Bar_PutDown_Glass"),
    "smoke": ("Smoking", "", "/Ambient_02/Smoking", ""),
    "smoke_bar": ("Bar · Smoking", "/Ambient_02/Smoking_Bar_Start", "/Ambient_02/Smoking_Bar", "/Ambient_02/Smoking_Bar_Stop"),
    "sleep": ("Bed · Sleep", "/Ambient_02/Sleep_LieDown", "/Ambient_02/Sleep", "/Ambient_02/Sleep_GetUp"),
    "box": ("Box · Lift and Set Down", "/PickPut/PickUp_Box", "/UpperBody/CarryBox", "/PickPut/PutDown_Box"),
    "stand": ("Stand Watch", "", "/Patrol/Stand_Guard", ""),
    "headset": ("Use Headset", "", "/UpperBody/Headset_Mouth", ""),
    "custom": ("Custom Animations", "", "", ""),
}
ITEMS = [(key, row[0], " / ".join(c.split("/")[-1] for c in row[1:] if c)) for key, row in PRESETS.items()]
PHASES = ("enter", "idle", "exit")


def spec(obj):
    settings = obj.obm
    clips = PRESETS[settings.station_preset][1:]
    if settings.station_preset == "custom":
        clips = [getattr(settings, "station_" + phase).strip() for phase in PHASES]
        if not any(clips):
            raise ValueError(f"{obj.name} needs at least one animation")
    x, y, z = coords.blender_to_glacier(obj.matrix_world.translation)
    forward = obj.matrix_world.to_quaternion() @ Vector((0, 1, 0))
    if forward.xy.length < .01:
        raise ValueError(f"{obj.name} needs a horizontal facing direction")
    return dict(approach=dict(x=x, y=y, z=z),
                yaw=math.degrees(math.atan2(forward.x, forward.y)),
                exclusive=settings.station_exclusive, align=settings.station_align,
                radius=settings.station_radius * 100,
                **{phase: clip for phase, clip in zip(PHASES, clips) if clip})


def definitions(scene):
    return {o.name: spec(o) for o in scene.objects
            if o.obm.role == "STATION" and o.visible_get() and o.obm.station_preset != "point"}


def draw(context, layout, obj):
    settings = obj.obm
    box = layout.box()
    box.label(text="NPC Smart Object", icon="ARMATURE_DATA")
    box.prop(settings, "station_preset", text="")
    if settings.station_preset == "point":
        box.label(text="Choose a preset to enable Use Object")
        return
    box.label(text="Approach at origin, facing local +Y")
    if settings.station_preset in {"chair", "desk", "nap"}:
        box.label(text="Place 0.70 m in front of seat, facing it")
    if settings.station_preset == "custom":
        live = context.scene.obm.live_edit
        if live:
            box.prop(settings, "station_actor")
        for phase in PHASES:
            row = box.row(align=True)
            row.prop(settings, "station_" + phase)
            if live and settings.station_actor:
                op = row.operator("obm.find_animation", text="", icon="VIEWZOOM")
                op.phase = phase
    else:
        for phase, clip in zip(PHASES, PRESETS[settings.station_preset][1:]):
            if clip:
                box.label(text=f"{phase.title()}   {clip.split('/')[-1]}")
    box.prop(settings, "station_exclusive")
    box.prop(settings, "station_align")
    box.prop(settings, "station_radius")
    box.label(text="NPC Routine → Use Object → this station")
