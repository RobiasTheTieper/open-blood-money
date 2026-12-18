"""Measure NPC differences between two render rates with the same mission inputs."""

import argparse
import csv
import math
from pathlib import Path
import sys
import tempfile

from mission_timing_test import mission_session


IDLE = ("M01", "M02", "M03", "M04", "M05", "M06", "M08", "M09", "M10", "M11", "M12")
GUNFIRE = ("M03", "M06", "M10", "M11")
OBSERVE = """
local actors = {}
for _, a in ipairs(obm.world.actors()) do
    local state = obm.ai.state(a.ref) or {}
    local observed = obm.ai.observe(a.ref) or {}
    actors[#actors + 1] = {a.name, a.x, a.y, a.z, state.behaviour or "", observed.animations or {}}
end
return actors, obm.world.player().health
"""


def salvo(fps):
    events = {
        round(2.5 * fps): 'for _, a in ipairs(obm.player.inventory()) do '
                          'if a.class == "smg" then return obm.player.equip(a.ref) end end return false',
        round(3.3 * fps): 'local p = obm.world.player() '
                          'return obm.player.aim_at(p.x + p.fx * 620, p.y - 80, p.z + p.fz * 620)',
        6 * fps: 'return obm.player.weapon_state().magazine == 20',
        7 * fps: 'return obm.player.holster()',
    }
    for shot in range(5):
        events[round((4 + shot * 0.3) * fps)] = "return obm.player.fire()"
    return events


def record(args, mission, gunfire, fps):
    events = salvo(fps) if gunfire else {}
    samples = {round(i * fps / 2) for i in range(25)}
    frames = []
    with tempfile.TemporaryDirectory(prefix="mission-opening-") as directory, mission_session(
        args.executable.resolve(), args.data.resolve(), Path(directory), fps, args.seed, mission, audio=False
    ) as (request, lua):
        previous = 0
        for frame in sorted(samples | events.keys()):
            if frame and request(f"/step?frames={frame - previous}")["frame"] != frame:
                raise RuntimeError(f"Missed frame {frame}")
            previous = frame
            if frame == round(fps / 2):
                lua("return obm.cutscene.skip()")
            if frame in events and lua(events[frame]) != [True]:
                raise RuntimeError(f"{mission} at frame {frame} failed to run {events[frame]}")
            if frame in samples:
                actors, health = lua(OBSERVE)
                by_name = {actor[0]: actor[1:] for actor in actors}
                if not actors or len(by_name) != len(actors):
                    raise RuntimeError(f"{mission} at frame {frame} has missing or duplicate actor names")
                frames.append(by_name)
    return frames, health


def compare(args, mission, gunfire):
    reference, health30 = record(args, mission, gunfire, 30)
    observed, health = record(args, mission, gunfire, args.fps)
    peaks, animation, behaviour = {}, set(), set()
    for i, (low, high) in enumerate(zip(reference, observed)):
        if low.keys() != high.keys():
            raise RuntimeError(f"{mission} at {i / 2}s has different actors: {low.keys() ^ high.keys()}")
        for name, a in low.items():
            b = high[name]
            peaks[name] = max(peaks.get(name, 0), math.dist(a[:3], b[:3]))
            if a[3] != b[3]:
                behaviour.add(name)
            if a[4] != b[4]:
                animation.add(name)
    worst = max(peaks, key=peaks.get)
    return (mission, "salvo" if gunfire else "idle", args.seed, args.fps, len(peaks),
            sum(d > 100 for d in peaks.values()), len(animation), len(behaviour),
            round(health30, 3), round(health, 3), round(peaks[worst], 2), worst)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("data", type=Path, help="PC install, Steam ZIP or Xbox 360 ISO")
    parser.add_argument("--mission", action="append", choices=IDLE, help="Repeat to select more missions")
    parser.add_argument("--seed", type=int, default=47)
    parser.add_argument("--fps", type=int, default=120)
    args = parser.parse_args()
    if not 30 < args.fps <= 240:
        parser.error("Comparison rate must be between 31 and 240 fps")
    writer = csv.writer(sys.stdout)
    writer.writerow(("mission", "scenario", "seed", "fps", "actors", "over_100", "animation_changes",
                     "ai_changes", "health_30", "health_comparison", "peak", "worst_actor"))
    for gunfire, missions in ((False, IDLE), (True, GUNFIRE)):
        for mission in missions:
            if not args.mission or mission in args.mission:
                writer.writerow(compare(args, mission, gunfire))
                sys.stdout.flush()


if __name__ == "__main__":
    main()
