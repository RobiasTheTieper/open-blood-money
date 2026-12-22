"""The game's people for an animation editor: 47's bones, body and stock animations.

Reads them from the player's own copy of the game (`read_person`) and changes between the
game's bones and Blender's: metres, z up, facing -y, with y along each bone where the game has
x. Everything here is arrays, frames x bones; openblood_blender/animation.py makes the rig.
"""
import math
import os
import sys
from dataclasses import dataclass, field

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(_HERE))))

from tools.port.scene import anim_pose  # noqa: E402

FPS = 25
STAND = "Hero/Hero#Stand_Do_Nothing"      # in every scene
_BONE_AXES = np.array((0.0, 0.0, -math.sqrt(0.5), math.sqrt(0.5)))   # x along the bone to y along the bone


@dataclass
class Person:
    skeleton: anim_pose.Skeleton
    database: object                                 # anm.AnimationDatabase
    parts: list = field(default_factory=list)        # dicts: positions, uvs, triangles, bones, weights, texture
    images: dict = field(default_factory=dict)       # texture id: (width, height, rgba)

    def __post_init__(self):
        self._stand = None

    @property
    def stand(self):
        """The body state of a person who does nothing, for what an animation leaves alone."""
        if self._stand is None:
            self._stand = anim_pose.sample(self.database, self.find(STAND)).state
        return self._stand

    def names(self):
        """The animations of people with a body state, `Hero/Hero#Unlock_Door`, sorted."""
        return sorted({name_of(h) for h in self.database.headers if usable(h)}, key=str.casefold)

    def find(self, name):
        for header in self.database.headers:
            if name_of(header).casefold() == name.casefold() and usable(header):
                return header
        raise KeyError(f"no animation '{name}'")

    def bones_of(self, header):
        """(quaternions, positions, bone ids it animates) of a stock animation, each bone in its parent's space."""
        clip = anim_pose.sample(self.database, header, self.stand)
        quats, positions = anim_pose.pose(self.skeleton, clip)
        if clip.ground is not None:
            quats[:, 0], positions[:, 0] = clip.ground
        else:
            quats[:, 0], positions[:, 0] = (0.0, 0.0, 0.0, 1.0), 0.0
        return quats, positions, clip


def name_of(header):
    return header["name"].split(":", 1)[-1]


def usable(header):
    discrete, uncompressed = 0x04000000, 0x10
    return (header["m_Mask"] & 4 and not header["m_Mask"] & (discrete | uncompressed)
            and header["m_StateOffset"] != -1 and header["m_Frames"] > 1)


def read_person(source, mission="M01", body=True):
    """47 and the animations of a mission. `source` is a disc image or a pc_source.PcInstall."""
    from tools.port.editor import missions
    from tools.port.scene import anm, build_scene, prm, tex
    builder = missions.read_mission_scene(source, mission)
    handles = [node.compiled.prim for _, node in builder.root.walk()
               if node.compiled is not None and node.compiled.prim and build_scene.class_of(node) == "ZHitman3"]
    skeletons = [s for s in (anim_pose.read_skeleton(builder.prims, h) for h in handles) if s]
    if not skeletons:
        raise ValueError(f"{mission} has no 47 to animate")
    person = Person(skeletons[0], anm.parse(builder.raw["ANM"]).database)
    if not body:
        return person
    near = 1
    for sub in prm.decode_mesh(builder.prims, person.skeleton.prim):
        material, vertices = sub["material"], sub["vertices"]
        if not material["lLODControl"] & near or not material["lTextureId"] or not vertices:
            continue
        person.parts.append(dict(
            positions=np.array([v["p"] for v in vertices], float), uvs=np.array([v["uv"] for v in vertices], float),
            triangles=np.array([t[:3] for t in sub["triangles"]], int).reshape(-1, 3),
            bones=np.array([v["bones"] for v in vertices], int), weights=np.array([v["weights"] for v in vertices], float) / 255.0,
            texture=material["lTextureId"]))
    try:
        person.images = tex.images(builder.textures, {p["texture"] for p in person.parts})
    except KeyError:
        pass                                          # a plain body will do
    return person


# ---------------------------------------------------------------------------
# Axes. Blender's x, y, z are the game's x, z, y, which mirrors every turn.

def _swap(quats):
    return np.asarray(quats, float)[..., (0, 2, 1, 3)] * (-1.0, -1.0, -1.0, 1.0)


def matrices(quats, positions):
    """4 x 4 matrices, column vectors."""
    out = np.zeros(np.shape(positions)[:-1] + (4, 4))
    for axis in range(3):
        out[..., :3, axis] = anim_pose.qrot(quats, np.eye(3)[axis])
    out[..., :3, 3] = positions
    out[..., 3, 3] = 1.0
    return out


def quaternions(m):
    """The rotation of 4 x 4 or 3 x 3 matrices, without their scale."""
    m = np.asarray(m, float)[..., :3, :3]
    x, y = anim_pose._unit(m[..., :, 0]), m[..., :, 1]
    y = anim_pose._unit(y - x * np.sum(x * y, -1, keepdims=True))
    z = np.cross(x, y)
    trace = np.stack((x[..., 0] - y[..., 1] - z[..., 2], y[..., 1] - x[..., 0] - z[..., 2],
                      z[..., 2] - x[..., 0] - y[..., 1], x[..., 0] + y[..., 1] + z[..., 2]), -1)
    a, b, c = y[..., 2] - z[..., 1], z[..., 0] - x[..., 2], x[..., 1] - y[..., 0]
    d, e, f = x[..., 1] + y[..., 0], z[..., 0] + x[..., 2], y[..., 2] + z[..., 1]
    one = 1.0 + trace
    options = np.stack((np.stack((one[..., 0], d, e, a), -1), np.stack((d, one[..., 1], f, b), -1),
                        np.stack((e, f, one[..., 2], c), -1), np.stack((a, b, c, one[..., 3]), -1)), -2)
    best = np.argmax(trace, -1)
    return anim_pose.qnorm(np.take_along_axis(options, best[..., None, None], -2)[..., 0, :])


def bones_to_blender(skeleton, quats, positions):
    """Matrices of every bone in the armature's space, for bones in their parents' space."""
    out_q, out_p = np.array(quats, float), np.array(positions, float)
    for bone, parent in enumerate(skeleton.parents):
        if parent >= 0:
            out_q[:, bone] = anim_pose.qmul(out_q[:, parent], quats[:, bone])
            out_p[:, bone] = anim_pose.qrot(out_q[:, parent], positions[:, bone]) + out_p[:, parent]
    return matrices(anim_pose.qmul(_swap(out_q), _BONE_AXES), out_p[..., (0, 2, 1)] / 100.0)


def bones_from_blender(skeleton, posed):
    """The inverse: bones in their parents' space for matrices in the armature's space."""
    world_q = _swap(anim_pose.qmul(quaternions(posed), anim_pose.qconj(_BONE_AXES)))
    world_p = np.asarray(posed, float)[..., :3, 3][..., (0, 2, 1)] * 100.0
    quats, positions = world_q.copy(), world_p.copy()
    for bone, parent in enumerate(skeleton.parents):
        if parent >= 0:
            back = anim_pose.qconj(world_q[:, parent])
            quats[:, bone] = anim_pose.qmul(back, world_q[:, bone])
            positions[:, bone] = anim_pose.qrot(back, world_p[:, bone] - world_p[:, parent])
    return quats, positions
