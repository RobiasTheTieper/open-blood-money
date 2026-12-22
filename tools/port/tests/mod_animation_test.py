"""Animations of mods: the packed streams, the body state and the files (tools/port/scene/anim_*.py).

Everything here moves an invented person, so no game data is needed. `write` stores a file of
theirs with the values it decodes to, which mod_animations_test.cpp reads with the engine's decoder:

    python -m tools.port.tests.mod_animation_test write
"""
import copy
import math
import os
import re
import sys
import tempfile
import unittest
from pathlib import Path

try:
    import numpy as np
except ImportError:
    np = None
else:
    from tools.port.scene import anim_file, anim_pose, anim_rig, anim_stream, anm

ENGINE_DATA = Path(__file__).with_name("mod_animation_data.h")
OWN_BONE = 61                    # a bone and two facial poses only some scenes have
OWN_NAMES = {OWN_BONE: "TEST_FEATHER"}
POSES = {3: "TEST_SMILE", 7: "TEST_FROWN"}


def turn(axis, degrees):
    half = math.radians(degrees) / 2
    return np.array([math.sin(half) if a == axis else 0.0 for a in "xyz"] + [math.cos(half)])


def standing():
    """The state of somebody who stands with hanging arms."""
    state = anim_pose.State(np.tile((0.0, 0.0, 0.0, 1.0), (1, 10, 1)), np.zeros((1, 64)))
    upright = np.eye(3)[[1, 0, 2]] * ((1,), (1,), (-1,))       # up, the left, ahead
    state.quats[0, anim_pose.Q_PELVIS] = anim_rig.quaternions(upright.T)
    state.quats[0, anim_pose.Q_FOOT:anim_pose.Q_FOOT + 2] = turn("y", -80)
    floats = state.floats[0]
    floats[anim_pose.F_PELVIS:anim_pose.F_PELVIS + 3] = 0.0, 1.03, 0.0
    floats[anim_pose.F_SPINE:anim_pose.F_SPINE + 3] = 36.0, 0.0, 0.0
    for side in range(2):
        out = -1.0 if side else 1.0
        floats[anim_pose.F_LEG + 5 * side:anim_pose.F_LEG + 5 * side + 3] = 12.0 * out, 2.0, 9.0
        floats[anim_pose.F_ARM + 4 * side:anim_pose.F_ARM + 4 * side + 3] = -0.27, 0.08, 0.24 * out
        floats[anim_pose.F_FINGERS + 20 * side + 3:anim_pose.F_FINGERS + 20 * side + 20:4] = 0.3
    return state


def skeleton():
    """An invented person with all the standard bones, 1.7 m tall."""
    ids = anim_pose.BONE_IDS
    bones = [("GROUND", None, (0, 0, 0)), ("PELVIS", "GROUND", (0, 95, 0)), ("SPINE", "PELVIS", (12, 0, 0)),
             ("SPINE_1", "SPINE", (12, 0, 0)), ("SPINE_2", "SPINE_1", (12, 0, 0)), ("NECK", "SPINE_2", (22, 0, 0)),
             ("HEAD", "NECK", (9, 0, 0)), ("camera_bone", "GROUND", (0, 160, 0)), ("TEST_FEATHER", "HEAD", (15, 3, 0))]
    for side, out in (("LEFT", 1), ("RIGHT", -1)):
        bones += [(f"{side}_{name}", parent if parent == "PELVIS" or parent == "SPINE_2" else f"{side}_{parent}", place)
                  for name, parent, place in (
                      ("THIGH", "PELVIS", (0, 9 * out, 0)), ("CALF", "THIGH", (43, 0, 0)), ("FOOT", "CALF", (42, 0, 0)),
                      ("TOE", "FOOT", (13, 0, 0)), ("CLAVICLE", "SPINE_2", (17, 4 * out, 0)),
                      ("UPPER_ARM", "CLAVICLE", (14, 0, 0)), ("FOREARM", "UPPER_ARM", (29, 0, 0)),
                      ("FORETWIST", "UPPER_ARM", (29, 0, 0)), ("FORETWIST1", "FOREARM", (12, 0, 0)),
                      ("HAND", "FOREARM", (26, 0, 0)), ("HAND_ATTACHER", "HAND", (8, 0, 3)))]
        for finger, across in (("1", 3), ("2", 1), ("3", -1), ("4", -3), ("0", 4)):
            root = f"{side}_FINGER_{finger}"
            bones += [(root, f"{side}_HAND", (3 if finger == "0" else 9, 0, across)), (f"{root}_1", root, (4, 0, 0)),
                      (f"{root}_2", f"{root}_1", (3, 0, 0))]
    names = [b[0] for b in bones]
    quats = np.tile((0.0, 0.0, 0.0, 1.0), (len(bones), 1))
    for side, out in (("LEFT", 1), ("RIGHT", -1)):
        quats[names.index(f"{side}_CLAVICLE")] = turn("z", 90 * out)
    made = anim_pose.Skeleton(names, [ids.get(n, OWN_BONE) for n in names],
                              [names.index(p) if p else -1 for _, p, _ in bones], quats,
                              np.array([b[2] for b in bones], float))
    rest, _ = anim_pose.fit(made, standing())
    made.quats = rest[0]
    return made


def moving(frames, seed=1, amount=1.0):
    """The standing person's state with every channel on its own slow swing, limbs within reach."""
    random = np.random.default_rng(seed)
    base = standing()
    t = np.linspace(0, 1, frames)[:, None]

    def swing(count):
        phase, speed = random.uniform(0, 2 * math.pi, (2, count))
        return amount * np.sin(phase + speed * t) * random.uniform(0.3, 1.0, count)

    state = anim_pose.State(np.repeat(base.quats, frames, 0), np.repeat(base.floats, frames, 0))
    for i in range(anim_pose.QUATS):
        axis = np.concatenate((0.35 * swing(3), np.ones((frames, 1))), 1)
        state.quats[:, i] = anim_pose.qmul(state.quats[:, i], anim_pose.qnorm(axis))
    scale = np.full(anim_pose.FLOATS, 0.25)                    # radians
    scale[:3], scale[3:6] = 0.03, 1.5
    for side in range(2):
        scale[6 + 5 * side:9 + 5 * side], scale[16 + 4 * side:19 + 4 * side] = 3.0, 0.05
    state.floats += scale * swing(anim_pose.FLOATS)
    return state


def bows():
    """The two animations of ENGINE_DATA: a whole body that moves on, and a nod of the head."""
    frames, t = 19, np.linspace(0, 1, 19)
    clip = anim_pose.Clip(frames, moving(frames, 5))
    clip.present = {i for part in ("torso", "spine", "head", "left_leg") for i in anim_pose.PARTS[part][1]}
    clip.state.floats[:, 1] = 1.0                              # a channel that stays the same
    clip.state.floats[:, 6 + 3] = 3.0 + 0.5 * t                # an angle that passes half a turn
    spin = np.stack((0 * t, np.sin(t), 0 * t, np.cos(t)), 1)
    clip.ground = spin, np.stack((30 * t, 0 * t, -140 * t * t), 1)
    clip.bones = {OWN_BONE: (spin[::-1].copy(), np.stack((15 + 2 * t, 3 - t, 0.5 * np.sin(9 * t)), 1)),
                  58: (np.tile((0.0, 0.6, 0.0, 0.8), (frames, 1)), np.tile((8.0, 0.0, 3.0), (frames, 1)))}
    clip.pose = {3: np.sin(3 * t), 7: np.full(frames, -0.25)}
    nod = anim_pose.Clip(2, moving(2, 6), {2, 3})
    return [dict(name="bow", clip=clip, blend=5, bone_names=OWN_NAMES, pose_names=POSES), dict(name="nod", clip=nod)]


def person():
    """An anim_rig.Person with two stock animations, for the Blender add-on's test."""
    made = skeleton()
    still = anim_pose.Clip(2, moving(2, amount=0.0), set(range(74)))
    wave = anim_pose.Clip(26, moving(26, 3, 0.6), set(range(74)))
    t = np.linspace(0, 1, 26)
    wave.ground = np.tile((0.0, 0.0, 0.0, 1.0), (26, 1)), np.stack((0 * t, 0 * t, -80 * t), 1)
    database = anm.parse(anim_file.build([dict(name="stand", clip=still), dict(name="wave", clip=wave)])).database
    database.headers[0]["name"], database.headers[1]["name"] = anim_rig.STAND, "Hero/Hero#Wave"
    return anim_rig.Person(made, database)


@unittest.skipUnless(np, "numpy is not installed")
class ModAnimationTest(unittest.TestCase):
    def differences(self, bones, a, b):
        """The largest distance (cm) and turn (degrees) between two poses of the body."""
        (aq, ap), (bq, bp) = (anim_pose.world(bones, *pose) for pose in (a, b))
        body = [bones.index[i] for i in range(anim_pose.STATE_BONES)]
        return (np.linalg.norm(ap - bp, axis=-1)[:, body].max(),
                np.degrees(anim_pose.qangle(aq, bq)[:, body]).max())

    def test_streams_come_back_as_they_were(self):
        random = np.random.default_rng(3)
        for frames in (2, 8, 9, 40, 129):
            channels = []
            for kind in range(9):
                bits = 14 if kind != anim_stream.UNIT else 8
                channel = anim_stream.Channel(kind + 20, kind, bits, *((-3, 90) if kind == anim_stream.RANGE else ()))
                if anim_stream.has_quat(kind):
                    walk = np.cumsum(random.normal(0, 0.2, (frames, 4)), 0) + random.normal(0, 1, 4)
                    anim_stream.set_quats(channel, walk.tolist())
                if anim_stream.float_count(kind):
                    low, width = channel.float_range()
                    steps = random.integers(0, 1 << bits, (anim_stream.float_count(kind), frames)) / ((1 << bits) - 1)
                    if kind == anim_stream.RANGE:
                        steps[:] = 0.25                         # one that stays the same
                    anim_stream.set_floats(channel, (low + width * steps).tolist())
                channels.append(channel)
            stream = anim_stream.encode(channels, frames)
            back, length = anim_stream.decode(stream + bytes(4), 0, frames)
            self.assertEqual(back, channels, f"{frames} frames")
            self.assertEqual(length, len(stream))

    def test_streams_refuse_what_they_cannot_hold(self):
        with self.assertRaisesRegex(ValueError, "outside"):
            anim_stream.set_floats(anim_stream.Channel(12, anim_stream.RANGE, 14, low=0, high=2), [[0.5, 2.5]])

    def test_a_pose_survives_the_body_state(self):
        bones = skeleton()
        pose = anim_pose.fit(bones, moving(60, 7))
        distance, angle = self.differences(bones, pose, anim_pose.fit(bones, anim_pose.unfit(bones, *pose)))
        self.assertLess(distance, 0.05)
        self.assertLess(angle, 0.05)

    def test_straight_limbs_stay_straight(self):
        # The engine folds a limb up when rounding puts its target on the wrong side of its full length.
        bones, state = skeleton(), moving(40, amount=0.0)
        quats, positions = anim_pose.fit(bones, state)
        for name in ("LEFT_CALF", "RIGHT_FOREARM"):
            quats[:, bones.names.index(name)] = 0.0, 0.0, 0.0, 1.0
        clip = anim_pose.clip_from_bones(bones, quats, positions)
        database = anm.parse(anim_file.build([dict(name="straight", clip=clip)])).database
        played = anim_pose.pose(bones, anim_pose.sample(database, database.headers[0]))
        distance, _ = self.differences(bones, (quats, positions), played)
        self.assertLess(distance, 1.0)

    def test_files_play_what_was_put_in(self):
        bones, clips = skeleton(), bows()
        database = anm.parse(anim_file.build(clips)).database
        self.assertEqual([h["name"] for h in database.headers], ["bow", "nod"])
        self.assertEqual(database.bone_names[anim_pose.FIXED_BONES:], ["TEST_FEATHER"])
        bow, nod = database.headers
        self.assertEqual((bow["m_Frames"], bow["m_BlendFrames"], bow["m_States"]), (19, 5.0, 0x00F))
        self.assertAlmostEqual(bow["m_CycleDist2"], -140.0)
        self.assertTrue(bow["m_Mask"] & anim_file.GROUND_MOVES)
        self.assertFalse(bow["m_Mask"] & anim_file.UPPER_BODY)
        self.assertEqual(nod["m_States"], 0x004)
        self.assertTrue(nod["m_Mask"] & anim_file.UPPER_BODY)
        clip, played = clips[0]["clip"], anim_pose.sample(database, bow, standing())
        self.assertEqual(played.present, clip.present)
        self.assertLess(abs(played.ground[1] - clip.ground[1]).max(), 0.1)
        self.assertLess(np.degrees(anim_pose.qangle(played.ground[0], clip.ground[0])).max(), 0.1)
        feather = played.bones[anim_pose.FIXED_BONES]            # the file counts its own bones on from the fixed ones
        self.assertLess(abs(feather[1] - clip.bones[OWN_BONE][1]).max(), 0.02)
        self.assertLess(abs(played.pose[0] - clip.pose[3]).max(), 0.01)
        whole = copy.deepcopy(clip)
        whole.present, whole.bones, whole.pose = set(range(74)), {}, {}
        database = anm.parse(anim_file.build([dict(name="whole", clip=whole)])).database
        distance, angle = self.differences(bones, anim_pose.fit(bones, whole.state),
                                           anim_pose.pose(bones, anim_pose.sample(database, database.headers[0])))
        self.assertLess(distance, 0.3)
        self.assertLess(angle, 0.3)

    def test_whole_bodies_have_a_ground(self):
        clip = anim_pose.Clip(3, moving(3), set(range(74)))
        header = anm.parse(anim_file.build([dict(name="idle", clip=clip)])).database.headers[0]
        self.assertNotEqual(header["m_GroundOffset"], -1)
        self.assertFalse(header["m_Mask"] & anim_file.GROUND_MOVES)

    def test_files_refuse_what_the_game_cannot_play(self):
        state = moving(3)
        head, still = {2, 3}, (np.tile((0.0, 0.0, 0.0, 1.0), (3, 1)), np.zeros((3, 3)))
        for clips, error in (
                ([], "no animations"),
                ([("a/b", anim_pose.Clip(3, state, head))], "no animation name"),
                ([("a", anim_pose.Clip(3, state, head)), ("A", anim_pose.Clip(3, state, head))], "same name"),
                ([("a", anim_pose.Clip(1, moving(1), head))], "1 frames"),
                ([("a", anim_pose.Clip(3, state, {2}))], "only some of the head"),
                ([("a", anim_pose.Clip(3, state, head, ground=still))], "upper body only")):
            with self.assertRaisesRegex(ValueError, error):
                anim_file.build([dict(name=name, clip=clip) for name, clip in clips])

    def test_blender_axes(self):
        bones = skeleton()
        pose = anim_pose.fit(bones, moving(4))
        back = anim_rig.bones_from_blender(bones, anim_rig.bones_to_blender(bones, *pose))
        self.assertLess(abs(back[1] - pose[1]).max(), 1e-9)
        self.assertLess(anim_pose.qangle(back[0], pose[0]).max(), 1e-6)
        # Up is z there, ahead is -y and the left is +x.
        stand = anim_rig.bones_to_blender(bones, *anim_pose.fit(bones, standing()))[0]
        head, hand = (stand[bones.names.index(n)][:3, 3] for n in ("HEAD", "LEFT_HAND"))
        self.assertGreater(head[2], 1.4)
        self.assertGreater(hand[0], 0.1)
        self.assertLess(hand[1], 0.0)

    def test_a_person_plays_stock_animations(self):
        made = person()
        self.assertEqual(made.names(), [anim_rig.STAND, "Hero/Hero#Wave"])
        quats, positions, clip = made.bones_of(made.find("hero/hero#wave"))
        self.assertEqual(clip.frames, 26)
        self.assertAlmostEqual(positions[-1, 0, 2], -80.0, delta=0.1)
        self.assertRaises(KeyError, made.find, "Hero/Hero#Missing")

    def test_the_list_command(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "two.anm")
            self.assertEqual(anim_file.write(path, bows()), os.path.getsize(path))
            self.assertEqual(anim_file.main(["list", path]), 0)

    def test_engine_data_is_what_python_decodes(self):
        text = ENGINE_DATA.read_text(encoding="utf-8")
        data, rows = text.split("s_aRows")
        data = bytes(int(v, 16) for v in re.findall(r"0x([0-9a-f]{2})\b", data))
        stored = [[float(v) for v in re.findall(r"-?\d+(?:\.\d+)?", row)] for row in re.findall(r"\{ (.*?) \},", rows)]
        self.assertEqual(len(stored), len(engine_rows(data)))
        for a, b in zip(stored, engine_rows(data)):
            np.testing.assert_allclose(a, b, atol=2e-4)


# ---------------------------------------------------------------------------
# The file for mod_animations_test.cpp

def engine_rows(data):
    """(animation, stream, channel id, frame, values) for some frames of every channel."""
    database = anm.parse(data).database
    rows = []
    for number, header in enumerate(database.headers):
        for stream, key in enumerate(anim_file.STREAMS):
            if header[key] == -1:
                continue
            for channel in anim_stream.decode(database.data, header[key], header["m_Frames"])[0]:
                tracks = [list(v) for v in zip(*anim_stream.quat_values(channel))] if channel.axes else []
                tracks += anim_stream.float_values(channel) if channel.floats else []
                for frame in sorted({0, 7, 8, 11, 18} & set(range(header["m_Frames"])) | {header["m_Frames"] - 1}):
                    values = [track[frame] for track in tracks]
                    rows.append([number, stream, channel.id, frame, len(values)] + values + [0.0] * (7 - len(values)))
    return rows


def engine_text():
    data = anim_file.build(bows())
    lines = ["// Two invented animations and what they decode to. Written by mod_animation_test.py write.",
             "// clang-format off", "", "static const unsigned char s_aFile[] = {"]
    lines += ["    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 20]) + "," for i in range(0, len(data), 20)]
    lines += ["};", "", "struct SRow {", "    int lClip, lStream, lId, lFrame, lValues;", "    float afValues[7];", "};", "",
              "static const SRow s_aRows[] = {"]
    for row in engine_rows(data):
        lines.append("    { " + ", ".join(str(v) for v in row[:5]) + ", { "
                     + ", ".join(f"{v:.5f}f" for v in row[5:]) + " } },")
    return "\n".join(lines + ["};", ""])


if __name__ == "__main__":
    if sys.argv[1:] == ["write"]:
        ENGINE_DATA.write_text(engine_text(), encoding="utf-8", newline="\n")
        print(f"{ENGINE_DATA}: {ENGINE_DATA.stat().st_size} bytes")
    else:
        unittest.main()
