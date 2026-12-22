"""Open Blood Money sidebar sidebar UI in Blender's 3D Viewport."""

from __future__ import annotations

import json
import bpy

from . import external_wizard, ops_create, surface_types


class OBM_OT_select_diagnostic_object(bpy.types.Operator):
    bl_idname = "obm.select_diagnostic_object"
    bl_label = "Select Issue Object"
    bl_description = "Select and focus the object referenced by this diagnostic issue"

    object_name: bpy.props.StringProperty()

    def execute(self, context):
        obj = context.scene.objects.get(self.object_name) or bpy.data.objects.get(self.object_name)
        if obj is None or obj.name not in context.view_layer.objects:
            self.report({"WARNING"}, f"Object '{self.object_name}' is not in the active view layer.")
            return {"CANCELLED"}
        ops_create.select_only(context, obj)
        return {"FINISHED"}


class OBM_PT_main(bpy.types.Panel):
    bl_label = "Open Blood Money"
    bl_idname = "OBM_PT_main"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"

    def draw(self, context):
        layout = self.layout
        obm_s = context.scene.obm

        col = layout.column(align=True)
        col.prop(obm_s, "mode", text="")

        if obm_s.mode == "CAMPAIGN":
            box = layout.box()
            box.label(text="PS2 Campaign Mission", icon="FILE_3D")
            box.prop(obm_s, "mission_code", text="")
            box.operator("obm.import_ps2_mission", icon="IMPORT")
            if obm_s.ps2_imported_mission and obm_s.ps2_imported_mission != obm_s.mission_code:
                box.label(
                    text=f"Scene imported from {obm_s.ps2_imported_mission} (re-import for {obm_s.mission_code})",
                    icon="ERROR",
                )
        else:
            box = layout.box()
            box.label(text="Custom Mission / Ported Map", icon="WORLD")
            box.prop(obm_s, "level_title")
            box.operator("obm.new_empty_level", icon="ADD")
            row = box.row(align=True)
            row.operator("obm.interior_view", icon="SHADING_TEXTURE", depress=obm_s.interior_view).enabled = True
            row.operator("obm.interior_view", text="Show Ceilings", icon="HOME").enabled = False
            if context.workspace.name != "Open Blood Money":
                box.operator("obm.workspace", icon="WORKSPACE")

        # Build & Playtest controls
        play_box = layout.box()
        custom = obm_s.mode == "CUSTOM"
        play_box.label(text="Export & Playtest" if custom else "Build & Playtest", icon="PLAY")
        if custom:
            play_box.prop(obm_s, "detailed_surfaces")
        row = play_box.row(align=True)
        row.scale_y = 1.35
        op = row.operator("obm.build_and_playtest", text="Playtest Mod" if custom else "Build & Playtest", icon="PLAY")
        op.from_cursor = False
        op.build_only = False

        row2 = play_box.row(align=True)
        op_cur = row2.operator("obm.build_and_playtest", text="Play From Cursor", icon="PIVOT_CURSOR")
        op_cur.from_cursor = True
        op_cur.build_only = False
        op_bld = row2.operator("obm.build_and_playtest", text="Export Locally" if custom else "Build Only", icon="PACKAGE")
        op_bld.from_cursor = False
        op_bld.build_only = True

        row3 = play_box.row(align=True)
        row3.operator("obm.validate_scene", icon="CHECKMARK")
        if obm_s.mode == "CUSTOM":
            row3.operator("obm.export_level_mod", text="Export Mod", icon="EXPORT")

        if obm_s.last_status:
            layout.label(text=obm_s.last_status, icon="INFO")


class OBM_PT_create(bpy.types.Panel):
    bl_label = "Create & Place"
    bl_idname = "OBM_PT_create"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"

    def draw(self, context):
        layout = self.layout
        obm_s = context.scene.obm

        if obm_s.mode == "CUSTOM":
            box = layout.box()
            box.label(text="Game Library", icon="ASSET_MANAGER")
            box.prop(obm_s, "drop_role")
            from . import kits
            kits.controls(layout)
            row = box.row(align=True)
            row.operator("obm.show_models", text="Preview NPCs", icon="ARMATURE_DATA")
            row.operator("obm.build_library", text="Build Library", icon="ASSET_MANAGER")
            box.prop(obm_s, "asset_mission")
            grid = box.grid_flow(columns=2, align=True)
            from .workflow import ROLES
            for role, label in (("", "Find a Prop"), ("PICKUP", "Pickup"), ("DISGUISE", "Outfit"),
                                ("WORKER", "Civilian"), ("GUARD", "Guard"), ("TARGET", "Target")):
                op = grid.operator("obm.place_asset", text=label, icon="VIEWZOOM")
                op.kind = ROLES.get(role, "prop")
                op.new_role = role
            box = layout.box()
            row = box.row()
            row.label(text="Walkable Areas", icon="MOD_PHYSICS")
            row.prop(obm_s, "show_overlays", text="Overlays", toggle=True)
            box.prop(obm_s, "nav_clearance")
            box.prop(obm_s, "nav_merge_cell")
            box.operator("obm.regenerate_navmesh", text="Generate from Geometry")
            row = box.row(align=True)
            row.active = obm_s.show_overlays
            row.prop(obm_s, "show_access", toggle=True)
            row.prop(obm_s, "show_collision", toggle=True)
            box.operator("obm.validate_scene", text="Check Routes & Access")
            box = layout.box()
            box.label(text="Architecture", icon="HOME")
            row = box.row(align=True)
            row.operator("obm.add_room", text="Room", icon="MESH_CUBE")
            row.operator("obm.stack_story", text="Stack Above", icon="SORT_DESC")
            row = box.row(align=True)
            row.operator("obm.add_stairs", text="Stairs / Ramp", icon="MOD_ARRAY")
            row.operator("obm.add_portal", text="Portal", icon="MESH_PLANE")
            row.operator("obm.add_map_floor", text="Map Floor", icon="EMPTY_SINGLE_ARROW")

        box = layout.box()
        box.label(text="Actors & Patrols", icon="ARMATURE_DATA")
        grid = box.grid_flow(columns=2, align=True)
        actor_buttons = (
            (("START", "47 Start"), ("EXIT", "Exit"), ("TARGET", "Target"), ("GUARD", "Guard"), ("WORKER", "Civilian"))
            if obm_s.mode == "CUSTOM"
            else (("GUARD", "Add Guard"), ("WORKER", "Add Civilian"))
        )
        for role, label in actor_buttons:
            op = grid.operator("obm.add_entity", text=label)
            op.role = role
        row = box.row(align=True)
        row.operator("obm.create_patrol_curve", text="Patrol Spline", icon="CURVE_PATH")
        row.operator("obm.snap_patrol_to_floor", text="Snap Floor", icon="SNAP_ON")
        if obm_s.mode == "CUSTOM":
            row = box.row(align=True)
            for kind in ("chair", "desk", "point"):
                row.operator("obm.station", text=kind.title()).kind = kind
            box.operator("obm.draw_route", icon="GREASEPENCIL")
            box.prop(obm_s, "animate_patrols", toggle=True, icon="PLAY")

        box = layout.box()
        if obm_s.mode == "CUSTOM":
            row = box.row()
            row.label(text="Interactions", icon="LINKED")
            row.prop(obm_s, "show_links", text="Links", toggle=True)
            grid = box.grid_flow(columns=2, align=True)
            for role, name in (("DOOR", "Door"), ("SWITCH", "Switch"), ("ELEVATOR", "Elevator"), ("CONTAINER", "Container")):
                grid.operator("obm.add_entity", text=name).role = role
            box = layout.box()
        row_h = box.row()
        row_h.label(text="Weapons, Pickups & Stealth", icon="TOOL_SETTINGS")
        if obm_s.mode == "CAMPAIGN":
            row_h.operator("obm.refresh_catalog", text="", icon="FILE_REFRESH")
        grid = box.grid_flow(columns=2, align=True)
        for role, label in (
            ("PICKUP", "Weapon/Item"),
            ("DISGUISE", "Disguise"),
            ("CCTV", "CCTV Cam"),
            ("CONTAINER", "Container"),
            ("CLIMBABLE", "Climbable"),
            ("DEVICE", "Device"),
            ("ACCIDENT", "Accident"),
            ("ELEVATOR", "Elevator"),
        ):
            if obm_s.mode == "CUSTOM" and role in {"ELEVATOR", "CONTAINER"}:
                continue
            op = grid.operator("obm.add_entity", text=label)
            op.role = role

        box = layout.box()
        box.label(text="Logic, Lights & Media", icon="LIGHT")
        grid = box.grid_flow(columns=2, align=True)
        for role, label in (("TRIGGER", "Trigger"), ("LIGHT", "Light"), ("SOUND", "Sound"), ("CAMERA", "Camera")):
            op = grid.operator("obm.add_entity", text=label)
            op.role = role


class OBM_PT_inspector(bpy.types.Panel):
    bl_label = "Selected Object"
    bl_idname = "OBM_PT_inspector"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"

    def draw(self, context):
        layout = self.layout
        obj = context.active_object
        if obj is None:
            layout.label(text="Select an object to inspect")
            return

        obm = obj.obm
        layout.label(text=f"{obj.name}", icon="OBJECT_DATA")
        if obj.get("obm_asset"):
            layout.label(text=f"{obj.get('obm_source', '')} / {obj['obm_asset']}")
            layout.prop(obj, '["obm_solid"]', text="Collision")
            return
        layout.prop(obm, "role")
        role = obm.role
        from .workflow import draw_source
        library = draw_source(layout, context, obj)

        if role in {"DOOR", "SWITCH", "CONTAINER", "ELEVATOR"} and context.scene.obm.mode == "CUSTOM":
            layout.prop(obm, "use_script")
            if not obm.use_script:
                layout.operator("obm.use_script", icon="TEXT")
            layout.operator("obm.save_preset", icon="ASSET_MANAGER")
        if role == "STATION":
            from . import smart_objects
            smart_objects.draw(context, layout, obj)
        elif role == "DOOR":
            layout.prop(obm, "panel_motion")
            if obm.panel_motion == "SLIDE":
                layout.prop(obm, "panel_slide")
            else:
                layout.prop(obm, "panel_swing")
                layout.prop(context.scene.obm, "preview_swing")
                if context.scene.obm.preview_swing:
                    layout.prop(context.scene.obm, "swing", slider=True)
                    if not context.scene.obm.show_overlays:
                        layout.prop(context.scene.obm, "show_overlays")
            for key in ("panel_locked", "panel_open", "panel_delay"):
                layout.prop(obm, key)
        elif role == "SWITCH":
            layout.prop(obm, "switch_label")
            layout.prop(obm, "switch_action")
            if obm.switch_action != "script":
                layout.prop(obm, "linked_target", text="Target")
            layout.prop(obm, "switch_once")
        elif role in ("NONE", "MESH"):
            layout.prop(obm, "collide")
            if obm.collide:
                layout.prop(obm, "nav_obstacle")
                layout.prop(obm, "ignore_roof")
                if context.scene.obm.mode == "CUSTOM":
                    layout.prop(obm, "sight")
                    layout.prop(obm, "stops_shots")
                    layout.prop(obm, "breakable")
                    layout.prop(obm, "railing")
            if context.scene.obm.mode == "CUSTOM":
                surface_types.draw(layout, obj)
        elif role == "ROOM":
            from . import routines
            layout.prop(obm, "room_part_of")
            if not obm.room_part_of:
                layout.prop(obm, "room_zone_only")
            layout.prop(obm, "room_zone")
            routines.draw_permissions(context, layout, obm)
            layout.prop(obm, "room_outdoor")
            layout.prop(obm, "room_environment")
            if obm.room_environment:
                layout.prop(obm, "room_tint")
                layout.prop(obm, "room_haze")
                layout.prop(obm, "fog_end")
                if obm.fog_end:
                    layout.prop(obm, "fog_color")
                layout.prop(obm, "room_sheltered")
                layout.operator("obm.room_sound")
            layout.operator("obm.stack_story", icon="SORT_DESC")
        elif role == "PORTAL":
            layout.prop(obm, "portal_room_a")
            layout.prop(obm, "portal_room_b")
        elif role in ("GUARD", "WORKER", "TARGET"):
            if not library and role != "WORKER":
                layout.prop(obm, "actor_template")
            layout.prop(obm, "actor_role")
            layout.prop(obj, "obm_routine")
            layout.operator("obm.routine", icon="NODETREE")
            if library:
                layout.prop(obm, "actor_lua")
                if obm.actor_lua:
                    layout.label(text="Lua overrides nodes and curve", icon="TEXT")
                else:
                    layout.label(text="Routine overrides curve" if obj.obm_routine else "Patrol from curve" if obm.patrol_curve else "Idle until scripted")
                    layout.operator("obm.create_actor_lua", icon="TEXT")
            else:
                layout.prop(obm, "actor_behavior")
            if not library or not (obm.actor_lua or obj.obm_routine):
                layout.prop(obm, "patrol_curve")
                if obm.patrol_curve:
                    layout.prop(obm, "patrol_mode")
                    layout.prop(obm, "patrol_pace")
                row = layout.row(align=True)
                row.operator("obm.create_patrol_curve", text="Edit Spline", icon="CURVE_PATH")
                if obm.patrol_curve:
                    row.operator("obm.set_stop_action", text="Stop Action", icon="TIME")
                    if library:
                        from .patrols import stops
                        actions = json.loads(obm.patrol_stop_actions_json or "{}")
                        box = layout.box()
                        box.label(text="Waypoint actions")
                        for i, point in enumerate(stops(obj)):
                            action = actions.get(str(i), {})
                            label = {"look": f"Look ×{action.get('turns')}", "wait": f"Wait {action.get('seconds')}s",
                                     "arrive": "Arrive precisely"}.get(action.get("type"), "Pass through")
                            op = box.operator("obm.set_stop_action", text=f"{i}   {label}   ·   {point.z:.1f} m", icon="TIME")
                            op.stop_index = i
            if role == "TARGET":
                layout.prop(obm, "objective_title")
                layout.prop(obm, "objective_detail")
        elif role == "EXIT":
            layout.prop(obm, "objective_title")
            layout.prop(obm, "objective_detail")
        elif role == "PICKUP":
            if not library:
                layout.prop(obm, "pickup_template")
            if not library or not obj.get("obm_kind"):
                layout.prop(obm, "pickup_custom_template")
        elif role == "DISGUISE":
            if not library:
                layout.prop(obm, "disguise_outfit")
            if not library or not obj.get("obm_kind"):
                layout.prop(obm, "disguise_custom_outfit")
            if context.scene.obm.mode != "CUSTOM":
                layout.prop(obm, "disguise_prompt")
            else:
                layout.label(text="Uses the game’s outfit name and animation")
        elif role == "CCTV":
            layout.prop(obm, "own_model")
            layout.prop(obm, "cctv_range")
            layout.prop(obm, "cctv_fov")
            layout.prop(obm, "cctv_sweep")
            layout.prop(obm, "cctv_speed")
            layout.prop(obm, "cctv_alert")
            layout.prop(obm, "linked_target", text="Linked VCR")
        elif role == "CONTAINER":
            layout.prop(obm, "own_model")
            layout.prop(obm, "container_style")
            layout.prop(obm, "container_capacity")
            if obm.container_style == "Closet":
                layout.prop(obm, "container_hide")
        elif role == "CLIMBABLE":
            layout.prop(obm, "own_model")
            layout.prop(obm, "climb_type")
            layout.prop(obm, "climb_height")
        elif role == "DEVICE":
            layout.prop(obm, "own_model")
            layout.prop(obm, "device_type")
            layout.prop(obm, "device_prompt")
            layout.prop(obm, "linked_target", text="Target")
        elif role == "ACCIDENT":
            layout.prop(obm, "own_model")
            layout.prop(obm, "accident_type")
            layout.prop(obm, "accident_radius")
            layout.prop(obm, "linked_target", text="Trigger Device / Target")
        elif role == "ELEVATOR":
            layout.prop(obm, "lift_speed")
            layout.prop(obm, "elevator_floors")
            layout.prop(obm, "elevator_floor_height")
            layout.prop(obm, "elevator_roof_hatch")
            if not obj.children:
                layout.label(text="Parent meshes to it for your own cab", icon="INFO")
        elif role == "TRIGGER":
            layout.prop(obm, "trigger_activation")
            layout.prop(obm, "trigger_prompt")
            layout.prop(obm, "trigger_effect")
            layout.prop(obm, "trigger_message")
            layout.prop(obm, "trigger_once")
            layout.prop(obm, "linked_target", text="Target")
        elif role == "LIGHT":
            layout.prop(obm, "light_dynamic")
            if obm.light_dynamic:
                layout.prop(obm, "light_on_start")
            layout.prop(obm, "light_range")
        elif role == "SOUND":
            layout.prop(obm, "sound_preset")
            if obm.sound_preset == "wav":
                layout.prop(obm, "sound_wav")
            layout.prop(obm, "sound_volume")
            layout.prop(obm, "sound_range")
            layout.prop(obm, "sound_loop")
            layout.prop(obm, "sound_ambient")
        elif role == "CAMERA":
            layout.prop(obm, "camera_autoplay")
            layout.prop(obm, "camera_duration")
            layout.prop(obm, "camera_hide_hud")
            layout.prop(obm, "camera_skippable")
            layout.prop(obm, "linked_target", text="Track Subject")
        elif role == "PS2_DOOR":
            layout.prop(obm, "door_initial_state")
            layout.prop(obm, "door_lockpick")
            layout.prop(obm, "door_swing")
            layout.prop(obm, "door_auto_close")
            row = layout.row(align=True)
            row.operator("obm.delete_ps2_object", text="Delete Safely", icon="TRASH")
            row.operator("obm.reset_ps2_object", text="Reset PS2", icon="LOOP_BACK")
        elif role == "PS2_PROP":
            row = layout.row(align=True)
            row.operator("obm.delete_ps2_object", text="Delete Safely", icon="TRASH")
            row.operator("obm.reset_ps2_object", text="Reset PS2", icon="LOOP_BACK")
        elif role == "PS2_GUARD":
            if not obm.ps2_is_guard:
                layout.label(text="Stock NPC (patrol editable; spawn fixed)", icon="INFO")
            layout.prop(obm, "patrol_curve")
            if obm.patrol_curve is not None:
                layout.prop(obm, "patrol_mode")
                layout.prop(obm, "patrol_pace")
                layout.operator("obm.create_patrol_curve", text="Edit Stock Route", icon="CURVE_PATH")
            layout.operator("obm.reset_ps2_object", text="Reset Spawn to PS2", icon="LOOP_BACK")
        elif role == "PS2_SHELL":
            layout.label(text="PS2 Building Geometry (Phase 2A)", icon="MOD_BUILD")
            layout.prop(obm, "ps2_mesh_dirty")
            row = layout.row(align=True)
            row.operator("obm.mark_ps2_mesh_dirty", text="Mark Edited", icon="EDITMODE_HLT")
            row.operator("obm.delete_ps2_object", text="Hide Shell", icon="TRASH")
            layout.operator("obm.reset_ps2_object", text="Reset PS2 Shell", icon="LOOP_BACK")


class OBM_PT_external_wizard(bpy.types.Panel):
    bl_label = "External Map Porter (de_dust2 / FBX / GLB)"
    bl_idname = "OBM_PT_external_wizard"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"
    bl_options = {"DEFAULT_CLOSED"}

    def draw(self, context):
        layout = self.layout
        obm_s = context.scene.obm

        box = layout.box()
        row = box.row(align=True)
        row.label(text="Map Budget", icon="MESH_DATA")
        row.operator("obm.audit_map_budget", text="Refresh", icon="FILE_REFRESH")
        budget = None
        if obm_s.budget_cache_json:
            try:
                budget = json.loads(obm_s.budget_cache_json)
            except Exception:
                budget = None
        if isinstance(budget, dict) and "triangles" in budget:
            size_m = budget.get("size_m") or (0, 0, 0)
            box.label(text="Last export" if budget.get("exported") else "Scene estimate")
            tris = budget["triangles"]
            geometry, textures, glb = external_wizard.world_limits(obm_s)
            limit = (geometry * 3 - budget.get("room_vertices", 0)) // 3
            box.label(text=f"{tris:,} / {limit:,} triangles", icon="ERROR" if tris > limit else "MESH_DATA")
            for key, label, cap in (("texture_bytes", "textures", textures), ("glb_bytes", "GLB", glb)):
                if key in budget:
                    mib = budget[key] / 1024**2
                    box.label(text=f"{mib:.2f} / {cap} MiB {label}", icon="ERROR" if mib > cap else "IMAGE_DATA")
            box.label(text=f"{budget['mesh_count']} meshes • {budget['images']} images")
            box.label(text=f"{size_m[0]} × {size_m[1]} × {size_m[2]} m")
        else:
            box.label(text="Click Refresh to measure meshes & textures")

        layout.operator("obm.spawn_scale_reference", icon="OUTLINER_OB_ARMATURE")
        layout.prop(obm_s, "external_scale_factor")
        layout.prop(obm_s, "nav_max_slope")
        layout.prop(obm_s, "nav_merge_cell")

        col = layout.column(align=True)
        col.scale_y = 1.2
        col.operator("obm.prepare_external_map", icon="SHADERFX")
        col.operator("obm.regenerate_navmesh", icon="MESH_GRID")


class OBM_PT_lighting(bpy.types.Panel):
    bl_label = "Bake Lighting"
    bl_idname = "OBM_PT_lighting"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"
    bl_options = {"DEFAULT_CLOSED"}

    @classmethod
    def poll(cls, context):
        return context.scene.obm.mode == "CUSTOM"

    def draw(self, context):
        from . import lighting, rebake, reflections
        layout = self.layout
        settings = context.scene.obm
        layout.use_property_split = True
        if settings.detailed_surfaces:
            layout.prop(settings, "bake_method")
            if settings.bake_method == "LIGHTMAP":
                layout.prop(settings, "lightmap_size")
                layout.prop(settings, "lightmap_denoise")
            layout.prop(settings, "reflections")
            if settings.reflections:
                layout.prop(settings, "reflection_size")
        else:
            layout.prop(settings, "detailed_surfaces", text="Enable GI Lightmaps")
        layout.prop(settings, "bake_samples")
        layout.prop(settings, "bake_indirect")
        if settings.bake_indirect:
            layout.prop(settings, "bake_bounces")
        layout.prop(settings, "bake_contact")
        if settings.bake_contact:
            layout.prop(settings, "bake_distance")
        layout.prop(settings, "default_ambient", text="Shadow Fill")
        layout.prop(settings, "light_scale", text="Light Scale")
        layout.prop(settings, "bake_reuse")
        if settings.bake_reuse:
            layout.prop(settings, "bake_cache")
        layout.use_property_split = False
        if context.mode != 'OBJECT':
            layout.label(text="Switch to Object Mode", icon="INFO")
        row = layout.row(align=True)
        row.operator("obm.bake_lighting", text="Bake Visible", icon="LIGHT").selected_only = False
        row.operator("obm.bake_lighting", text="Bake Selected").selected_only = True
        if reflections.wanted(settings):
            count = sum(bool(owner.reflection) for owner in [settings, *(r.obm for r in reflections.rooms(context))])
            layout.operator("obm.bake_reflections", icon="NODE_MATERIAL",
                            text=f"Bake Reflections Only ({count} baked)" if count else "Bake Reflections Only")
        box = layout.box()
        if context.active_object and context.active_object.obm.source_mesh:
            box.operator("obm.restore_materials")
        else:
            box.prop(settings, "map_size")
            if context.active_object and context.active_object.type=="MESH":
                box.prop(context.active_object.obm, "reflection_probe")
            box.operator("obm.texture_bake")
        box.operator("obm.add_probe")
        visible = list(lighting.surfaces(context))
        count = sum(lighting.has_bake(o) for o in visible)
        layout.label(text=f"{count} of {len(visible)} visible meshes baked")
        row = layout.row(align=True)
        preview = lighting.previewing(context.space_data)
        row.enabled = bool(count or preview)
        row.operator("obm.preview_lighting", text="View Textures" if preview else "View Lighting",
                     icon="SHADING_SOLID", depress=preview)
        row.operator("obm.clear_lighting", text="Clear…", icon="X")
        layout.label(text="Rebake after moving lights or scenery.", icon="INFO")
        if settings.bake_reuse and not rebake.folder(settings):
            layout.label(text="Save the file so that later bakes take less time.")
        if settings.detailed_surfaces and settings.bake_method == "LIGHTMAP":
            layout.label(text="Large selections split across lightmaps.")
            layout.label(text="Bake rooms separately for finer shadows.")
            if context.active_object and context.active_object.obm.lightmap:
                layout.label(text=context.active_object.obm.lightmap.name, icon="IMAGE_DATA")
        else:
            layout.label(text="Shadows are sampled at face corners.")


class OBM_PT_studio(bpy.types.Panel):
    bl_label = "Mission Studio & Overlays"
    bl_idname = "OBM_PT_studio"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"
    bl_options = {"DEFAULT_CLOSED"}

    def draw(self, context):
        layout = self.layout
        obm_s = context.scene.obm

        box = layout.box()
        box.label(text="Rules & Briefing", icon="TEXT")
        if obm_s.mode == "CUSTOM":
            box.prop(obm_s, "briefing_text")
            box.prop(obm_s, "level_picture")
        box.prop(obm_s, "intel_hints")
        box.prop(obm_s, "time_limit")
        row = box.row(align=True)
        row.prop(obm_s, "silent_assassin_only", text="SA")
        row.prop(obm_s, "suit_only", text="Suit")
        row.prop(obm_s, "no_alarms", text="No Alarm")

        box = layout.box()
        box.label(text="Atmosphere & Lighting", icon="WORLD_DATA")
        box.prop(obm_s, "weather")
        box.prop(obm_s, "weather_intensity")
        box.prop(obm_s, "haze")
        box.prop(obm_s, "fog_end")
        if obm_s.fog_end:
            box.prop(obm_s, "fog_color")
        box.prop(obm_s, "time_of_day")
        box.prop(obm_s, "sky_custom")
        if obm_s.sky_custom:
            row = box.row(align=True)
            for key in ("sky_zenith", "sky_horizon", "sky_ground"):
                row.prop(obm_s, key, text="")
        box.prop(obm_s, "shader_preset")
        if obm_s.mode == "CUSTOM":
            box.prop(obm_s, "pause_map")
            box.prop(obm_s, "texture_limit")
        box.prop(obm_s, "custom_lua")
        if obm_s.mode == "CUSTOM":
            box.prop(obm_s, "mod_files")

        box = layout.box()
        box.label(text="Viewport Overlays (Scrub Timeline!)", icon="OVERLAY")
        box.prop(obm_s, "show_overlays")
        if obm_s.show_overlays:
            row = box.row(align=True)
            row.prop(obm_s, "show_cctv_cones", text="CCTV")
            row.prop(obm_s, "show_patrols", text="Patrols")
            row.prop(obm_s, "show_links", text="Links")


class OBM_PT_diagnostics(bpy.types.Panel):
    bl_label = "Diagnostics"
    bl_idname = "OBM_PT_diagnostics"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_parent_id = "OBM_PT_main"
    bl_options = {"DEFAULT_CLOSED"}

    def draw(self, context):
        layout = self.layout
        layout.operator("obm.validate_scene", icon="CHECKMARK")
        if context.scene.obm.mode == "CUSTOM":
            from . import review
            review.controls(context, layout)
        try:
            issues = json.loads(context.scene.obm.diagnostics_json or "[]")
        except Exception:
            issues = []
        if not issues:
            layout.label(text="No issues reported", icon="CHECKMARK")
            return
        settings = context.scene.obm
        layout.prop(settings, "diagnostics_filter", icon="VIEWZOOM")
        query = settings.diagnostics_filter.casefold()
        issues = [i for i in issues if query in (i.get("object","")+" "+i["message"]).casefold()]
        pages = max(1,(len(issues)+14)//15)
        page = min(pages,settings.diagnostics_page)
        if pages > 1:
            layout.prop(settings,"diagnostics_page",text=f"Page {page} of {pages}")
        for row in issues[(page-1)*15:page*15]:
            if row.get("object"):
                layout.label(text=row["object"])
            r = layout.row(align=True)
            icon = "ERROR" if row.get("severity") == "error" else "INFO"
            r.label(text=row.get("message", ""), icon=icon)
            if row.get("object"):
                op = r.operator("obm.select_diagnostic_object", text="", icon="RESTRICT_SELECT_OFF")
                op.object_name = row["object"]


CLASSES = (
    OBM_OT_select_diagnostic_object,
    OBM_PT_main,
    OBM_PT_create,
    OBM_PT_lighting,
    OBM_PT_inspector,
    OBM_PT_external_wizard,
    OBM_PT_studio,
    OBM_PT_diagnostics,
)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
