"""Animation files of mods: the game's own ANM container with new animations in it.

A mod keeps them in its `animations` folder. The game loads them with every scene and
`obm.player.play_anim` and `obm.ai.play_anim` play them by path, `animations/knock.anm`, or
`animations/office.anm#knock` when a file holds several (port/engine/mods/_sdl/modanimations.cpp).

    python -I tools/port/scene/anim_file.py list FILE.anm...
"""
import os
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(_HERE))))

from tools.port.scene import anim_pose, anim_stream, anm  # noqa: E402

FPS = 25                           # the animation clock
MAX_NAME = 63
QUATS, STATE, UPPER_BODY, POSE, GROUND_MOVES = 0x02, 0x04, 0x08, 0x20, 0x40
CONTROL_UPPER_BODY = 0x10
STREAMS = ("m_StateOffset", "m_QuatOffset", "m_GroundOffset", "m_PoseDataOffset")


def check_name(name):
    if not name or len(name) > MAX_NAME or any(not (c.isascii() and (c.isalnum() or c in "_- .")) for c in name):
        raise ValueError(f"'{name}' is no animation name: use up to {MAX_NAME} letters, digits, _, -, . and spaces")
    return name


def upper_body(clip):
    """Whether a clip leaves the pelvis and the legs alone: the person keeps standing, walking or
    sitting while it plays on the rest of the body."""
    return bool(clip.present) and not any(clip.present.intersection(anim_pose.PARTS[part][1])
                                          for part in ("torso", "left_leg", "right_leg"))


def header_of(clip, name, blend=8.0):
    """The Animation::Header of a clip, without its stream offsets."""
    if clip.frames < 2 or clip.frames > anim_stream.MAX_FRAMES:
        raise ValueError(f"'{name}' has {clip.frames} frames; an animation needs 2 to {anim_stream.MAX_FRAMES}")
    states = 0
    for part, (bit, ids) in anim_pose.PARTS.items():
        if clip.present.intersection(ids):
            if not clip.present.issuperset(ids):
                raise ValueError(f"'{name}' animates only some of the {part}'s channels")
            states |= bit
    if upper_body(clip) and clip.ground is not None:
        raise ValueError(f"'{name}' plays on the upper body only, so it cannot move the person")
    header = dict.fromkeys(anm.HEADER_FIELDS, 0)
    header.update(dict.fromkeys(STREAMS, -1), name=check_name(name), m_Frames=clip.frames, m_RealFPS=FPS,
                  m_States=states, m_BlendFrames=float(blend))
    header["m_CycleDist0"] = header["m_CycleDist1"] = header["m_CycleDist2"] = 0.0
    if clip.ground is not None:
        moved = clip.ground[1][-1] - clip.ground[1][0]
        for axis in range(3):
            header[f"m_CycleDist{axis}"] = float(moved[axis])
        if abs(clip.ground[1] - clip.ground[1][0]).max() > 0.01 or anim_pose.qangle(clip.ground[0], clip.ground[0][:1]).max() > 1e-3:
            header["m_Mask"] |= GROUND_MOVES
    if states:
        header["m_Mask"] |= STATE
    if clip.bones:
        header["m_Mask"] |= QUATS
    if clip.pose:
        header["m_Mask"] |= POSE
    if upper_body(clip):
        header["m_Mask"] |= UPPER_BODY
        header["m_OldControl"] = CONTROL_UPPER_BODY
    return header


def build(animations):
    """The bytes of a file. `animations` holds dicts with `name`, `clip` (anim_pose.Clip) and
    optionally `blend` (the frames it takes to blend in). Clips name bones from id 60 up and
    facial poses in `bone_names` and `pose_names`: {id: name}."""
    if not animations:
        raise ValueError("no animations")
    bones, poses, data, headers = list(anim_pose.BONE_IDS), [], bytearray(), []

    def ids(tracks, names, listed, first=0):
        out = {}
        for i, track in tracks.items():
            if i < first:
                out[i] = track
                continue
            name = names[i]
            if name not in listed:
                listed.append(name)
            out[listed.index(name)] = track
        return out

    for animation in animations:
        clip = animation["clip"]
        ground = clip.ground
        if ground is None and not upper_body(clip):
            # All of the game's whole-body animations have one, also those that stay in place.
            ground = np.tile((0.0, 0.0, 0.0, 1.0), (clip.frames, 1)), np.zeros((clip.frames, 3))
        clip = anim_pose.Clip(clip.frames, clip.state, clip.present,
                              ids(clip.bones, animation.get("bone_names", {}), bones, anim_pose.FIXED_BONES),
                              ground, ids(clip.pose, animation.get("pose_names", {}), poses))
        header = header_of(clip, animation["name"], animation.get("blend", 8.0))
        for key, stream in anim_pose.streams(clip).items():
            header[key] = len(data)
            data += stream + bytes(len(stream) & 1)
            header["m_Size"] += len(stream)
        headers.append(header)
    if len({h["name"].lower() for h in headers}) != len(headers):
        raise ValueError("two animations have the same name")
    counts = dict.fromkeys(anm.MANAGER_WORDS, 0)
    # The bit reader fetches three bytes at a time, so a few follow the last stream.
    database = anm.AnimationDatabase(counts, headers, bytes(data) + bytes(4), bones, [h["name"] for h in headers], poses)
    root = anm.Chunk(anm.ROOT_NAME, anm.CHILD_CHUNKS, children=[
        anm.Chunk(anm.CHUNK_ANIMATIONS, anm.PLAIN),
        anm.Chunk(anm.CHUNK_META_KEYS, anm.PLAIN, bytes(16)),      # one empty list of events, for every animation
        anm.Chunk(anm.CHUNK_META_STRINGS, anm.PLAIN)])
    return anm.write(anm.AnimationFile(root, database))


def write(path, animations):
    data = build(animations)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return len(data)


def main(argv):
    if len(argv) < 2 or argv[0] != "list":
        print(__doc__)
        return 2
    for path in argv[1:]:
        with open(path, "rb") as f:
            database = anm.parse(f.read()).database
        for h in database.headers:
            body = [part for part, (bit, _) in anim_pose.PARTS.items() if h["m_States"] & bit]
            body = "whole body" if len(body) == len(anim_pose.PARTS) else ", ".join(body) or "no body state"
            moves = [round(h[f"m_CycleDist{i}"]) for i in (0, 2)]
            print(f"{os.path.basename(path)}#{h['name']}: {(h['m_Frames'] - 1) / FPS:.2f} s, {body}"
                  + (", upper body" if h["m_Mask"] & UPPER_BODY else "")
                  + (f", moves {moves[0]}, {moves[1]} cm" if h["m_Mask"] & GROUND_MOVES else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
