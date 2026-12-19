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
# Unique actor name suffixes for the seed 47 replays.
PATROLS = {
    "M01": ("Tourist_GotoParty_Female_01", "Tourist_GotoParty_Male_01", "HangarWorker_01"),
    "M02": ("Pier!Guests!GuestMale_01", "PierToPartyGuard"),
    "M03": (),  # Measure the entrance sentry's run starts below.
    "M04": ("Target2", "Target3", "T3_Bodyguard2"),
    "M06": ("GuardDeliveryguy",),
    "M08": ("Sailor_05",),
    "M10": ("Staff_Dialog_FireAlarm", "SuitecaseMover", "NewlyArrivedOldLadies!CivilianFatFemale_01"),
    "M11": ("PartyGuardBehindTank", "PartyGuardPatrolBarRoomAndElevator",
            "GuestMaleHellDance_01#09", "GuestMaleHellDance_01#04", "GuestFemaleHellDance_01#08"),
    "M12": ("CivilianTouristFemale_02", "CivilianTouristFemale_03", "BodyguardSecretService_06"),
}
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
    if args.check_patrols and mission == "M02":
        seconds = 22  # Include boarding and the start of the elevator ride.
    samples = {round(i * fps / 2) for i in range(2 * seconds + 1)}
    # Check every render after the first shot. Rounding hits to 30 Hz
    # before comparing could hide almost a frame of extra delay.
    health_samples = range(4 * fps, seconds * fps + 1) if args.check_damage else ()
    # A half-second sample can miss a shortened start entirely. Track the
    # two approaches to the entrance independently of the upper-body clips.
    sentry_samples = (range(3 * fps, seconds * fps + 1)
                      if args.check_patrols and mission == "M03" else ())
    sentry = None
    was_starting = False
    transitions = []
    shots = []
    # The guard steps down 60 units as he leaves the pier. Compare the
    # time of that drop independently of the horizontal detour.
    pier_samples = (range(12 * fps, 15 * fps + 1)
                    if args.check_patrols and mission == "M02" else ())
    pier_guard = None
    on_pier = True
    damage = []
    inspections = []
    previous_health = None
    frames = []
    with tempfile.TemporaryDirectory(prefix="mission-opening-") as directory, mission_session(
        args.executable.resolve(), args.data.resolve(), Path(directory), fps, args.seed, mission,
        audio=False, difficulty=3 if args.check_disguise else 0
    ) as (request, lua):
        if sentry_samples:
            # Include misses and record the shooter. The mission clock
            # exposes 1024 Hz ticks as milliseconds on the results screen.
            lua("""
                shots = {}
                obm.on("actor_fired", function(actor)
                    table.insert(shots, {actor.name, math.floor(obm.mission.game_time() * 1000 + 0.5)})
                end)
            """)
        if args.check_disguise:
            lua("""
                inspections = {}
                obm.intercept("suspicion", function(observer, loss)
                    table.insert(inspections, {observer.name, obm.mission.game_time(), loss})
                end)
            """)
        previous = 0
        for frame in sorted(samples.union(health_samples, sentry_samples, pier_samples, events)):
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
            if frame in sentry_samples:
                if sentry is None:
                    refs = lua('for _, a in ipairs(obm.world.actors()) do '
                               'if a.name:match("!BodyGuardSentry1$") then return a.ref end end')
                    if not refs:
                        raise RuntimeError(f"M03 entrance sentry missing at {fps} fps")
                    sentry = refs[0]
                clips, = lua(f"return obm.ai.observe({sentry}).animations or {{}}")
                starting = any(clip.endswith("#Run_Start") for clip in clips)
                if starting != was_starting:
                    transitions.append(frame)
                    was_starting = starting
            if frame in pier_samples:
                if pier_guard is None:
                    pier_guard, = lua('for _, a in ipairs(obm.world.actors()) do '
                                      'if a.name:match("!PierToPartyGuard$") then return a.ref end end')
                height, = lua(f"return obm.world.actor({pier_guard}).y")
                if (height > -3970) != on_pier:
                    transitions.append(frame)
                    on_pier = height > -3970
            if frame in health_samples:
                health = player[0] if frame in samples else lua("return obm.world.player().health")[0]
                if previous_health is not None and health < previous_health:
                    damage.append((frame, previous_health - health))
                previous_health = health
        if sentry_samples:
            shots, = lua("return shots")
        if args.check_disguise:
            inspections, = lua("return inspections")
    return frames, damage, transitions, inspections, shots


def compare(args, mission, scenario):
    reference, damage30, events30, checks30, shots30 = record(args, mission, scenario, 30)
    observed, damage, events, checks, shots = record(args, mission, scenario, args.fps)
    if args.check_disguise:
        # Inspections are discrete. Check every observer and timestamp as
        # well as the loss, which varies continuously with viewing distance.
        def describe(samples):
            return (f"{len(samples)} checks at {[t for _, t, _ in samples]}, "
                    f"total loss {sum(loss for _, _, loss in samples):.7f}")

        report = f"M03 Professional at 30 fps {describe(checks30)} vs {args.fps} fps {describe(checks)}"
        if (not checks30 or len(checks30) != len(checks)
                or any(a != b or abs(t - u) > 2 / 30 for (a, t, _), (b, u, _) in zip(checks30, checks))
                or not math.isclose(sum(x[2] for x in checks30), sum(x[2] for x in checks), rel_tol=0.03)):
            raise RuntimeError(report)
        print(report, file=sys.stderr)
    if args.check_patrols and mission in ("M02", "M03"):
        label, count = ("pier descent", 1) if mission == "M02" else ("Run_Start entry/exit", 4)
        report = f"{mission} {label} frames at 30 fps {events30} vs {args.fps} fps {events}"
        if (len(events30) != count or len(events) != count
                or any(abs(a * args.fps - b * 30) > 2 * args.fps for a, b in zip(events30, events))):
            raise RuntimeError(report)
        print(report, file=sys.stderr)
    if args.check_patrols and mission == "M03":
        # Two guards may fire in the same interval. Compare each guard's
        # sequence independently of the order that callbacks arrived in.
        def by_shooter(events):
            times = {}
            for name, tick in events:
                times.setdefault(name, []).append(tick)
            return times

        base, high = by_shooter(shots30), by_shooter(shots)
        if (not base or base.keys() != high.keys()
                or any(len(base[k]) != len(high[k]) for k in base)
                or any(abs(a - b) * 30 > 2 * 1024 for k in base for a, b in zip(base[k], high[k]))):
            raise RuntimeError(f"M03 firing ticks at 30 fps {base} vs {args.fps} fps {high}")
        largest = max(abs(a - b) for k in base for a, b in zip(base[k], high[k]))
        print(f"M03 matched {len(shots)} shots, largest difference {largest} ticks", file=sys.stderr)
    if args.check_damage:
        final30, final = reference[-1][1][0], observed[-1][1][0]
        # A torso hit and a shoulder hit can trade places without changing
        # the number of hits or the health left at the end of the replay.
        if (not damage30 or len(damage30) != len(damage)
                or any(abs(a * args.fps - b * 30) > 2 * args.fps or abs(loss30 - loss) > 0.01
                       for (a, loss30), (b, loss) in zip(damage30, damage))
                or abs(final30 - final) > 0.01):
            hits30 = [(frame, round(loss, 3)) for frame, loss in damage30]
            hits = [(frame, round(loss, 3)) for frame, loss in damage]
            raise RuntimeError(f"{mission} (frame, damage) at 30 fps {hits30} vs {args.fps} fps {hits}, "
                               f"health {final30:.3f} vs {final:.3f}")
    peaks, animation, behaviour = {}, set(), set()
    for i, ((low, player30), (high, player)) in enumerate(zip(reference, observed)):
        if args.strict and player30 != player:
            raise RuntimeError(f"{mission} at {i / 2}s player or time changed: {player30} vs {player}")
        if low.keys() != high.keys():
            raise RuntimeError(f"{mission} at {i / 2}s has different actors: {low.keys() ^ high.keys()}")
        if args.check_patrols:
            for actor in PATROLS[mission]:
                matches = [name for name in low if name.endswith("!" + actor)]
                if len(matches) != 1:
                    raise RuntimeError(f"{mission} expected one {actor}, found {matches}")
                name = matches[0]
                a, b = low[name], high[name]
                # Allow two steps for tourists walking together at 119–127
                # units/s. The other patrols have a one-step limit.
                tolerance = 8 if actor.startswith(("CivilianTourist", "Tourist_GotoParty")) else 5
                distance = math.dist(a[:3], b[:3])
                if actor == "PierToPartyGuard" and 12 <= i / 2 <= 15:
                    distance = math.dist(a[:3:2], b[:3:2])
                if actor == "Pier!Guests!GuestMale_01":
                    # Check walking separately from the 300 units/s lift.
                    distance = math.dist(a[:3:2], b[:3:2])
                    if abs(a[1] - b[1]) > 20:
                        raise RuntimeError(f"M02 lift at {i / 2}s changed height: {a[1]} vs {b[1]}")
                    if 12 < i / 2 <= 14:
                        # Replaying accumulated off-screen time can move the
                        # guest twice even when both rates agree. Allow one
                        # extra 30 Hz step at his 127 units/s walking speed.
                        for frames, fps, current in ((reference, 30, a), (observed, args.fps, b)):
                            previous = frames[i - 1][0][name]
                            travel = math.dist(previous[:3:2], current[:3:2])
                            if travel > 127 * (0.5 + 1 / 30):
                                raise RuntimeError(f"M02 at {i / 2}s and {fps} fps walked {travel} in 0.5s")
                if distance > tolerance or a[3] != b[3]:
                    raise RuntimeError(f"{mission} at {i / 2}s {name} changed: {a[:4]} vs {b[:4]}")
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
    parser.add_argument("--check-patrols", action="store_true", help="Check seed 47 tourists in M01, elevator entry in M02, formations in M04, stair movement in M08, the M12 tourist queue and patrols under gunfire in M03, M06, M10 and M11")
    parser.add_argument("--check-damage", action="store_true", help="Check M03 hit timing within two 30 Hz frames, damage per hit and final health")
    parser.add_argument("--check-disguise", action="store_true", help="Check M03 Professional inspection timing and total suspicion")
    parser.add_argument("--extended", action="store_true", help="Include training, Requiem and disguise routes")
    args = parser.parse_args()
    if not 30 < args.fps <= 240:
        parser.error("Comparison rate must be between 31 and 240 fps")
    if args.check_patrols and (args.seed != 47 or args.extended or any(m not in PATROLS for m in args.mission or ())):
        parser.error("--check-patrols requires seed 47, standard scenarios and missions M01, M02, M03, M04, M06, M08, M10, M11 or M12")
    if args.check_damage and (args.extended or args.check_patrols or any(m != "M03" for m in args.mission or ())):
        parser.error("--check-damage runs only the M03 gunfire scenario")
    if args.check_disguise and (args.extended or args.check_patrols or args.check_damage or args.seed != 47
                                or any(m != "M03" for m in args.mission or ())):
        parser.error("--check-disguise runs only the seed 47 M03 Professional disguise route")
    writer = csv.writer(sys.stdout)
    writer.writerow(("mission", "scenario", "seed", "fps", "actors", "over_100", "animation_changes",
                     "ai_changes", "health_30", "health_comparison", "peak", "worst_actor"))
    scenarios = [("idle", IDLE), ("salvo", GUNFIRE)]
    if args.extended or any(m in ("M00", "M13") for m in args.mission or ()):
        scenarios.append(("idle", ("M00", "M13")))
    if args.extended:
        scenarios.append(("route", ROUTES))
    if args.check_patrols:
        scenarios = [("idle", [m for m in PATROLS if m not in GUNFIRE]),
                     ("salvo", [m for m in PATROLS if m in GUNFIRE])]
    if args.check_damage:
        scenarios = [("salvo", ("M03",))]
    if args.check_disguise:
        scenarios = [("route", ("M03",))]
    for scenario, missions in scenarios:
        for mission in missions:
            if not args.mission or mission in args.mission:
                writer.writerow(compare(args, mission, scenario))
                sys.stdout.flush()


if __name__ == "__main__":
    main()
