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
ROUTES = {
    "M03": ("HM3AS_BodyGuard_01", (2625.56, -796.79, 784.85)),
    "M05": ("HitmanAs!BodyguardFBI_01_04", (-5216.16, -130.41, -2793.95)),
    "M06": ("HMAS_AssassinCostumeMale_01_Yellow_Guards", (-1880.62, 4.16, -11519.8)),
}
OBSERVE = """
local actors = {}
for _, a in ipairs(obm.world.actors()) do
    local state = obm.ai.state(a.ref) or {}
    local observed = obm.ai.observe(a.ref) or {}
    actors[#actors + 1] = {a.name, a.x, a.y, a.z, state.behaviour or "", observed.animations or {}}
end
local p = obm.world.player()
return actors, {p.health, p.x, p.y, p.z, p.fx, p.fz, obm.mission.game_time()}
"""


def inputs(mission, scenario):
    if scenario == "route":
        disguise, (x, y, z) = ROUTES[mission]
        return {
            75: "return obm.menu.pause()",
            90: "return obm.menu.resume()",
            120: f'return obm.player.set_disguise("{disguise}")',
            150: f'local ok = obm.player.walk_to({x}, {y}, {z}, true) return ok',
            450: 'obm.player.stop() return obm.player.set_disguise("HitmanTemplate")',
            480: 'return obm.player.outfit().suit',
        }
    if scenario == "salvo":
        events = {
            75: 'for _, a in ipairs(obm.player.inventory()) do '
                'if a.class == "smg" then return obm.player.equip(a.ref) end end return false',
            99: 'local p = obm.world.player() '
                'return obm.player.aim_at(p.x + p.fx * 620, p.y - 80, p.z + p.fz * 620)',
            180: 'return obm.player.weapon_state().magazine == 20',
            210: 'return obm.player.holster()',
        }
        for shot in range(5):
            events[120 + shot * 9] = "return obm.player.fire()"
        return events
    if mission == "M00":
        return {30: "return obm.menu.back()"}
    return {}


def record(args, mission, scenario, fps):
    events = {round(tick * fps / 30): code for tick, code in inputs(mission, scenario).items()}
    seconds = 18 if scenario == "route" else 12
    samples = {round(i * fps / 2) for i in range(2 * seconds + 1)}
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
                actors, player = lua(OBSERVE)
                by_name = {actor[0]: actor[1:] for actor in actors}
                if not actors or len(by_name) != len(actors):
                    raise RuntimeError(f"{mission} at frame {frame} has missing or duplicate actor names")
                frames.append((by_name, player))
    return frames


def compare(args, mission, scenario):
    reference = record(args, mission, scenario, 30)
    observed = record(args, mission, scenario, args.fps)
    peaks, animation, behaviour = {}, set(), set()
    for i, ((low, player30), (high, player)) in enumerate(zip(reference, observed)):
        if args.strict and player30 != player:
            raise RuntimeError(f"{mission} at {i / 2}s player or time changed: {player30} vs {player}")
        if low.keys() != high.keys():
            raise RuntimeError(f"{mission} at {i / 2}s has different actors: {low.keys() ^ high.keys()}")
        for name, a in low.items():
            b = high[name]
            if args.strict and a != b:
                raise RuntimeError(f"{mission} at {i / 2}s {name} changed: {a} vs {b}")
            peaks[name] = max(peaks.get(name, 0), math.dist(a[:3], b[:3]))
            if a[3] != b[3]:
                behaviour.add(name)
            if a[4] != b[4]:
                animation.add(name)
    worst = max(peaks, key=peaks.get)
    return (mission, scenario, args.seed, args.fps, len(peaks),
            sum(d > 100 for d in peaks.values()), len(animation), len(behaviour),
            round(player30[0], 3), round(player[0], 3), round(peaks[worst], 2), worst)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("data", type=Path, help="PC install, Steam ZIP or Xbox 360 ISO")
    parser.add_argument("--mission", action="append", choices=IDLE + ("M00", "M13"), help="Repeat to select more missions")
    parser.add_argument("--seed", type=int, default=47)
    parser.add_argument("--fps", type=int, default=120)
    parser.add_argument("--strict", action="store_true", help="Fail on any sampled difference")
    parser.add_argument("--extended", action="store_true", help="Include training, Requiem and disguise routes")
    args = parser.parse_args()
    if not 30 < args.fps <= 240:
        parser.error("Comparison rate must be between 31 and 240 fps")
    writer = csv.writer(sys.stdout)
    writer.writerow(("mission", "scenario", "seed", "fps", "actors", "over_100", "animation_changes",
                     "ai_changes", "health_30", "health_comparison", "peak", "worst_actor"))
    scenarios = [("idle", IDLE), ("salvo", GUNFIRE)]
    if args.extended or any(m in ("M00", "M13") for m in args.mission or ()):
        scenarios.append(("idle", ("M00", "M13")))
    if args.extended:
        scenarios.append(("route", ROUTES))
    for scenario, missions in scenarios:
        for mission in missions:
            if not args.mission or mission in args.mission:
                writer.writerow(compare(args, mission, scenario))
                sys.stdout.flush()


if __name__ == "__main__":
    main()
