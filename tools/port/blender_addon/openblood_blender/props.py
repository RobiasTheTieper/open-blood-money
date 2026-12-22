"""Blender PropertyGroups and Add-on Preferences for Open Blood Money."""

from __future__ import annotations

import json
import bpy
from bpy.props import (
    BoolProperty,
    EnumProperty,
    FloatProperty,
    FloatVectorProperty,
    IntProperty,
    PointerProperty,
    StringProperty,
)

from . import repo_bridge, smart_objects, surface_types

MISSION_ITEMS = [
    ("M00", "M00 — Death of a Showman", "Tutorial / Amusement Park"),
    ("M01", "M01 — A Vintage Year", "Chilean Vineyard"),
    ("M02", "M02 — You Better Watch Out...", "Rocky Mountain Retreat"),
    ("M03", "M03 — Curtains Down", "Paris Opera House"),
    ("M04", "M04 — Flatline", "Rehab Clinic"),
    ("M05", "M05 — A New Life", "Suburban Neighbourhood"),
    ("M06", "M06 — The Murder of Crows", "New Orleans Mardi Gras"),
    ("M08", "M08 — Death on the Mississippi", "Mississippi Riverboat"),
    ("M09", "M09 — Till Death Do Us Part", "Bayou Wedding"),
    ("M10", "M10 — A House of Cards", "Las Vegas Hotel & Casino"),
    ("M11", "M11 — A Dance with the Devil", "Heaven & Hell Party"),
    ("M12", "M12 — Amendment XXV", "The White House"),
    ("M13", "M13 — Requiem", "Cemetery Finale"),
    ("HIDEOUT", "HIDEOUT — 47's Hideout", "Underground Safehouse"),
]

ROLE_ITEMS = [
    ("NONE", "None (Auto Geometry)", "Export as world geometry in Custom mode"),
    ("MESH", "World Geometry", "Static visual + collision mesh"),
    ("ROOM", "Room Volume", "Glacier ZROOM bounding box (not drawn)"),
    ("PORTAL", "Room Portal", "Doorway visibility quad linking two rooms"),
    ("NAV", "Navmesh (Pathfinder4)", "Walkable floor triangles for AI pathfinding"),
    ("COL", "Extra Collision", "Invisible collision mesh"),
    ("START", "Player Start (47)", "Agent 47 spawn position & facing"),
    ("EXIT", "Mission Exit", "Level completion / escape point"),
    ("GUARD", "Guard", "Armed guard actor with optional patrol spline"),
    ("WORKER", "Civilian / Worker", "Unarmed civilian actor with optional patrol spline"),
    ("TARGET", "Mission Target", "Primary contract target with briefing entry"),
    ("PICKUP", "Weapon / Pickup", "Native inventory item or firearm pickup"),
    ("DISGUISE", "Disguise Bundle", "Wearable folded outfit bundle"),
    ("CCTV", "CCTV Security Camera", "Sweeping security camera with vision cone"),
    ("CONTAINER", "Body Container", "Crate, dumpster, closet, or freezer"),
    ("CLIMBABLE", "Climbable", "Ladder, drainpipe, balcony, or window"),
    ("DEVICE", "Interactive Device", "FuseBox, VCR, KeycardReader, SabotageRig, AlarmPanel"),
    ("ACCIDENT", "Accident Setup", "FallingRig, PoisonSpot, PushLedge, GasLeak, ElectricPuddle"),
    ("ELEVATOR", "Elevator Shaft", "Multi-floor elevator with optional roof hatch"),
    ("TRIGGER", "Trigger Volume", "Interaction, entry, exit, or objective trigger"),
    ("LIGHT", "Light", "Baked static light or dynamic Lua surface light"),
    ("SOUND", "Sound Emitter", "3D point audio source or room ambience"),
    ("CAMERA", "Camera Sequence", "Scripted cinematic camera shot"),
    ("PS2_DOOR", "PS2 Campaign Door", "Imported PS2 SingleDoor / MultiDoor"),
    ("PS2_PROP", "PS2 Campaign Prop", "Imported editable PS2 room prop"),
    ("PS2_GUARD", "PS2 Campaign Guard", "Imported original PS2 campaign guard"),
    ("PS2_SHELL", "PS2 Building Shell", "Imported PS2 room architecture mesh (editable in Phase 2A)"),
    # Stored enum indices in .blend files must remain stable. Append new roles here.
    ("DOOR", "Door", "Interactive hinged or sliding door"),
    ("SWITCH", "Switch", "Operate a door, lift or dynamic light"),
    ("CUTTER", "Opening", "Boolean operand excluded from the level"),
    ("STATION", "Interaction Point", "Position and facing for NPC routines"),
    ("PERSON", "Person to Animate", "For making animations; not part of the level"),
]

ZONE_ITEMS = [
    ("Public", "Public", "Suit allowed everywhere"),
    ("Staff", "Staff", "Workers / staff / guards allowed"),
    ("Guarded", "Guarded", "Security uniforms and guards allowed"),
    ("Restricted", "Restricted", "High-clearance security uniforms only"),
    ("Forbidden", "Forbidden", "Trespassing in every disguise"),
]

ACTOR_TEMPLATE_ITEMS = [
    ("guard_rifle", "Rifle Guard (M01)", "Armed rifle guard"),
    ("guard_smg", "SMG Guard (M01)", "Hallway guard with SMG"),
    ("worker", "Worker / Civilian (M01)", "Unarmed worker"),
    ("target_don", "Target — Don (M01)", "Primary target character (Don)"),
    ("target_son", "Target — Son (M01)", "Primary target character (Son)"),
    ("target_agent", "Target — Broker / Agent (M01)", "Primary target character (Broker)"),
]

# Dynamic item & outfit enum caches + append-only pool so Blender RNA C pointers never dangle.
_ENUM_HOLD_POOL: list[list[tuple[str, str, str]]] = []

_DYNAMIC_ITEM_ENUM: list[tuple[str, str, str]] = [
    ("Item_Coin_01", "Coin [Tool]", "Item_Coin_01"),
    ("Item_KeyCard_Room_704", "Hotel keycard 704 [Key & Pass]", "Item_KeyCard_Room_704"),
    ("Item_KeyCard_Room_705", "Hotel keycard 705 [Key & Pass]", "Item_KeyCard_Room_705"),
    ("Item_PartyInvitation_01", "Guest invitation [Key & Pass]", "Item_PartyInvitation_01"),
    ("Equip_Binoculars_01", "Binoculars [Tool]", "Equip_Binoculars_01"),
    ("Item_Radio_01", "Radio [Tool]", "Item_Radio_01"),
]

_DYNAMIC_OUTFIT_ENUM: list[tuple[str, str, str]] = [
    ("HitmanTemplate", "47's Suit", "Default suit"),
    ("Clothbundles!HMAS_ChileanGuard_01", "Vineyard Guard", "M01 Chilean Guard"),
    ("Clothbundles!HMAS_SoldierChileanMilitia_01", "Chilean Militia", "M01 Militia"),
    ("Clothbundles!HMAS_DrugLabWorker_01", "Winery Worker", "M01 Worker"),
    ("Clothbundles!HMAS_TVCrewMale_01", "TV Crew", "M01 TV Crew"),
]
_ENUM_HOLD_POOL.extend([_DYNAMIC_ITEM_ENUM, _DYNAMIC_OUTFIT_ENUM])


def refresh_dynamic_catalogs(context=None, raise_on_error: bool = False):
    """Populate dynamic weapon/item and outfit enums from the active mission's ISO scene."""
    global _DYNAMIC_ITEM_ENUM, _DYNAMIC_OUTFIT_ENUM
    try:
        iso = repo_bridge.resolve_iso(context)
        scene = context.scene if (context and getattr(context, "scene", None)) else bpy.context.scene
        if scene.obm.mode != "CAMPAIGN":
            return
        code = scene.obm.mission_code
        cat = repo_bridge.discover_mission_catalog(iso, code)
        items: list[tuple[str, str, str]] = []
        seen: set[str] = set()
        for label, meta in cat["items"].items():
            tpl = str(meta["template"])
            if tpl in seen:
                continue
            seen.add(tpl)
            items.append((tpl, f"{label} [{meta['category']}]", tpl))
        if items:
            _DYNAMIC_ITEM_ENUM = items
            _ENUM_HOLD_POOL.append(items)
        outfits: list[tuple[str, str, str]] = [("HitmanTemplate", "47's Suit", "Default suit")]
        seen_o = {"HitmanTemplate"}
        for label, meta in cat["outfits"].items():
            tpl = str(meta.get("template") or meta) if isinstance(meta, dict) else str(meta)
            if tpl in seen_o:
                continue
            seen_o.add(tpl)
            outfits.append((tpl, str(label), tpl))
        if len(outfits) > 1:
            _DYNAMIC_OUTFIT_ENUM = outfits
            _ENUM_HOLD_POOL.append(outfits)
    except Exception:
        if raise_on_error:
            raise


def _pickup_items_callback(self, context):
    return _DYNAMIC_ITEM_ENUM


def _outfit_items_callback(self, context):
    return _DYNAMIC_OUTFIT_ENUM


@bpy.app.handlers.persistent
def _on_load_post(_dummy):
    try:
        refresh_dynamic_catalogs(bpy.context, raise_on_error=False)
    except Exception:
        pass


class OBM_AddonPreferences(bpy.types.AddonPreferences):
    bl_idname = __package__

    repo_root: StringProperty(
        name="Open Blood Money Repo",
        subtype="DIR_PATH",
        default=str(repo_bridge.detect_repo_root() or ""),
        description="Root directory of the Open Blood Money repository",
    )
    pc_install: StringProperty(
        name="Steam installation",
        subtype="DIR_PATH",
        description="Game folder containing Scenes. When set this takes precedence over the ISO",
    )
    iso_path: StringProperty(
        name="PAL PS2 ISO",
        subtype="FILE_PATH",
        default="",
        description="Path to Hitman: Blood Money (Europe, SLES-53028) PS2 ISO",
    )
    game_exe: StringProperty(
        name="Open Blood Money Executable",
        subtype="FILE_PATH",
        default="",
        description="Path to the built openbloodmoney executable (or OpenBloodMoney.app on macOS)",
    )
    build_dir: StringProperty(
        name="Build / Playtest Cache",
        subtype="DIR_PATH",
        default="",
        description="Directory for temporary playtest builds and isolated user profiles",
    )

    def draw(self, context):
        layout = self.layout
        layout.prop(self, "repo_root")
        layout.prop(self, "pc_install")
        layout.prop(self, "iso_path")
        layout.prop(self, "game_exe")
        layout.prop(self, "build_dir")
        root = repo_bridge.detect_repo_root()
        if root:
            box = layout.box()
            box.label(text=f"Auto-detected repo: {root}")
            iso = repo_bridge.default_iso_path(root)
            exe = repo_bridge.default_game_exe(root)
            box.label(text=f"Auto-detected ISO: {iso or 'Not found'}")
            box.label(text=f"Auto-detected Open Blood Money: {exe or 'Not found'}")


class OBM_SceneSettings(bpy.types.PropertyGroup):
    preview_swing: BoolProperty(name="Preview swing and clearance")
    swing: FloatProperty(name="Opening", min=-1, max=1, default=.65)
    test_seconds: IntProperty(name="Observe patrols (s)", default=45, min=0, max=3600)
    test_exit: BoolProperty(name="Simulate target objectives and try escape", default=True)
    test_path: StringProperty(options={"SKIP_SAVE"})
    texture_limit: EnumProperty(name="Texture quality", default="0", items=[
        ("0", "Classic", "Quantised textures with the standard size limit"),
        ("1024", "RGBA up to 1K", "Keep source dimensions and full colour"),
        ("2048", "RGBA up to 2K", "Keep source dimensions and full colour"),
        ("4096", "RGBA up to 4K", "Use for small scenes with a few high-resolution textures"),
    ])
    map_size: EnumProperty(name="Texture size", items=[(str(n), str(n), "") for n in (256,512,1024,2048,4096)], default="1024")
    live_scope: EnumProperty(name="Movable scenery", items=[("ALL","All",""),("SELECTED","Selected at launch",""),("NONE","None","")], default="ALL")
    weather_intensity: FloatProperty(name="Intensity", min=0, max=2, default=.6)
    haze: FloatProperty(name="Atmospheric haze", min=0, max=1)
    fog_end: FloatProperty(name="Fog distance (0 off)", min=0, max=2000, subtype="DISTANCE")
    fog_color: FloatVectorProperty(name="Fog colour", subtype="COLOR_GAMMA", min=0, max=1, default=(.61,.68,.76))
    bake_method: EnumProperty(name="Lighting", items=[
        ("LIGHTMAP", "GI Lightmap", "Bake static lighting into a separate UV atlas shared by the selected scenery"),
        ("VERTEX", "Vertex", "Store lighting at face corners for small props and distant scenery")], default="LIGHTMAP")
    lightmap_size: EnumProperty(name="Atlas Size", items=[(str(n), str(n), "") for n in (256,512,1024,2048,4096)], default="2048")
    lightmap_denoise: BoolProperty(name="Denoise", default=True,
                                   description="Filter the diffuse lightmap with Blender's compositor. Replaces Render Result")
    reflections: BoolProperty(name="Reflections", default=True,
                              description="Bake what every room looks like from its middle for polished surfaces and glass. "
                                          "An empty named probe_ and anything else moves the viewpoint of the room it is in")
    reflection_size: EnumProperty(name="Reflection Size", items=[(str(n), str(n), "") for n in (128,256,512)], default="256",
                                  description="Pixels along one side of the picture for each room")
    reflection: PointerProperty(type=bpy.types.Image)
    reflection_centre: FloatVectorProperty(size=3)
    bake_bounces: IntProperty(name="Diffuse Bounces", default=4, min=1, max=16,
                              description="Number of diffuse reflections traced for indirect illumination")
    bake_samples: IntProperty(name="Samples", default=64, min=1, max=4096,
                              description="Cycles samples per texel or vertex. More samples reduce noise")
    bake_indirect: BoolProperty(name="Indirect Light", default=True,
                                description="Include light bounced from other surfaces")
    bake_contact: FloatProperty(name="Contact Shadows", default=0.55, min=0, max=1, subtype="FACTOR",
                                description="Darken areas sheltered by nearby surfaces. Zero skips the occlusion pass")
    bake_distance: FloatProperty(name="Contact Distance", default=1.5, min=0.01, max=100, subtype="DISTANCE",
                                 description="How far to look for nearby surfaces that block ambient light")
    bake_reuse: BoolProperty(name="Only What Changed", default=True,
                             description="Keep the light of earlier bakes where nothing near it has changed. "
                                         "Turn it off once for the last bake of a level")
    bake_cache: StringProperty(name="Results", default="//bake_cache", subtype="DIR_PATH",
                               description="Folder for the results of bakes, so that the next one takes less time")
    drop_role: EnumProperty(name="Drop characters as", default="WORKER", items=[
        ("WORKER", "Civilian", "Place a civilian"), ("GUARD", "Guard", "Place a guard"),
        ("TARGET", "Target", "Place a mission target"),
    ])
    surface_mission: EnumProperty(name="Texture bank", items=MISSION_ITEMS, default="M01")
    surface_filter: StringProperty(name="Texture name or number")
    plan_grid: FloatProperty(name="Grid", default=.25, min=.01, max=5, subtype="DISTANCE")
    plan_height: FloatProperty(name="Height", default=3.5, min=2.5, max=50, subtype="DISTANCE")
    auto_opening: BoolProperty(name="Fit doors to nearby walls", default=True)
    asset_mission: EnumProperty(name="Source", items=MISSION_ITEMS + [("ALL", "All missions", "Search all installed missions and the hideout")], default="ALL")
    live_edit: BoolProperty(name="Live playtest", default=False, description="Enable the local Lua debug server during playtests")
    live_port: IntProperty(name="Local port", default=7878, min=1024, max=65535)
    mode: EnumProperty(
        name="Mode",
        items=[
            ("CUSTOM", "Custom Level / External Map", "Build a standalone custom mission or ported map"),
            ("CAMPAIGN", "PS2 Campaign Mission", "Edit one of the 14 PS2 Blood Money missions directly"),
        ],
        default="CUSTOM",
    )
    mission_code: EnumProperty(
        name="PS2 Mission",
        items=MISSION_ITEMS,
        default="M01",
    )
    level_title: StringProperty(name="Mission Title", default="Custom Contract")
    scene_code: StringProperty(
        name="Scene Code (≤5 chars)",
        default="BM1",
        maxlen=5,
        description="Short 8.3-safe scene code (max 5 chars, e.g. BM1, DUST2)",
    )
    briefing_text: StringProperty(
        name="Briefing",
        default="Eliminate the marked targets and reach the exit.",
    )
    level_picture: StringProperty(
        name="Picture",
        subtype="FILE_PATH",
        description="PNG for the level's card in the launcher and behind the loading bar. Best at 1920 x 1080",
    )
    intel_hints: StringProperty(
        name="Intel Hints",
        default="Check the pause map for target locations and exits.",
    )
    weather: EnumProperty(
        name="Weather",
        items=[
            ("none", "None", "Clear weather"),
            ("rain", "Rain", "Rain particles"),
            ("snow", "Snow", "Snow particles"),
            ("ash", "Ash", "Floating ash"),
        ],
        default="none",
    )
    time_of_day: EnumProperty(
        name="Time of Day",
        items=[
            ("day", "Day", "Bright daylight"),
            ("sunset", "Sunset", "Warm sunset"),
            ("night", "Night", "Nighttime atmosphere"),
            ("overcast", "Overcast", "Muted overcast light"),
        ],
        default="day",
    )
    sky_custom: BoolProperty(name="Custom Sky Colours", description="Replace the sky that comes with the time of day")
    sky_zenith: FloatVectorProperty(name="Zenith", subtype="COLOR_GAMMA", min=0, max=1, default=(.32, .47, .68))
    sky_horizon: FloatVectorProperty(name="Horizon", subtype="COLOR_GAMMA", min=0, max=1, default=(.72, .79, .85))
    sky_ground: FloatVectorProperty(name="Below Horizon", subtype="COLOR_GAMMA", min=0, max=1, default=(.4, .43, .45))
    pause_map: BoolProperty(
        name="Pause Map",
        default=True,
        description="Draw the pause map and minimap from the level. Floors are found from the rooms, "
                    "or named with Map Floor markers",
    )
    shader_preset: EnumProperty(
        name="Shader Preset",
        items=[
            ("none", "None", "Standard rendering"),
            ("thermal", "Thermal", "Thermal filter"),
            ("nightvision", "Nightvision", "Nightvision green"),
            ("sincity", "Sin City", "High-contrast noir"),
            ("crt", "CRT", "Retro CRT"),
            ("comic", "Comic", "Comic outline"),
        ],
        default="none",
    )
    time_limit: IntProperty(name="Time Limit (s, 0=off)", default=0, min=0, max=7200)
    silent_assassin_only: BoolProperty(name="Silent Assassin Required", default=False)
    suit_only: BoolProperty(name="Suit Only Rule", default=False)
    no_alarms: BoolProperty(name="Fail on Alarm", default=False)
    custom_lua: StringProperty(
        name="Custom Lua Snippet",
        default="",
        description='Runs at the end of the mission. With a script in Mod Files: require("story").start(level)',
    )
    mod_files: StringProperty(
        name="Mod Files",
        subtype="DIR_PATH",
        description="Folder copied into every export and test: Lua modules in scripts, sounds, pictures",
    )
    zone_rules_json: StringProperty(name="Zone Rules JSON", default="{}")

    # Lighting & External Map Wizard settings
    default_ambient: FloatVectorProperty(
        name="Ambient Light",
        subtype="COLOR",
        size=3,
        min=0.0,
        max=1.0,
        default=(0.24, 0.25, 0.29),
    )
    light_scale: FloatProperty(name="Light Bake Scale", default=50.0, min=1.0, max=500.0)
    external_scale_factor: FloatProperty(
        name="Map Scale Multiplier",
        default=1.0,
        min=0.01,
        max=100.0,
        description="Multiply imported external map dimensions (e.g. 2.8 for Sketchfab Dust2)",
    )
    nav_max_slope: FloatProperty(
        name="Max Walkable Slope (deg)",
        default=46.0,
        min=5.0,
        max=70.0,
    )
    nav_clearance: FloatProperty(name="Obstacle Clearance (m)", default=.3, min=.05, max=1.5)
    interior_view: BoolProperty(name="Interior View")
    show_zones: BoolProperty(name="Show security zones", default=True)
    watch_lua: BoolProperty(name="Auto-reload Lua", default=True)
    preview_clip: StringProperty(name="Animation")
    show_access: BoolProperty(name="Reachability", description="Show the last navigation validation in green and red")
    show_collision: BoolProperty(name="Collision", description="Draw solid mesh edges in blue")
    nav_merge_cell: FloatProperty(
        name="Navigation Grid (m)",
        description="Spacing of the floor samples. Use a smaller grid for narrow doorways. Level floor is merged into larger pieces",
        default=0.3,
        min=0.15,
        max=2.0,
    )

    # Viewport overlays
    show_overlays: BoolProperty(name="Show Open Blood Money Overlays", default=True)
    show_cctv_cones: BoolProperty(name="CCTV Vision Cones", default=True)
    animate_patrols: BoolProperty(name="Animate Patrols", description="Scrub or play the timeline to preview generated routines")
    show_patrols: BoolProperty(name="Patrol Routes & Stops", default=True)
    show_links: BoolProperty(name="Trigger / Device Links", default=True)

    # Runtime status / diagnostics / cached metadata
    ps2_imported_mission: StringProperty(name="Imported PS2 Mission", default="")
    detailed_surfaces: BoolProperty(
        name="High-detail surfaces", default=False,
        description="Use indexed GPU meshes, baked lighting and metallic/roughness materials. "
                    "Keep cosmetic bevels out of collision geometry. Requires an updated port")
    budget_cache_json: StringProperty(name="Cached Map Budget JSON", default="")
    diagnostics_json: StringProperty(name="Diagnostics JSON", default="[]")
    diagnostics_filter: StringProperty(name="Filter", options={"SKIP_SAVE"})
    diagnostics_page: IntProperty(name="Page", min=1, default=1, options={"SKIP_SAVE"})
    last_build_dir: StringProperty(name="Last Build Dir", default="")
    last_status: StringProperty(name="Status", default="Ready")


class OBM_MaterialSettings(bpy.types.PropertyGroup):
    surface: EnumProperty(name="Surface", items=surface_types.ITEMS, default="AUTO",
                          description="Decides footsteps, bullet holes, debris and impact sounds")


class OBM_ObjectSettings(bpy.types.PropertyGroup):
    role: EnumProperty(name="Hitman Role", items=ROLE_ITEMS, default="NONE")
    station_preset: EnumProperty(name="Activity", items=smart_objects.ITEMS, default="point")
    station_enter: StringProperty(name="Enter")
    station_idle: StringProperty(name="Idle")
    station_exit: StringProperty(name="Exit")
    station_actor: PointerProperty(name="Sample NPC", type=bpy.types.Object,
                                   poll=lambda self, obj: obj.obm.role in {"WORKER", "GUARD", "TARGET"})
    station_exclusive: BoolProperty(name="One NPC at a Time", default=True)
    station_align: BoolProperty(name="Align to Marker on Arrival", default=True)
    station_radius: FloatProperty(name="Arrival Radius", default=.20, min=.05, max=.75, subtype="DISTANCE")

    # Mesh & Room
    nav_obstacle: BoolProperty(name="Furniture / Obstacle", description="Exclude the object's footprint from generated paths")
    collide: BoolProperty(name="Solid Collision", default=True)
    sight: EnumProperty(
        name="Sight", default="AUTO",
        items=[("AUTO", "By Material", "People see through glass and cut-out materials"),
               ("BLOCK", "Blocks Sight", "Frosted glass, a dense hedge"),
               ("CLEAR", "See Through", "Railings and wire modelled with a solid shape")])
    stops_shots: BoolProperty(name="Stops Shots", default=True,
                              description="Turn off for an invisible barrier that only keeps people in")
    railing: BoolProperty(name="Railing",
                          description="People can be pushed and bodies thrown over it. "
                                      "For a solid railing of 0.7 to 1.05 m with at least 2 m of air behind it")
    breakable: BoolProperty(name="Breakable",
                            description="Shots, blasts and falling bodies break it into pieces. "
                                        "For flat objects such as windows and skylights")
    room_shell: PointerProperty(type=bpy.types.Object)
    ignore_roof: BoolProperty(name="Exclude Roof from Navigation")
    custom_access: BoolProperty(name="Choose allowed disguises")
    allowed_outfits: StringProperty(default="[]")
    room_zone: EnumProperty(name="Security Zone", items=ZONE_ITEMS, default="Public")
    source_mesh: PointerProperty(type=bpy.types.Mesh)
    lightmap: PointerProperty(type=bpy.types.Image)
    reflection: PointerProperty(type=bpy.types.Image)
    reflection_centre: FloatVectorProperty(size=3)
    reflection_probe: PointerProperty(name="Reflection viewpoint", type=bpy.types.Object,
                                      poll=lambda self,obj: obj.type=="LIGHT_PROBE")
    room_outdoor: BoolProperty(name="Outdoor / Open Sky", default=False)
    room_part_of: StringProperty(
        name="Part of Room",
        description="Name of the room this volume belongs to. Several volumes can form an L-shaped room")
    room_zone_only: BoolProperty(
        name="Area Only",
        description="Name an area for permissions and scripts without giving it walls and openings of its own")
    room_environment: BoolProperty(name="Local atmosphere")
    room_tint: FloatVectorProperty(name="Ambient", subtype="COLOR", min=0, max=1, default=(1,1,1))
    room_haze: FloatProperty(name="Haze", min=0, max=1)
    fog_end: FloatProperty(name="Fog distance (0 clear)", min=0, max=2000, subtype="DISTANCE")
    fog_color: FloatVectorProperty(name="Fog colour", subtype="COLOR_GAMMA", min=0, max=1, default=(.61,.68,.76))
    room_sheltered: BoolProperty(name="Shelter from weather", default=True)
    portal_room_a: StringProperty(name="Room A", default="")
    portal_room_b: StringProperty(name="Room B", default="")

    # Actor & Patrol
    actor_template: EnumProperty(name="Actor Preset", items=ACTOR_TEMPLATE_ITEMS, default="guard_rifle")
    actor_role: EnumProperty(
        name="AI Role",
        items=[
            ("guard", "Guard", "Armed guard"),
            ("police", "Police", "Law enforcement"),
            ("civilian", "Civilian", "Civilian"),
            ("vip", "VIP", "High-value civilian"),
            ("target", "Target", "Primary target"),
            ("optional_target", "Optional Target", "Bonus target"),
        ],
        default="guard",
    )
    actor_lua: PointerProperty(
        name="Actor Lua", type=bpy.types.Text,
        description="Setup code for this actor. Overrides its curve until unlinked. Edit in Blender's Text Editor",
    )
    actor_behavior: EnumProperty(
        name="Behaviour",
        items=[
            ("patrol", "Patrol", "Follow patrol curve"),
            ("escort", "Escort", "Escort target/VIP"),
            ("conversation", "Conversation", "Idle conversation"),
            ("schedule", "Schedule", "Timed routine"),
        ],
        default="patrol",
    )
    patrol_curve: PointerProperty(
        name="Patrol Curve",
        type=bpy.types.Object,
        poll=lambda self, obj: obj.type == "CURVE",
    )
    patrol_mode: EnumProperty(
        name="Patrol Mode",
        items=[("return", "Back & Forth (PingPong)", "Walk back along route"), ("loop", "Loop to Start", "Closed loop")],
        default="return",
    )
    patrol_pace: EnumProperty(
        name="Pace",
        items=[("walk", "Walk", "Normal patrol walk"), ("run", "Run", "Jog / run")],
        default="walk",
    )
    patrol_stop_actions_json: StringProperty(
        name="Stop Actions JSON",
        default="{}",
        description='JSON mapping 0-based stop index to {"type":"wait"|"look"|"arrive","seconds":3,"turns":2}',
    )
    objective_title: StringProperty(name="Objective Title", default="Eliminate Target")
    objective_detail: StringProperty(name="Objective Details", default="Eliminate the marked target.")

    # Pickup / Weapon
    pickup_template: EnumProperty(
        name="Item / Weapon",
        items=_pickup_items_callback,
        update=lambda self, _ctx: setattr(self, "pickup_custom_template", self.pickup_template) if self.pickup_template else None,
    )
    pickup_custom_template: StringProperty(
        name="Custom Template Override",
        default="",
        description="Optional exact ZHM3ItemTemplate name if overriding the dropdown",
    )

    # Disguise
    disguise_outfit: EnumProperty(
        name="Outfit",
        items=_outfit_items_callback,
        update=lambda self, _ctx: setattr(self, "disguise_custom_outfit", self.disguise_outfit) if self.disguise_outfit else None,
    )
    disguise_custom_outfit: StringProperty(
        name="Custom Outfit Override",
        default="",
        description="Optional exact outfit template name persisted across Blender sessions",
    )
    disguise_prompt: StringProperty(name="Prompt", default="Put on disguise")

    # CCTV (ranges match tools/port/editor/sandbox.py validation bounds)
    cctv_range: FloatProperty(name="Range (m)", default=12.0, min=1.5, max=40.0)
    cctv_fov: FloatProperty(name="FOV (deg)", default=55.0, min=15.0, max=120.0)
    cctv_sweep: FloatProperty(name="Sweep Angle (deg)", default=70.0, min=0.0, max=120.0)
    cctv_speed: FloatProperty(name="Sweep Speed (deg/s)", default=25.0, min=0.0, max=90.0)
    cctv_alert: EnumProperty(
        name="On Spot 47",
        items=[("alarm", "Trigger Alarm", "Sound alarm"), ("warning", "Warning", "Warn player"), ("fail", "Fail Mission", "Instant fail")],
        default="alarm",
    )
    linked_target: PointerProperty(name="Linked Object", type=bpy.types.Object)

    use_script: PointerProperty(name="On Use Lua", type=bpy.types.Text)
    panel_locked: BoolProperty(name="Starts Locked")
    panel_open: BoolProperty(name="Starts Open")
    panel_delay: FloatProperty(name="Auto-close (0 = manual)", default=0, min=0, max=120, unit="TIME")
    # Files saved before hinge support only have a travel distance.
    panel_motion: EnumProperty(name="Opening", default="SLIDE", items=[
        ("LEFT", "Left hinge", "Swing away from the operator around the local -X edge"),
        ("RIGHT", "Right hinge", "Swing away from the operator around the local +X edge"),
        ("DOUBLE", "Double doors", "Two separate leaves in one mesh, meeting at local X = 0"),
        ("SLIDE", "Sliding", "Move the entire mesh along local X"),
    ])
    panel_swing: EnumProperty(name="Swings", default="AWAY", items=[
        ("AWAY", "Away", "Away from whoever opens it, from either side"),
        ("PLUS", "To local +Y", "Always towards the object's local +Y side"),
        ("MINUS", "To local -Y", "Always towards the object's local -Y side"),
    ])
    panel_slide: FloatProperty(name="Local X Travel (m)", default=1.6, min=-20, max=20)
    switch_action: EnumProperty(name="Action", items=[
        ("toggle", "Toggle", "Toggle a door or light, or call a lift"),
        ("unlock", "Unlock and Open", "Unlock a door and open it"),
        ("lock", "Close and Lock", "Close a door and lock it"),
        ("script", "Lua Only", "Run the On Use script"),
    ])
    switch_label: StringProperty(name="Prompt", default="Use switch", maxlen=70)
    switch_once: BoolProperty(name="One Use")
    lift_speed: FloatProperty(name="Travel speed (m/s)", default=1.6, min=.25, max=6)
    container_hide: BoolProperty(name="Allow Player Hiding", default=True)

    own_model: BoolProperty(name="Own Model", description="The level has a model of its own here. Leaves out the plain one")
    # Container
    container_style: EnumProperty(
        name="Style",
        items=[("Crate", "Crate", ""), ("Dumpster", "Dumpster", ""), ("Closet", "Closet", ""), ("Freezer", "Freezer", "")],
        default="Crate",
    )
    container_capacity: IntProperty(name="Body Capacity", default=2, min=1, max=4)

    # Climbable
    climb_type: EnumProperty(
        name="Climb Type",
        items=[("Ladder", "Ladder", ""), ("Drainpipe", "Drainpipe", ""), ("Balcony", "Balcony", ""), ("Window", "Window", "")],
        default="Ladder",
    )
    climb_height: FloatProperty(name="Height (m)", default=3.4, min=1.0, max=20.0)

    # Device
    device_type: EnumProperty(
        name="Device Type",
        items=[
            ("FuseBox", "Fuse Box", "Cuts linked lights"),
            ("VCR", "CCTV VCR", "Disables/erases linked cameras"),
            ("KeycardReader", "Keycard Reader", "Unlocks linked door"),
            ("SabotageRig", "Sabotage Rig", "Sabotages target object"),
            ("AlarmPanel", "Alarm Panel", "Triggers/silences alarm"),
        ],
        default="VCR",
    )
    device_prompt: StringProperty(name="Prompt", default="Use device")

    # Accident
    accident_type: EnumProperty(
        name="Accident Type",
        items=[
            ("FallingRig", "Falling Rig", "Drop suspended object"),
            ("PoisonSpot", "Poison Spot", "Poison food or drink"),
            ("PushLedge", "Push Ledge", "Push over railing"),
            ("GasLeak", "Gas Leak", "Rig gas explosion"),
            ("ElectricPuddle", "Electric Puddle", "Electrocute water puddle"),
        ],
        default="FallingRig",
    )
    accident_radius: FloatProperty(name="Hazard Radius (m)", default=2.2, min=0.6, max=12.0)

    # Elevator
    elevator_floors: IntProperty(name="Floors", default=2, min=2, max=12)
    elevator_floor_height: FloatProperty(name="Floor Step (m)", default=3.4, min=1.0, max=8.0)
    elevator_roof_hatch: BoolProperty(name="Roof Hatch", default=True)

    # Trigger
    trigger_activation: EnumProperty(
        name="Activation",
        items=[
            ("interact", "Player Interaction (E/F)", "Prompt when nearby"),
            ("enter", "On Entry", "Fires on entering volume"),
            ("exit", "On Exit", "Fires on leaving volume"),
        ],
        default="interact",
    )
    trigger_prompt: StringProperty(name="Prompt", default="Activate")
    trigger_effect: EnumProperty(
        name="Effect",
        items=[
            ("message", "Show Message", "HUD info message"),
            ("warning", "Show Warning", "HUD warning message"),
            ("optional", "Complete Optional Objective", "Optional objective"),
            ("required", "Complete Required Objective", "Required objective"),
            ("fail", "Fail Mission", "Fail contract"),
            ("unlock_door", "Unlock / Open Linked Door", "Operate linked door"),
            ("toggle_light", "Toggle Linked Light", "Toggle dynamic light"),
        ],
        default="message",
    )
    trigger_message: StringProperty(name="Message", default="Activated.")
    trigger_once: BoolProperty(name="Fire Once", default=True)

    # Light, Sound & Camera
    light_dynamic: BoolProperty(name="Dynamic (Lua Switchable)", default=False)
    light_on_start: BoolProperty(name="On at Start", default=True)
    light_range: FloatProperty(name="Range (m)", default=12.0, min=0.4, max=500.0)
    sound_preset: EnumProperty(
        name="Clip Source",
        items=[
            ("hum", "Ventilation Hum (Built-in)", "Built-in synthesized ventilation hum"),
            ("alarm", "Alarm Pulse (Built-in)", "Built-in synthesized alarm pulse"),
            ("wav", "Custom WAV File", "Import PCM WAV file specified below"),
        ],
        default="hum",
    )
    sound_wav: StringProperty(name="WAV Clip", subtype="FILE_PATH", default="")
    sound_volume: FloatProperty(name="Volume", default=0.8, min=0.0, max=2.0)
    sound_range: FloatProperty(name="Audible Range (m)", default=15.0, min=0.5, max=500.0)
    sound_loop: BoolProperty(name="Loop", default=True)
    sound_ambient: BoolProperty(name="Room Ambience", default=False)
    camera_autoplay: BoolProperty(name="Play at Mission Start", default=False)
    camera_duration: FloatProperty(name="Shot Duration (s)", default=4.0, min=0.5, max=120.0)
    camera_hide_hud: BoolProperty(name="Hide HUD", default=True)
    camera_skippable: BoolProperty(name="Skippable", default=True)

    # Door settings (for PS2_DOOR — matches tools/port/editor/doors.py)
    door_initial_state: EnumProperty(
        name="Initial State",
        items=[
            ("IDS_CLOSED", "Closed", "Unlocked and closed"),
            ("IDS_LOCKED", "Locked", "Locked door"),
            ("IDS_OPEN", "Open", "Starts open"),
        ],
        default="IDS_CLOSED",
    )
    door_lockpick: IntProperty(
        name="Lockpick (0=None, 1=Easy, 2=Hard)",
        default=0,
        min=0,
        max=2,
    )
    door_auto_close: BoolProperty(name="Auto-Close", default=True)
    door_swing: EnumProperty(
        name="Swing Direction",
        items=[
            ("Away from operator", "Away from Operator", "Swings away"),
            ("Toward operator", "Toward Operator", "Swings toward"),
            ("Inward", "Inward", "Swings inward"),
            ("Outward", "Outward", "Swings outward"),
        ],
        default="Away from operator",
    )

    # PS2 Campaign provenance & Phase 2 editing state
    ps2_source: StringProperty(name="PS2 Scene Path", default="")
    ps2_geom_nr: IntProperty(name="PS2 Geom Nr", default=-1)
    ps2_room_path: StringProperty(name="PS2 Room Path", default="")
    ps2_orig_loc: FloatVectorProperty(name="PS2 Original Loc", size=3, default=(0.0, 0.0, 0.0))
    ps2_orig_yaw: FloatProperty(name="PS2 Original Yaw", default=0.0)
    ps2_deleted: BoolProperty(name="Deleted from PS2 Scene", default=False)
    ps2_is_guard: BoolProperty(name="PS2 Editable Guard", default=False)
    ps2_orig_door_state: StringProperty(name="PS2 Original Door State", default="IDS_CLOSED")
    ps2_orig_door_lockpick: IntProperty(name="PS2 Original Lockpick", default=0, min=0, max=2)
    ps2_orig_door_auto_close: BoolProperty(name="PS2 Original Auto-Close", default=True)
    ps2_orig_door_swing: StringProperty(name="PS2 Original Door Swing", default="Away from operator")
    ps2_orig_patrol_mode: StringProperty(name="PS2 Original Patrol Mode", default="return")
    ps2_orig_patrol_pace: StringProperty(name="PS2 Original Patrol Pace", default="walk")
    ps2_orig_patrol_etype: StringProperty(name="PS2 Original Patrol Type", default="")
    ps2_orig_route_pts_json: StringProperty(name="PS2 Original Route Points JSON", default="[]")
    ps2_subprims_json: StringProperty(name="PS2 Sub-Prims Metadata JSON", default="[]")
    ps2_mesh_dirty: BoolProperty(
        name="Rebuild PS2 Mesh (Phase 2A)",
        default=False,
        description="Re-pack this edited PS2 shell mesh into .PRM and rebuild its room .OCT on export",
    )
    ps2_route_paths_json: StringProperty(
        name="PS2 Original Waypoint Paths JSON",
        default="[]",
        description="Original PS2 waypoint node paths linked to this campaign guard (Phase 2B)",
    )


CLASSES = (
    OBM_AddonPreferences,
    OBM_SceneSettings,
    OBM_MaterialSettings,
    OBM_ObjectSettings,
)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Scene.obm = PointerProperty(type=OBM_SceneSettings)
    bpy.types.Object.obm = PointerProperty(type=OBM_ObjectSettings)
    bpy.types.Material.obm = PointerProperty(type=OBM_MaterialSettings)
    if _on_load_post not in bpy.app.handlers.load_post:
        bpy.app.handlers.load_post.append(_on_load_post)


def unregister():
    if _on_load_post in bpy.app.handlers.load_post:
        bpy.app.handlers.load_post.remove(_on_load_post)
    del bpy.types.Material.obm
    del bpy.types.Object.obm
    del bpy.types.Scene.obm
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
