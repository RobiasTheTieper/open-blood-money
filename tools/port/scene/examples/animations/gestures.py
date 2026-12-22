"""Two new animations made by a script: knocking on a door and straightening the tie.

  python tools/port/level.py animations tools/port/scene/examples/animations/gestures.py my-mod/animations

level.py runs this file inside Blender with the level editor add-on loaded. It reads 47's skeleton
from your copy of the game. Units are metres with Z up; he faces -Y, his left is +X, his feet are at
the origin. A mod plays the results by path:

  obm.player.play_anim("animations/straighten_tie.anm")
  obm.ai.play_anim(guard, "animations/knock.anm", {upper_body = true})
"""
import math

import bpy
from mathutils import Matrix, Quaternion, Vector
from openblood_blender import animation

rig = animation.add_person(bpy.context, "M01")
FINGERS = [str(n) for n in (1, 2, 3, 4)]


def key(bone, frame):
    bone.keyframe_insert("location", frame=frame)
    bone.keyframe_insert("rotation_quaternion", frame=frame)


def hand(side, frame, place, fingers, palm):
    """Put a wrist at a place with the fingers pointing one way and the palm facing another."""
    y = Vector(fingers).normalized()
    x = -Vector(palm)
    x = (x - y * x.dot(y)).normalized()
    turn = Matrix((x, y, x.cross(y))).transposed()
    bone = rig.pose.bones[f"{side}_HAND_CONTROL"]
    bone.matrix = Matrix.Translation(place) @ turn.to_4x4()
    key(bone, frame)


def elbow(side, frame, place):
    """The elbow points at this place."""
    bone = rig.pose.bones[f"{side}_ELBOW_CONTROL"]
    turn = bone.matrix.to_quaternion()
    bone.matrix = Matrix.LocRotScale(place, turn, None)
    key(bone, frame)


def curl(side, frame, degrees, thumb=0):
    """Close the four fingers, 0 is flat."""
    for finger in FINGERS + ["0"]:
        angle = thumb if finger == "0" else degrees
        for joint in ("_1", "_2"):
            bone = rig.pose.bones[f"{side}_FINGER_{finger}{joint}"]
            bone.rotation_quaternion = Quaternion((0, 0, 1), math.radians(angle))
            bone.keyframe_insert("rotation_quaternion", frame=frame)


def lean(name, frame, nod=0, tilt=0):
    """Turn a bone of the spine or the head from its standing pose: nod forwards, tilt to his left."""
    bone = rig.pose.bones[name]
    frame_of = bone.bone.matrix_local.to_quaternion()
    turn = Quaternion((1, 0, 0), math.radians(nod)) @ Quaternion((0, 1, 0), math.radians(tilt))
    bone.rotation_quaternion = STANDING[name][1] @ (frame_of.inverted() @ turn @ frame_of)
    bone.keyframe_insert("rotation_quaternion", frame=frame)


def stand(frame):
    for name, (place, turn) in STANDING.items():
        bone = rig.pose.bones[name]
        bone.location, bone.rotation_quaternion = place, turn
        key(bone, frame)


STANDING = {b.name: (b.location.copy(), b.rotation_quaternion.copy()) for b in rig.pose.bones
            if "HAND_CONTROL" in b.name or "ELBOW_CONTROL" in b.name or "FINGER" in b.name or b.name in ("SPINE_2", "NECK", "HEAD")}

# Three knocks with the right hand. The legs are free, so a person can knock from any stance.
animation.new_animation(bpy.context, rig, "knock", body="UPPER")
stand(1)
back, hit = (-.17, -.34, 1.42), (-.17, -.43, 1.43)
for frame in (9, 15, 20, 28):
    hand("RIGHT", frame, back, (.05, -.1, 1), (.2, 1, .1))
for frame in (12, 17, 23):
    hand("RIGHT", frame, hit, (.05, -.55, 1), (.2, 1, .55))
for frame in (9, 28):
    elbow("RIGHT", frame, (-.42, -.1, .85))
for frame in (7, 30):
    curl("RIGHT", frame, 80, 30)
for frame in (9, 28):
    lean("SPINE_2", frame, nod=4)
    lean("HEAD", frame, nod=3)
stand(40)

# Both hands at the knot, a small push to either side, and the chin up.
animation.new_animation(bpy.context, rig, "straighten_tie", body="WHOLE")
stand(1)
for frame, push in ((12, 0), (17, .018), (22, -.018), (27, .012), (33, 0)):
    hand("RIGHT", frame, (-.105 + push, -.19, 1.39), (.55, .12, .8), (.55, .8, -.3))
    hand("LEFT", frame, (.105 + push, -.19, 1.375), (-.55, .12, .8), (-.55, .8, -.3))
    elbow("RIGHT", frame, (-.5, -.15, .95))
    elbow("LEFT", frame, (.5, -.15, .95))
    lean("HEAD", frame, nod=-7, tilt=push * 250)
for side in ("LEFT", "RIGHT"):
    for frame in (11, 34):
        curl(side, frame, 35, 15)
stand(46)
