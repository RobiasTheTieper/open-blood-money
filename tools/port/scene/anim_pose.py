"""Bones and body state of a person's animation.

People are not animated bone by bone. An animation stores a body state (`ZHumanState`: where
the pelvis, chest, hands and ankles are, which way elbows and knees point, how the fingers
curl) and `Animation::Model::StateFit` works out the bones from it each frame, for the
proportions of whoever plays it. `fit` is that function; `unfit` is its inverse, which finds
the state for bones posed elsewhere. docs/internals/formats/anm.md describes the state.

Quaternions are x, y, z, w. Arrays hold one row a frame. Bones are in the game's space:
centimetres, y up, a person facing -z, their left at +x. Needs numpy, which Blender's Python has.
"""
import math
import os
import struct
import sys
from dataclasses import dataclass, field

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(_HERE))))

from tools.port.scene import anim_stream  # noqa: E402

# Animation::EBoneID. These ids are the same in every scene; ids from 60 up are the scene's own.
BONE_IDS = {name: i for i, name in enumerate((
    "PELVIS", "SPINE", "SPINE_1", "SPINE_2", "NECK", "HEAD",
    "LEFT_THIGH", "LEFT_CALF", "LEFT_FOOT", "LEFT_TOE", "RIGHT_THIGH", "RIGHT_CALF", "RIGHT_FOOT", "RIGHT_TOE",
    "LEFT_CLAVICLE", "LEFT_UPPER_ARM", "LEFT_FOREARM", "LEFT_HAND", "LEFT_FORETWIST", "LEFT_FORETWIST1",
    "RIGHT_CLAVICLE", "RIGHT_UPPER_ARM", "RIGHT_FOREARM", "RIGHT_HAND", "RIGHT_FORETWIST", "RIGHT_FORETWIST1",
    *(f"{side}_FINGER_{finger}{joint}" for side in ("LEFT", "RIGHT") for finger in (1, 2, 3, 4, 0)
      for joint in ("", "_1", "_2")),
    "GROUND", "camera_bone", "LEFT_HAND_ATTACHER", "RIGHT_HAND_ATTACHER"))}
GROUND = 56
ATTACHERS = (58, 59)
FIXED_BONES = 60
STATE_BONES = 56

# ZHumanState: quaternions have the ids 0-9, floats the ids 10-73.
QUATS, FLOATS = 10, 64
Q_PELVIS, Q_SPINE, Q_NECK, Q_HEAD, Q_FOOT, Q_HAND, Q_CLAVICLE = 0, 1, 2, 3, 4, 6, 7   # Q_HAND + 2 * arm
F_PELVIS, F_SPINE, F_LEG, F_ARM, F_FINGERS = 0, 3, 6, 16, 24

# The body parts of Header::m_States with the state ids each covers.
PARTS = {
    "torso": (0x001, (0, 10, 11, 12)),
    "spine": (0x002, (1, 13, 14, 15)),
    "head": (0x004, (2, 3)),
    "left_leg": (0x008, (4, *range(16, 21))),
    "right_leg": (0x010, (5, *range(21, 26))),
    "left_arm": (0x020, (6, 7, *range(26, 30))),
    "right_arm": (0x040, (8, 9, *range(30, 34))),
    "left_hand": (0x080, tuple(range(34, 54))),
    "right_hand": (0x100, tuple(range(54, 74))),
}
UPPER_BODY = ("spine", "head", "left_arm", "right_arm", "left_hand", "right_hand")
_RANGE_FLOATS = frozenset(range(6)) | {6, 7, 8, 11, 12, 13, 16, 17, 18, 20, 21, 22}
STATE_BITS = 14


# ---------------------------------------------------------------------------
# Quaternions

def _q(x, y, z, w):
    return np.stack(np.broadcast_arrays(*(np.asarray(v, float) for v in (x, y, z, w))), -1)


def qmul(a, b):
    ax, ay, az, aw = np.moveaxis(np.asarray(a, float), -1, 0)
    bx, by, bz, bw = np.moveaxis(np.asarray(b, float), -1, 0)
    return _q(aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
              aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def qconj(q):
    return np.asarray(q, float) * (-1.0, -1.0, -1.0, 1.0)


def qrot(q, v):
    q, v = np.asarray(q, float), np.asarray(v, float)
    t = 2.0 * np.cross(q[..., :3], v)
    return v + q[..., 3:] * t + np.cross(q[..., :3], t)


def qnorm(q):
    q = np.asarray(q, float)
    return q / np.linalg.norm(q, axis=-1, keepdims=True)


def _from_x(direction):
    """The shortest turn from the x axis to a unit vector (minTransformQuat)."""
    s = np.sqrt(np.maximum(direction[..., 0] + 1.0, 1e-12))
    k = math.sqrt(0.5) / s
    return _q(0.0, -direction[..., 2] * k, direction[..., 1] * k, s * math.sqrt(0.5))


def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def wrap(angle):
    return (np.asarray(angle, float) + math.pi) % (2 * math.pi) - math.pi


def qangle(a, b):
    """The angle between two rotations, in radians."""
    d = qmul(qconj(a), b)
    return 2 * np.arctan2(np.linalg.norm(d[..., :3], axis=-1), np.abs(d[..., 3]))


# ---------------------------------------------------------------------------
# Skeletons

@dataclass
class Skeleton:
    """A person's bones at rest, each in its parent's space. Bone 0 is the ground; parents come first."""
    names: list
    ids: list
    parents: list                 # -1 for the ground
    quats: np.ndarray             # bones x 4
    positions: np.ndarray         # bones x 3
    prim: int = 0                 # the bone mesh it came from

    def __post_init__(self):
        self.index = {i: n for n, i in enumerate(self.ids)}
        if any(i not in self.index for i in range(26)):
            raise ValueError("the skeleton has no standard human bones")
        length = [float(np.linalg.norm(self.positions[self.index[i]])) for i in range(60) if i in self.index]
        if not all(math.isfinite(x) for x in length):
            raise ValueError("the skeleton's rest pose is broken")

    def __len__(self):
        return len(self.ids)

    @property
    def hip_scale(self):
        return 0.5 * sum(np.linalg.norm(self.positions[self.index[i]]) for i in (7, 8, 11, 12))

    @property
    def has_fingers(self):
        return STATE_BONES - 1 in self.index


def read_skeleton(buf, handle):
    """The skeleton of a bone mesh, or None if it is not a person's."""
    from tools.port import prm_dump
    from tools.port.scene import prm
    r = prm.record(buf, handle)
    if not r or r["lType"] != prm_dump.PRIM_BONE_STRIPS or r["lStateModel"] != 1:
        return None
    count = r["lTotalNumBones"]
    used = (("lLocalBonesQuats", 28), ("lBoneDefinitions", 64), ("lBoneIndexToIdLookup2", 2), ("lParentLookup", 1))
    if not all(0 < r[key] < len(buf.blocks) and len(buf.data(r[key])) >= count * size for key, size in used):
        return None
    rest, bones, ids, parents = (buf.data(r[key]) for key, _ in used)
    rest = np.frombuffer(rest, "<f4", count * 7).reshape(count, 7).astype(float)
    names = [struct.unpack_from("34s", bones, i * 64 + 28)[0].split(b"\0")[0].decode("latin-1") for i in range(count)]
    try:
        return Skeleton(names, list(struct.unpack_from(f"<{count}H", ids)),
                        [-1] + [p for p in parents[1:count]], qnorm(rest[:, :4]), rest[:, 4:], handle)
    except ValueError:
        return None


# ---------------------------------------------------------------------------
# State

@dataclass
class State:
    quats: np.ndarray             # frames x 10 x 4
    floats: np.ndarray            # frames x 64

    def __len__(self):
        return len(self.quats)

    def copy(self):
        return State(self.quats.copy(), self.floats.copy())


@dataclass
class Clip:
    """An animation as tracks. Times are frames at 25 a second."""
    frames: int
    state: State = None
    present: set = field(default_factory=set)      # the state ids it animates; the others are the body's own
    bones: dict = field(default_factory=dict)      # bone id: (quats, positions), local
    ground: tuple = None                           # (quats, positions) of the root motion
    pose: dict = field(default_factory=dict)       # facial pose id: weights


def sample(database, header, base=None):
    """The tracks of a stored animation. `base` is the state for what it leaves alone."""
    frames = header["m_Frames"]
    clip = Clip(frames)

    def channels(key):
        offset = header[key]
        return [] if offset == -1 else anim_stream.decode(database.data, offset, frames)[0]

    def bone(channel):
        return (qnorm(np.array(anim_stream.quat_values(channel))),
                np.array(anim_stream.float_values(channel)).T.reshape(frames, -1)
                if anim_stream.float_count(channel.type) else None)

    if header["m_Mask"] & 4:
        first = base or State(np.tile((0.0, 0.0, 0.0, 1.0), (1, QUATS, 1)), np.zeros((1, FLOATS)))
        clip.state = State(np.repeat(first.quats[:1], frames, 0), np.repeat(first.floats[:1], frames, 0))
        for c in channels("m_StateOffset"):
            clip.present.add(c.id)
            if c.id < QUATS:
                clip.state.quats[:, c.id] = qnorm(np.array(anim_stream.quat_values(c)))
            else:
                clip.state.floats[:, c.id - QUATS] = anim_stream.float_values(c)[0]
    if header["m_Mask"] & 2:
        clip.bones = {c.id: bone(c) for c in channels("m_QuatOffset")}
    for c in channels("m_GroundOffset"):
        clip.ground = bone(c)
    if header["m_Mask"] & 0x20:
        clip.pose = {c.id: np.array(anim_stream.float_values(c)[0]) for c in channels("m_PoseDataOffset")}
    return clip


# ---------------------------------------------------------------------------
# State to bones

def _two_bones(angle, target, upper, lower):
    """PositionJointQuat: two bones along x that reach `target`, bent about y, turned by `angle`."""
    length = np.maximum(np.linalg.norm(target, axis=-1), 1e-6)
    s = (length ** 2 + upper ** 2 - lower ** 2) / (2 * length)
    y2 = upper ** 2 - s ** 2
    straight = length > upper + lower
    folded = ~straight & ((length + upper + lower < 2 * np.maximum(np.maximum(upper, lower), length)) | (y2 < 0))
    y = np.sqrt(np.maximum(y2, 0.0))
    first = np.arctan2(y, s)                   # the upper bone off the line, and the lower one back past it
    second = np.arctan2(y, length - s)
    first = np.where(straight | folded, 0.0, first)
    bend = np.where(straight, 0.0, np.where(folded, math.pi, first + second))
    turn = _q(np.sin(angle / 2), 0.0, 0.0, np.cos(angle / 2))
    q1 = qmul(qmul(_from_x(target / length[..., None]), turn), _q(0.0, -np.sin(first / 2), 0.0, np.cos(first / 2)))
    return q1, _q(0.0, np.sin(bend / 2), 0.0, np.cos(bend / 2))


def _turn_of(upper_quat, target, lower):
    """The angle for `_two_bones` that points the elbow or knee as `upper_quat` does."""
    turn = _from_x(_unit(target))
    local = qmul(qconj(turn), upper_quat)
    joint, hinge = qrot(local, (1.0, 0.0, 0.0)), qrot(local, (0.0, 1.0, 0.0))
    # The joint's place decides it. A straight limb has none, so there the hinge does.
    bent = np.hypot(joint[..., 1], joint[..., 2])
    hinge_angle = np.arctan2(hinge[..., 2], hinge[..., 1])
    joint_angle = np.arctan2(-joint[..., 1], joint[..., 2])
    weight = np.clip((bent - 0.05) / 0.1, 0.0, 1.0)
    return wrap(hinge_angle + weight * wrap(joint_angle - hinge_angle))


def _clear_of_reach(target, lengths):
    """`target`, moved a little past a limb's reach where it lies right at it.

    PositionJointQuat folds a limb up completely when rounding puts its target on the wrong
    side of the full length. The game's own animations keep straight limbs out of reach too."""
    reach = sum(lengths)
    length = np.linalg.norm(target, axis=-1, keepdims=True)
    return target * np.where(np.abs(length - reach) < 0.015, (reach + 0.03) / np.maximum(length, 1e-6), 1.0)


def _forearm_twist(hand, arm):
    """The share of the hand's roll the forearm's twist bones take."""
    base = _q(math.sqrt(0.5) if arm else -math.sqrt(0.5), 0.0, 0.0, math.sqrt(0.5))
    direction = qrot(hand, (1.0, 0.0, 0.0))
    rest = qmul(qmul(qconj(_from_x(direction)), hand), base)
    up = qrot(rest, (0.0, 1.0, 0.0))
    v = -0.16 * np.arctan2(up[..., 2], up[..., 1])
    return _q(-np.sin(v), 0.0, 0.0, np.cos(v))


_HALF_Z = np.array((0.0, 0.0, 1.0, 0.0))


def _limbs(arm):
    return (14, 15, 16, 17, 18, 19) if arm == 0 else (20, 21, 22, 23, 24, 25)


def _fingers(arm):
    """The three bone ids of the four fingers and the thumb, in the order of the state's floats."""
    return [tuple(range(26 + 15 * arm + 3 * n, 29 + 15 * arm + 3 * n)) for n in range(5)]


def rest_pose(skeleton, frames=1):
    return np.repeat(skeleton.quats[None], frames, 0), np.repeat(skeleton.positions[None], frames, 0)


def fit(skeleton, state):
    """`Animation::Model::StateFit`: local bone rotations and positions, frames x bones."""
    at = skeleton.index
    quats, positions = rest_pose(skeleton, len(state))
    floats, sq = state.floats, state.quats

    def length(bone):
        return float(np.linalg.norm(skeleton.positions[at[bone]]))

    pelvis_q, pelvis_p = sq[:, Q_PELVIS], floats[:, F_PELVIS:F_PELVIS + 3] * skeleton.hip_scale
    quats[:, at[0]], positions[:, at[0]] = pelvis_q, pelvis_p

    chest_q, chest_p = sq[:, Q_SPINE], floats[:, F_SPINE:F_SPINE + 3]
    lengths = [length(b) for b in (1, 2, 3)]
    total = sum(lengths)
    along = 0.3 * qrot(chest_q, (total, 0.0, 0.0))
    points = []
    for t in (lengths[0] / total, (lengths[0] + lengths[1]) / total):
        p = chest_p + along * (t - 1.0)
        p[:, 0] += total * (1.0 - t) * 0.3
        points.append(p * t)
    half = np.arccos(np.clip(chest_q[:, 3], -1.0, 1.0))
    sine = np.sin(half)
    axis = chest_q[:, :3] / np.where(sine == 0.0, 1.0, sine)[:, None]
    parts = [np.concatenate((axis * np.sin(half * k)[:, None], np.cos(half * k)[:, None]), 1) for k in (1 / 3, 2 / 3)]
    quats[:, at[1]], positions[:, at[1]] = parts[0], points[0]
    quats[:, at[2]] = qmul(qconj(parts[0]), parts[1])
    positions[:, at[2]] = qrot(qconj(parts[0]), points[1] - points[0])
    quats[:, at[3]] = qmul(qconj(parts[1]), chest_q)
    positions[:, at[3]] = qrot(qconj(parts[1]), chest_p - points[1])
    spine_q = qmul(pelvis_q, chest_q)
    spine_p = qrot(pelvis_q, chest_p) + pelvis_p

    quats[:, at[4]], quats[:, at[5]] = sq[:, Q_NECK], sq[:, Q_HEAD]

    for leg in range(2):
        thigh, calf, foot, toe = (at[b + 4 * leg] for b in (6, 7, 8, 9))
        f = floats[:, F_LEG + 5 * leg:F_LEG + 5 * leg + 5]
        hip = qrot(pelvis_q, positions[:, thigh]) + pelvis_p
        target = qrot(qconj(qmul(pelvis_q, _HALF_Z)), f[:, (0, 2, 1)] - hip)
        q1, q2 = _two_bones(f[:, 3], target, length(7 + 4 * leg), length(8 + 4 * leg))
        quats[:, thigh], quats[:, calf] = qmul(_HALF_Z, q1), q2
        quats[:, foot] = sq[:, Q_FOOT + leg]
        v = -0.5 * f[:, 4] - math.pi / 4
        quats[:, toe] = _q(0.0, np.sin(v), 0.0, np.cos(v))

    for arm in range(2):
        clavicle, upper, lower, hand, twist0, twist1 = _limbs(arm)
        f = floats[:, F_ARM + 4 * arm:F_ARM + 4 * arm + 4]
        reach = qrot(spine_q, f[:, (0, 2, 1)] * 100.0) + spine_p
        q = qmul(skeleton.quats[at[clavicle]], sq[:, Q_CLAVICLE + 2 * arm])
        quats[:, at[clavicle]] = q
        world = qmul(spine_q, q)
        shoulder = qrot(world, positions[:, at[upper]]) + qrot(spine_q, positions[:, at[clavicle]]) + spine_p
        angle = wrap((f[:, 3] + math.pi / 2) * (-1.0 if arm else 1.0))
        q1, q2 = _two_bones(angle, qrot(qconj(world), reach - shoulder), length(lower), length(hand))
        quats[:, at[upper]], quats[:, at[lower]] = q1, q2
        quats[:, at[hand]] = sq[:, Q_HAND + 2 * arm]
        if twist0 in at:
            twist = _forearm_twist(quats[:, at[hand]], arm)
            quats[:, at[twist0]] = qmul(q2, twist)
            if twist1 in at:
                quats[:, at[twist1]] = twist

    if skeleton.has_fingers:
        for arm in range(2):
            for n, bones in enumerate(_fingers(arm)):
                f = floats[:, F_FINGERS + 20 * arm + 4 * n:F_FINGERS + 20 * arm + 4 * n + 4]
                x, y, z = (_q(*(np.sin(-0.5 * f[:, i]) if a == i else 0.0 for a in range(3)), np.cos(-0.5 * f[:, i]))
                           for i in range(3))
                quats[:, at[bones[0]]] = qmul(qmul(x, y), z)
                curl = _q(0.0, -np.sin(f[:, 3] / 2), 0.0, np.cos(f[:, 3] / 2))
                quats[:, at[bones[1]]] = quats[:, at[bones[2]]] = curl
    return quats, positions


def pose(skeleton, clip, base=None):
    """The local bones of a clip: the fitted state with the clip's own bones over it."""
    if clip.state is not None:
        quats, positions = fit(skeleton, clip.state)
    else:
        quats, positions = rest_pose(skeleton, clip.frames) if base is None else fit(skeleton, base)
    for bone, (q, p) in clip.bones.items():
        if bone in skeleton.index:
            quats[:, skeleton.index[bone]] = q
            if p is not None:
                positions[:, skeleton.index[bone]] = p
    return quats, positions


def world(skeleton, quats, positions):
    """Bones in the person's own space (the ground bone's)."""
    out_q, out_p = quats.copy(), positions.copy()
    for bone in range(1, len(skeleton)):
        parent = skeleton.parents[bone]
        if parent > 0:
            out_q[:, bone] = qmul(out_q[:, parent], quats[:, bone])
            out_p[:, bone] = qrot(out_q[:, parent], positions[:, bone]) + out_p[:, parent]
    return out_q, out_p


# ---------------------------------------------------------------------------
# Bones to state

def unfit(skeleton, quats, positions):
    """The state whose `fit` comes closest to these local bones.

    Hands, feet, head and chest end up where they are, with their rotations; elbows and knees
    keep their direction. What a state cannot say is lost: bones of another length, a spine that
    does not bend evenly, a twist in a limb, finger joints that curl by different amounts."""
    at = skeleton.index
    frames = len(quats)
    state = State(np.zeros((frames, QUATS, 4)), np.zeros((frames, FLOATS)))
    sq, floats = state.quats, state.floats
    wq, wp = world(skeleton, qnorm(quats), positions)

    def bone(i):
        return wq[:, at[i]], wp[:, at[i]]

    pelvis_q, pelvis_p = bone(0)
    sq[:, Q_PELVIS] = pelvis_q
    floats[:, F_PELVIS:F_PELVIS + 3] = pelvis_p / skeleton.hip_scale
    spine_q, spine_p = bone(3)
    chest = qmul(qconj(pelvis_q), spine_q)
    # The spine bones take thirds of the turn that w says, so it has to be the short way round.
    sq[:, Q_SPINE] = chest * np.where(chest[:, 3:] < 0.0, -1.0, 1.0)
    floats[:, F_SPINE:F_SPINE + 3] = qrot(qconj(pelvis_q), spine_p - pelvis_p)
    neck_q, head_q = bone(4)[0], bone(5)[0]
    sq[:, Q_NECK], sq[:, Q_HEAD] = qmul(qconj(spine_q), neck_q), qmul(qconj(neck_q), head_q)

    for leg in range(2):
        thigh, calf, foot, toe = (b + 4 * leg for b in (6, 7, 8, 9))
        f = floats[:, F_LEG + 5 * leg:F_LEG + 5 * leg + 5]
        foot_q, foot_p = bone(foot)
        hip = qrot(pelvis_q, skeleton.positions[at[thigh]]) + pelvis_p
        base = qmul(pelvis_q, _HALF_Z)
        lengths = [float(np.linalg.norm(skeleton.positions[at[b]])) for b in (calf, foot)]
        target = _clear_of_reach(qrot(qconj(base), foot_p - hip), lengths)
        f[:, (0, 2, 1)] = qrot(base, target) + hip
        f[:, 3] = _turn_of(qmul(qconj(base), bone(thigh)[0]), target, lengths[1])
        q1, q2 = _two_bones(f[:, 3], target, *lengths)
        sq[:, Q_FOOT + leg] = qmul(qconj(qmul(qmul(base, q1), q2)), foot_q)
        toe_q = qmul(qconj(foot_q), bone(toe)[0])
        f[:, 4] = wrap(-2.0 * (np.arctan2(toe_q[:, 1], toe_q[:, 3]) + math.pi / 4))

    for arm in range(2):
        clavicle, upper, lower, hand = _limbs(arm)[:4]
        f = floats[:, F_ARM + 4 * arm:F_ARM + 4 * arm + 4]
        hand_q, hand_p = bone(hand)
        clavicle_q = bone(clavicle)[0]
        sq[:, Q_CLAVICLE + 2 * arm] = qmul(qconj(skeleton.quats[at[clavicle]]), qmul(qconj(spine_q), clavicle_q))
        shoulder = (qrot(clavicle_q, skeleton.positions[at[upper]])
                    + qrot(spine_q, skeleton.positions[at[clavicle]]) + spine_p)
        lengths = [float(np.linalg.norm(skeleton.positions[at[b]])) for b in (lower, hand)]
        target = _clear_of_reach(qrot(qconj(clavicle_q), hand_p - shoulder), lengths)
        f[:, (0, 2, 1)] = qrot(qconj(spine_q), qrot(clavicle_q, target) + shoulder - spine_p) / 100.0
        angle = _turn_of(qmul(qconj(clavicle_q), bone(upper)[0]), target, lengths[1])
        f[:, 3] = wrap(angle * (-1.0 if arm else 1.0) - math.pi / 2)
        q1, q2 = _two_bones(angle, target, *lengths)
        sq[:, Q_HAND + 2 * arm] = qmul(qconj(qmul(qmul(clavicle_q, q1), q2)), hand_q)

    if skeleton.has_fingers:
        for arm in range(2):
            for n, bones in enumerate(_fingers(arm)):
                f = floats[:, F_FINGERS + 20 * arm + 4 * n:F_FINGERS + 20 * arm + 4 * n + 4]
                q = quats[:, at[bones[0]]]
                x, y, z = (qrot(q, axis) for axis in np.eye(3))
                f[:, 1] = -np.arcsin(np.clip(z[:, 0], -1.0, 1.0))
                f[:, 0] = np.arctan2(z[:, 1], z[:, 2])
                f[:, 2] = np.arctan2(y[:, 0], x[:, 0])
                curl = [-2.0 * np.arctan2(quats[:, at[b], 1], quats[:, at[b], 3]) for b in bones[1:]]
                f[:, 3] = wrap(curl[0] + 0.5 * wrap(curl[1] - curl[0]))
    return state


def clip_from_bones(skeleton, quats, positions, parts=tuple(PARTS), ground=None, bones=(), poses=None):
    """A clip of the body `parts` posed by local bones, with the stored `bones` (ids) as they are."""
    clip = Clip(len(quats), unfit(skeleton, quats, positions))
    clip.present = {i for part in parts for i in PARTS[part][1]}
    clip.bones = {i: (qnorm(quats[:, skeleton.index[i]]), positions[:, skeleton.index[i]]) for i in bones}
    clip.ground = ground
    clip.pose = dict(poses or {})
    return clip


# ---------------------------------------------------------------------------
# Streams

def _bone_channel(bone, quats, positions):
    # Lowest range that holds the positions. 4 (10 cm) up to 8 (100000 cm).
    reach = float(np.max(np.abs(positions)))
    kind = next((k for k, limit in anim_stream.BONE_RANGES.items() if reach < limit), None)
    if kind is None:
        raise ValueError(f"bone {bone} moves {reach:.0f} cm away")
    channel = anim_stream.Channel(bone, kind, 14)
    anim_stream.set_quats(channel, quats.tolist())
    anim_stream.set_floats(channel, positions.T.tolist())
    return channel


def _continuous(quats):
    """Every quaternion on the side of the one before, so that nothing between two frames turns the long way."""
    dots = np.sum(quats[1:] * quats[:-1], -1)
    return quats * np.concatenate(([1.0], np.cumprod(np.where(dots < 0, -1.0, 1.0))))[:, None]


def state_channels(clip):
    out = []
    for i in sorted(clip.present):
        if i < QUATS:
            c = anim_stream.Channel(i, anim_stream.QUAT, STATE_BITS)
            anim_stream.set_quats(c, _continuous(qnorm(clip.state.quats[:, i])).tolist())
        else:
            track = clip.state.floats[:, i - QUATS]
            if i - QUATS in _RANGE_FLOATS:
                low = math.floor(float(track.min()))
                c = anim_stream.Channel(i, anim_stream.RANGE, STATE_BITS, low=low,
                                        high=max(math.ceil(float(track.max())), low + 1))
            else:
                c = anim_stream.Channel(i, anim_stream.ANGLE, STATE_BITS)
            anim_stream.set_floats(c, [track.tolist()])
        out.append(c)
    return out


def streams(clip):
    """The packed streams of a clip by header field; only those it has."""
    out = {}
    if clip.state is not None and clip.present:
        out["m_StateOffset"] = anim_stream.encode(state_channels(clip), clip.frames)
    if clip.bones:
        out["m_QuatOffset"] = anim_stream.encode(
            [_bone_channel(i, _continuous(q), p) for i, (q, p) in sorted(clip.bones.items())], clip.frames)
    if clip.ground is not None:
        out["m_GroundOffset"] = anim_stream.encode(
            [_bone_channel(GROUND, _continuous(clip.ground[0]), clip.ground[1])], clip.frames)
    if clip.pose:
        channels = []
        for i, weights in sorted(clip.pose.items()):
            c = anim_stream.Channel(i, anim_stream.UNIT, 8)
            anim_stream.set_floats(c, [np.clip(weights, -1.0, 1.0).tolist()])
            channels.append(c)
        out["m_PoseDataOffset"] = anim_stream.encode(channels, clip.frames)
    return out
