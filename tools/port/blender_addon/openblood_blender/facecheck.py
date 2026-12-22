"""Finds and turns faces that look the wrong way. A bake lights their other side, so they come out black."""
import bmesh
import bpy
import numpy as np

from . import lighting, meshcheck, rebake

MOST_RAYS = 400000  # triangles; without rays, only closed and connected surfaces can be judged
EYES = 1.6  # metres above the floor
WORTH = .01  # square metres


def piece(obj):
    """An object's faces in the world, and the polygon of each triangle."""
    mesh = obj.data
    mesh.calc_loop_triangles()
    count = len(mesh.loop_triangles)
    points = np.empty((len(mesh.vertices), 3), dtype=np.float32)
    mesh.vertices.foreach_get("co", points.ravel())
    world = np.array(obj.matrix_world)
    points = points @ world[:3, :3].T + world[:3, 3]
    triangles, material, polygon = np.empty((count, 3), dtype=np.int32), *np.zeros((2, count), dtype=np.int32)
    mesh.loop_triangles.foreach_get("vertices", triangles.ravel())
    mesh.loop_triangles.foreach_get("material_index", material)
    mesh.loop_triangles.foreach_get("polygon_index", polygon)
    if np.linalg.det(world[:3, :3]) < 0:
        triangles = triangles[:, ::-1]
    mats = [slot.material for slot in obj.material_slots] or [None]
    return meshcheck.Piece(obj.name, points, triangles.astype(np.int64), [m.name if m else "no material" for m in mats],
                           np.minimum(material, len(mats) - 1)), polygon


def faults(context, rays=True):
    """The faults of the visible scenery, the largest first, and the polygons of each object's triangles. With a
    navmesh, only what can be seen from it counts."""
    pieces, polygons = [], {}
    for obj in lighting.surfaces(context):
        if obj.modifiers or obj.data.shape_keys:
            continue  # what the modifiers make cannot be turned here
        made, polygons[obj.name] = piece(obj)
        pieces.append(made)
    rays = rays and sum(len(p.triangles) for p in pieces) < MOST_RAYS
    eyes = []
    for obj in context.view_layer.objects:
        if obj.type == "MESH" and obj.obm.role == "NAV" and obj.data.polygons:
            points, counts = rebake.corners(obj.data, obj.matrix_world)
            starts = np.concatenate([[0], np.cumsum(counts)[:-1]])
            eyes.append(np.add.reduceat(points, starts, axis=0) / counts[:, None] + (0, 0, EYES))
    return meshcheck.check(pieces, meshcheck.ray_caster(pieces) if rays else None,
                           eyes=np.concatenate(eyes) if eyes else None), polygons


def summary(found):
    """One line for the end of a bake, or nothing."""
    names = list(dict.fromkeys(f.name for f in found if f.area > WORTH))
    if not names:
        return ""
    return (f"{', '.join(names[:3])}{f' and {len(names) - 3} more' if len(names) > 3 else ''} "
            f"{'has' if len(names) == 1 else 'have'} faces that look the wrong way. See Inspect Scene")


class OBM_OT_turn_faces(bpy.types.Operator):
    bl_idname = "obm.turn_faces"
    bl_label = "Turn Wrong Faces"
    bl_description = "Turn the faces of the selected scenery that show their back, which gets no light"
    bl_options = {"REGISTER", "UNDO"}

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and context.scene.obm.mode == "CUSTOM"

    def execute(self, context):
        found, polygons = faults(context)
        turned, objects = 0, set()
        for fault in found:
            obj = context.scene.objects[fault.name]
            if not obj.select_get() or not obj.data.is_editable:
                continue
            bm = bmesh.new()
            try:
                bm.from_mesh(obj.data)
                bm.faces.ensure_lookup_table()
                wrong = {int(i) for i in polygons[fault.name][fault.triangles]}
                bmesh.ops.reverse_faces(bm, faces=[bm.faces[i] for i in wrong])
                bm.to_mesh(obj.data)
            finally:
                bm.free()
            obj.data.update()
            turned += len(wrong)
            objects.add(obj.name)
        self.report({"INFO"}, f"Turned {turned} faces of {len(objects)} objects" if turned
                    else "No selected scenery has faces that look the wrong way")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(OBM_OT_turn_faces)


def unregister():
    bpy.utils.unregister_class(OBM_OT_turn_faces)
