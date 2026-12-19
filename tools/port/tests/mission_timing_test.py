"""Compare mission openings, movement, weapon handling and slow motion against 30 fps."""

import argparse
from contextlib import contextmanager
import http.client
import json
import math
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time


OBSERVE = """
local alert, moving, safe = false, false, false
local upstairs, jogging = false, false
local positions = {}
for _, actor in ipairs(obm.world.actors()) do
    local name = actor.name:match("!([^!]+)$")
    if name == "Witness" or name == "FBI_WitnessGuard" or name == "FBI_LeftFrontSide" then
        positions[name] = {actor.x, actor.y, actor.z}
    end
    if actor.name:find("FBI") then
        local state = obm.ai.state(actor.ref)
        if state and (state.behaviour == "alerted" or state.behaviour == "combat") then
            alert = true
        end
    elseif actor.name == "Characters!Specials!Witness" then
        moving = obm.ai.state(actor.ref).moving
        safe = actor.room == "M05_MH_Storage_101"
        upstairs = actor.y >= 399
    elseif name == "JoggerMale" then
        jogging = obm.ai.state(actor.ref).moving
    end
end
return alert, moving, safe, upstairs, jogging, positions
"""


def hedge_burst(fps):
    events = {
        round(fps * 0.8): 'for _, a in ipairs(obm.player.inventory()) do '
                          'if a.class == "smg" then return obm.player.equip(a.ref) end end return false',
        round(fps * 1.45): 'return obm.player.aim_at(-3850,45,-1940)',
    }
    for shot in range(5):
        events[round(fps * (1.8 + shot / 4))] = "return obm.player.fire()"
    events[round(fps * 3.4)] = "return obm.player.weapon_state().magazine == 20"
    return events


@contextmanager
def mission_session(executable, data, directory, fps, seed, mission, *, audio, difficulty=0, room_reverb=False):
    config = {"schema_version": 1, "game": {"version": "pc", "fast_loads": True},
              "launcher": {"defaults_chosen": True, "loadout_slot": 1,
                           "loadouts": ["v2,2,5,0,0,0,0,0,0,0", "", "", "", ""]}}
    if room_reverb:
        config["audio"] = {"reverb": "room"}
    (directory / "obm.config.json").write_text(json.dumps(config))
    args = [executable, "--play", "--skip-intros", "--mission", mission, "--no-movies",
            "--window-mode", "windowed", "--width", "512", "--height", "288",
            "--user-dir", directory, "--pc-install", data, "--difficulty", str(difficulty),
            "--fps", str(fps), "--debug-server", "0", "--deterministic"]
    if mission == "M00":
        index = args.index("--mission")
        args[index:index + 2] = ["--scene", "M00/M00_Main"]
    log = directory / "timing.log"
    port = None

    def request(path, body=None):
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=60)
        try:
            conn.request("POST", path, body)
            response = conn.getresponse()
            result = json.loads(response.read())
            if response.status != 200:
                raise RuntimeError(result)
            return result
        finally:
            conn.close()

    def lua(code):
        response = request("/lua", code)
        if "results" not in response:
            raise RuntimeError(response)
        return response["results"]

    env = os.environ.copy()
    if audio:
        env["OPENBLOOD_DETERMINISTIC_AUDIO"] = "1"
    else:
        env.pop("OPENBLOOD_DETERMINISTIC_AUDIO", None)
    with log.open("w") as stream:
        process = subprocess.Popen(args, stdout=stream, stderr=subprocess.STDOUT,
                                   env=env)
    try:
        deadline = time.monotonic() + 90
        while process.poll() is None and time.monotonic() < deadline:
            match = re.search(r"listening on http://127\.0\.0\.1:(\d+)", log.read_text(errors="replace"))
            if match:
                port = int(match[1])
                break
            time.sleep(0.05)
        if not port:
            raise RuntimeError(log.read_text(errors="replace")[-2000:])
        if request("/pause")["frame"] != 0:
            raise RuntimeError("Missed the first gameplay frame")
        lua(f"obm.dev.seed({seed}) return true")
        yield request, lua
    finally:
        if process.poll() is None and port:
            try:
                request("/quit")
            except (OSError, http.client.HTTPException):
                pass
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def replay(executable, data, directory, fps, seed, idle):
    with mission_session(executable, data, directory, fps, seed, "M05", audio=True) as (request, lua):
        events = {} if idle else hedge_burst(fps)
        # Retail shows both routes. A fixed port seed should reproduce its
        # own route whether the game renders one or four frames per tick.
        if idle:
            required = {"movement", "upstairs", "jogger"}
        else:
            required = {"alert", "movement", "panic room" if seed in (23, 47) else "upstairs"}
        milestones, path = {}, {}
        previous = 0
        # Sample the first render frame to complete each gameplay interval.
        # Rates like 44 Hz alternate between one and two frames per interval.
        samples = {(tick * fps + 29) // 30: tick / 30 for tick in range(1, 32 * 30 + 1)}
        for frame in sorted(samples | events.keys()):
            if request(f"/step?frames={frame - previous}")["frame"] != frame:
                raise RuntimeError(f"Missed frame {frame}")
            previous = frame
            if frame in events and lua(events[frame]) != [True]:
                raise RuntimeError(f"Failed at frame {frame}: {events[frame]}")
            if frame in samples:
                *flags, positions = lua(OBSERVE)
                if frame <= fps * 12:
                    if len(positions) != 3:
                        raise RuntimeError(f"Missing actors at frame {frame}")
                    path[samples[frame]] = positions
                for name, seen in zip(("alert", "movement", "panic room", "upstairs", "jogger"), flags):
                    if seen and name in required:
                        milestones.setdefault(name, frame / fps)
                if milestones.keys() == required:
                    break
        print(f"{seed=} {fps=} {milestones}", flush=True)
        if missing := required - milestones.keys():
            raise RuntimeError(f"Missing mission milestones for {seed=} {fps=}: {sorted(missing)}")
        return milestones, path


def check_motion(executable, data, directory, fps):
    # A sequence of different pictures is not sufficient. Check that the
    # game itself advances the player and clock on each rendered frame.
    with mission_session(executable, data, directory, fps, 47, "M05", audio=False) as (request, lua):
        request(f"/step?frames={2 * fps}")
        started, start_x, start_z = lua("local p = obm.world.player() "
                                       "return obm.player.walk_to(p.x + p.fx * 800, p.y, p.z + p.fz * 800, true), p.x, p.z")
        if not started:
            raise RuntimeError(f"Could not start walking at {fps} fps")
        request("/step?frames=1")
        first_x, first_z = lua("local p = obm.world.player() return p.x, p.z")
        first = math.hypot(first_x - start_x, first_z - start_z)
        warmup = fps // 2
        request(f"/step?frames={warmup - 1}")
        mid_x, mid_z = lua("local p = obm.world.player() return p.x, p.z")
        request(f"/step?frames={fps - warmup}")
        previous = None
        for offset in range(fps // 5 + 1):
            if offset:
                request("/step?frames=1")
            clock, x, z = lua("local p = obm.world.player() return obm.mission.game_time(), p.x, p.z")
            # The end-of-mission clock reports 1/1024 s ticks as milliseconds.
            expected = (3 + offset / fps) * 1024
            if abs(clock * 1000 - expected) > 1 or previous == (x, z):
                raise RuntimeError(f"Gameplay stalled or clock drifted at {fps} fps, frame {offset}: {clock}, {x}, {z}")
            if offset == 0:
                distance = math.hypot(x - start_x, z - start_z)
                speed = math.hypot(x - mid_x, z - mid_z) * fps / (fps - warmup)
            previous = (x, z)
        # A fresh stick sample must take effect before movement, including
        # switching from mouse to controller. Allow one tick of quantization.
        if abs(first - speed / fps) > speed / 1024:
            raise RuntimeError(f"Incorrect first movement step at {fps} fps: {first:.3f} units")
        # A pulse lasting just one input poll must reach exactly one update.
        lua("obm.player.stop() return true")
        request(f"/step?frames={warmup}")
        position = "local p = obm.world.player() return p.x, p.z"
        origin = lua(position)
        request("/input", "0 1 lefty -1")
        request("/step?frames=1")
        moved = lua(position)
        request("/step?frames=2")
        if abs(math.dist(origin, moved) - speed / fps) > speed / 1024 or math.dist(moved, lua(position)) > 0.01:
            raise RuntimeError(f"Single stick sample was lost or repeated at {fps} fps")
        print(f"{fps} fps: {first:.2f} units on first frame, {distance:.2f} units in first second, "
              f"{speed:.2f} units/s after warmup, "
              "player and clock advanced every frame", flush=True)
        return distance, speed


def check_inventory(executable, data, directory, fps):
    # M06 has more audio environments than table entries. It also starts
    # with a known item order for this loadout.
    with mission_session(executable, data, directory, fps, 47, "M06", audio=True, room_reverb=True) as (request, lua):
        skip = round(0.5 * fps)
        request(f"/step?frames={skip}")
        lua("return obm.cutscene.skip()")
        request(f"/step?frames={3 * fps - skip}")
        hold = f"0 {fps * 20} keyboard\n0 {fps * 20} mouseright"
        request("/input", hold)
        request(f"/step?frames={fps}")
        observe = 'local m=obm.menu.current() or {} return obm.mission.game_time(),m.window or ""'
        paused, window = lua(observe)
        if window != "InventoryMenu":
            raise RuntimeError(f"Inventory did not open at {fps} fps")
        # A frozen menu clock never clears the 100 ms input guard, so the
        # wheel is ignored and releasing the button equips the fiber wire.
        request("/input", hold + "\n0 4 mousewheel 1")
        request(f"/step?frames={fps}")
        if lua(observe) != [paused, window]:
            raise RuntimeError(f"Inventory closed or gameplay advanced at {fps} fps")
        lua("obm.dev.clear_input()")
        request("/input", f"0 {fps * 20} keyboard")
        request(f"/step?frames={fps}")
        resumed, window = lua(observe)
        item, = lua("return obm.world.player().weapon")
        if window or resumed <= paused or item != "Equip_BombRemote_01":
            raise RuntimeError(f"Inventory release at {fps} fps left {window=} {resumed=} {item=}")
    log = (directory / "timing.log").read_text(errors="replace")
    if not re.search(r"reverb: .*?74 of 74 with an environment, 73 table entries", log):
        raise RuntimeError(f"M06 room effects did not cover all environments at {fps} fps")
    print(f"{fps} fps: inventory selected {item}, gameplay resumed, 74 room effects matched", flush=True)


def equip_m05(request, lua, fps, kind):
    skip = round(0.5 * fps)
    request(f"/step?frames={skip}")
    lua("return obm.cutscene.skip()")
    request(f"/step?frames={2 * fps - skip}")
    inventory, = lua("return obm.player.inventory()")
    ref = next(item["ref"] for item in inventory if item["class"] == kind)
    if lua(f"return obm.player.equip({ref})") != [True]:
        raise RuntimeError(f"Could not equip {kind}")
    request(f"/step?frames={fps}")
    return ref


def check_crowd(executable, data, directory, fps, seed, fire):
    with mission_session(executable, data, directory, fps, seed, "M06", audio=False) as (request, lua):
        skip = round(0.5 * fps)
        request(f"/step?frames={skip}")
        lua("return obm.cutscene.skip()")
        request(f"/step?frames={2 * fps - skip}")
        if fire and lua('for _, a in ipairs(obm.player.inventory()) do '
                        'if a.class == "smg" then return obm.player.equip(a.ref) end end return false') != [True]:
            raise RuntimeError("Could not equip M06 MP7")
        request(f"/step?frames={fps}")
        before = request("/crowd")
        if not before or any(m["state"] == 4 for m in before):
            raise RuntimeError("Expected a calm M06 crowd")
        if fire and lua("return obm.player.fire()") != [True]:
            raise RuntimeError("Could not fire M06 MP7")
        request("/step?frames=1")
        during = request("/crowd")
        if not any(a["x"] != b["x"] or a["y"] != b["y"] for a, b in zip(before, during)):
            raise RuntimeError("Crowd movement stalled between decisions")
        request(f"/step?frames={2 * fps - 1}")
        after = request("/crowd")
        if any(m["state"] == 4 for m in after) != fire:
            raise RuntimeError("Unexpected M06 panic response")
        return before, after


def compare_crowd(session, rates, seed, fire):
    reference = check_crowd(*session, 30, seed, fire)
    for rate in rates:
        observed = check_crowd(*session, rate, seed, fire)
        for seconds, base, current in zip((3, 5), reference, observed):
            if len(current) != len(base):
                raise SystemExit("M06 crowd size changed")
            changed = sum(a["state"] != b["state"] for a, b in zip(base, current))
            gaps = [math.hypot(a["x"] - b["x"], a["y"] - b["y"]) for a, b in zip(base, current)]
            print(f"{rate} fps M06 {seconds}s {'MP7' if fire else 'idle'}: {changed}/{len(base)} states differ, "
                  f"mean gap {sum(gaps) / len(gaps):.6f}, max {max(gaps):.4f} cells", flush=True)
            # Equipping the MP7 changes the camera and its visible push
            # list. Allow two 30 Hz strides on the 100-unit M06 grid,
            # walking at 150 units/s before firing and running at 390 after.
            limit = (0.10 if seconds == 3 else 0.26) if fire else 0.01
            if changed or max(gaps) > limit:
                raise SystemExit("M06 crowd diverged")


def check_lockpick(executable, data, directory, fps, seed):
    with mission_session(executable, data, directory, fps, seed, "M05", audio=False) as (request, lua):
        skip = round(0.5 * fps)
        request(f"/step?frames={skip}")
        lua("return obm.cutscene.skip()")
        request(f"/step?frames={2 * fps - skip}")
        doors, = lua("return obm.world.doors()")
        door = next(d for d in doors if d["locked"] and d["name"] == "D05A_DoorD_03_01")
        x, z, ref = door["x"], door["z"], door["ref"]
        lua(f"return obm.world.set_pos(obm.world.player().ref,{x - 75},0,{z})")
        request(f"/step?frames={round(0.1 * fps)}")
        lua(f"return obm.player.aim_at({x},125,{z})")
        request(f"/step?frames={skip}")
        actions, = lua("return obm.player.actions()")
        index = next(a["index"] for a in actions if a["ref"] == ref and a["action"] == "door")
        if lua(f"return obm.player.do_action({index})") != [True]:
            raise RuntimeError("Could not start picking the M05 door")
        request(f"/step?frames={fps}")
        for frame in range(fps, 5 * fps):
            if lua(f"return obm.world.door({ref}).locked") == [False]:
                print(f"{fps} fps seed {seed}: M05 lock opened in {frame / fps:.4f}s", flush=True)
                return frame / fps
            request("/step?frames=1")
        raise RuntimeError(f"M05 door stayed locked at {fps} fps for seed {seed}")


def check_handling(executable, data, directory, fps):
    with mission_session(executable, data, directory, fps, 47, "M05", audio=False) as (request, lua):
        equip_m05(request, lua, fps, "smg")
        ammo, = lua("return obm.player.weapon_state().magazine")
        if lua("return obm.player.fire()") != [True]:
            raise RuntimeError("Could not fire MP7")
        request(f"/step?frames={fps}")
        x, y, z, left = lua("local c=obm.camera.get_pose() return c.fx,c.fy,c.fz,obm.player.weapon_state().magazine")
        if left != ammo - 1:
            raise RuntimeError(f"Expected one round at {fps} fps, fired {ammo - left}")

    with mission_session(executable, data, directory, fps, 47, "M05", audio=False) as (request, lua):
        ref = equip_m05(request, lua, fps, "sedative")
        # Hold through full charge. Input ticks and render frames use different clocks.
        request("/input", f"0 {fps * 20} keyboard\n0 {fps * 20} G")
        request(f"/step?frames={2 * fps}")
        lua("obm.dev.clear_input()")
        request("/input", f"0 {fps * 20} keyboard")
        position = (f"for _,v in ipairs(obm.world.items()) do if v.ref=={ref} "
                    "then return v.x,v.z,v.owned end end")
        x0, z0, held = lua(position)
        if not held:
            raise RuntimeError("Syringe released before end of charge")
        distance = 0
        release = None
        for frame in range(1, fps + 1):
            request("/step?frames=1")
            px, pz, held = lua(position)
            if not held:
                if release is None:
                    release = frame / fps
                distance = max(distance, math.hypot(px - x0, pz - z0))
        if release is None or distance == 0:
            raise RuntimeError("No syringe throw observed")
    print(f"{fps} fps: MP7 direction {x:.6f}, {y:.6f}, {z:.6f}, release {release:.4f}s, range {distance:.2f}", flush=True)
    return (x, y, z), release, distance


def check_throw(executable, data, directory, fps, device, key, hold, kind, *, impulse=False):
    with mission_session(executable, data, directory, fps, 47, "M05", audio=False) as (request, lua):
        ref = equip_m05(request, lua, fps, kind)
        # Match the level Steam M05 throw from spawn. aim_at measures
        # height from the player's feet and the camera changes with equipment.
        height = 173.15 if kind == "coin" else 191
        lua(f"local p=obm.world.player() return obm.player.aim_at(p.x+p.fx*2000,p.y+{height},p.z+p.fz*2000)")
        request(f"/step?frames={fps}")
        x0, z0 = lua("local p=obm.world.player() return p.x,p.z")
        # A rotating syringe can slow at the end of each turn in midair.
        # The first contact callback excludes subsequent bounces and sliding.
        lua(f"obm.physics.on_collision({ref}, function(hit) first_hit = first_hit or hit end)")
        request("/input", f"0 {fps * 20} {device}\n0 {fps * 20} {key}")
        request(f"/step?frames={round(hold * fps)}")
        lua("obm.dev.clear_input()")
        request("/input", f"0 {fps * 20} {device}")
        position = (f"for _,v in ipairs(obm.world.items()) do if v.ref=={ref} "
                    "then return v.x,v.z,v.owned end end")
        if not lua(position)[2]:
            raise RuntimeError(f"{kind} released before end of charge")
        for frame in range(1, fps + 1):
            request("/step?frames=1")
            x, z, held = lua(position)
            if not held:
                break
        else:
            raise RuntimeError(f"No {kind} release observed at {fps} fps")
        pitch, = lua("return obm.camera.get_pose().fy")
        if abs(pitch) > 0.002:
            raise RuntimeError(f"Expected level {kind} throw, got camera Y {pitch}")
        samples = round(0.1 * fps)
        request(f"/step?frames={samples}")
        px, pz, _ = lua(position)
        speed = math.hypot(px - x, pz - z) * fps / samples
        if impulse:
            # Read back the stored velocity on the same frame so gravity
            # and drag cannot hide a change to an unrelated axis.
            delta = lua(f"""
                local ref = {ref}
                local v, mass = obm.physics.velocity(ref)
                assert(v and mass > 0 and not first_hit)
                assert(obm.physics.impulse(ref, obm.vec3(mass * 100, 0, 0)))
                local u = obm.physics.velocity(ref)
                return u.x - v.x, u.y - v.y, u.z - v.z
            """)
            if math.dist(delta, (100, 0, 0)) > 0.1:
                raise SystemExit(f"M05 airborne impulse changed velocity by {delta} at {fps} fps")
        request(f"/step?frames={round(0.6 * fps)}")
        hit, = lua("return first_hit or false")
        if not hit:
            raise RuntimeError(f"No {kind} collision callback for {key} at {fps} fps")
        distance = math.hypot(hit["x"] - x0, hit["z"] - z0)
        print(f"{fps} fps {kind} {key} {hold}s: release {frame / fps:.4f}s, "
              f"early speed {speed:.1f}, range {distance:.1f}", flush=True)
        return frame / fps, speed, distance


def check_draw(executable, data, directory, fps):
    with mission_session(executable, data, directory, fps, 47, "M03", audio=False) as (request, lua):
        skip, equip = round(0.5 * fps), round(2.5 * fps)
        request(f"/step?frames={skip}")
        lua("return obm.cutscene.skip()")
        request(f"/step?frames={equip - skip}")
        if lua('for _, item in ipairs(obm.player.inventory()) do '
               'if item.class == "smg" then return obm.player.equip(item.ref) end end') != [True]:
            raise RuntimeError("Could not equip the MP7")

        def wait_for_weapon(in_hand):
            for frame in range(1, fps + 1):
                request("/step?frames=1")
                if lua("return obm.player.weapon_state() ~= nil") == [in_hand]:
                    return frame
            raise RuntimeError(f"MP7 did not change hands within one second at {fps} fps")

        # Sample both callbacks. Start holstering at the same mission time
        # as the gunfire replay, well after the draw animation has ended.
        reveal = wait_for_weapon(True)
        request(f"/step?frames={7 * fps - equip - reveal}")
        if lua("return obm.player.holster()") != [True]:
            raise RuntimeError("Could not holster the MP7")
        release = wait_for_weapon(False)
        print(f"{fps} fps: MP7 drawn in {reveal / fps:.4f} s, holstered in {release / fps:.4f} s", flush=True)
        return reveal / fps, release / fps


def check_requiem(executable, data, directory, fps):
    # Stay on the table through two heartbeats. The mission clock returns
    # game ticks divided by 1000, even though a second contains 1024 ticks.
    with mission_session(executable, data, directory, fps, 47, "M13", audio=False) as (request, lua):
        samples = []
        for second in range(1, 8):
            if request(f"/step?frames={fps}")["frame"] != second * fps:
                raise RuntimeError(f"Missed Requiem sample at {second} s")
            clock, health = lua("return obm.mission.game_time(), obm.world.player().health")
            if health != 1 or not 0 < clock < second / 2:
                raise RuntimeError(f"Unexpected Requiem state at {second} s: {clock}, {health}")
            samples.append(round(clock * 1000))
        print(f"{fps} fps: Requiem game ticks at one-second intervals {samples}", flush=True)
        return samples


def check_blast(executable, data, directory, fps, seed):
    # Use the mission bomb. obm.world.explode bypasses its damage and
    # hit location calculations and calls DieByForce directly.
    with mission_session(executable, data, directory, fps, seed, "M05", audio=False) as (request, lua):
        skip = (fps + 1) // 2
        request(f"/step?frames={skip}")
        lua("return obm.cutscene.skip()")
        request(f"/step?frames={2 * fps - skip}")
        sample = """
            for _, actor in ipairs(obm.world.actors()) do
                if actor.name:match("!FBI_LeftFrontSide$") then
                    return actor.x, actor.y, actor.z, obm.ai.state(actor.ref).state
                end
            end
        """
        x, y, z, state = lua(sample)
        if state != "awake" or lua(f"""
            local bomb = obm.world.spawn_item("Equip_Bomb_01", {x + 100}, {y + 60}, {z})
            return bomb and obm.scripts.send(bomb, "HM3ExplodeBombNoDelay")
        """) != [True]:
            raise SystemExit(f"M05 blast setup failed at {fps} fps")
        path = []
        frame = 0
        for interval in (1, 2, 3, 4, 6, 9, 12, 15, 20, 30, 45, 60):
            end = (interval * fps + 29) // 30
            request(f"/step?frames={end - frame}")
            frame = end
            *pos, state = lua(sample)
            if interval >= 2 and state != "dead":
                raise SystemExit(f"M05 blast failed to kill the guard at {fps} fps")
            path.append(pos)
        if math.dist((x, y, z), path[-1]) < 100:
            raise SystemExit(f"M05 blast did not move the guard at {fps} fps")
        return path


def check_fall(executable, data, directory, fps, seed):
    # The lounge NPC falls off screen after a scripted ten-second sleep.
    # Record the wake separately so a scheduler delay cannot be confused
    # with a change in the physics step or the random limb constraint.
    with mission_session(executable, data, directory, fps, seed, "M02", audio=False) as (request, lua):
        frame = 0

        def advance(interval):
            nonlocal frame
            end = (interval * fps + 29) // 30
            request(f"/step?frames={end - frame}")
            frame = end

        advance(15)
        lua("return obm.cutscene.skip()")
        sample = """
            for _, actor in ipairs(obm.world.actors()) do
                if actor.name:match("!TargetBunny$") then
                    return actor.x, actor.y, actor.z, obm.ai.state(actor.ref).state
                end
            end
        """
        for interval in range(300, 331):
            advance(interval)
            pos = lua(sample)
            if interval == 300 and pos[3] != "awake":
                raise SystemExit(f"M02 actor did not start awake at {fps} fps")
            if pos[3] == "unconscious":
                break
        if pos[3] != "unconscious":
            raise SystemExit(f"Unexpected M02 collapse at {fps} fps for seed {seed}")
        path = [pos[:3]]
        for delay in (3, 6, 9, 12, 15, 30, 45, 60):
            advance(interval + delay)
            pos = lua(sample)
            if pos[3] != "unconscious":
                raise SystemExit(f"M02 actor woke during the fall at {fps} fps")
            path.append(pos[:3])
        if math.dist(path[0], path[-1]) < 5:
            raise SystemExit(f"M02 ragdoll did not move at {fps} fps")
        print(f"M02 seed {seed}, {fps} fps, collapse at {interval / 30:.3f}s", flush=True)
        return interval, path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("data", type=Path, help="PC install, Steam ZIP or Xbox 360 ISO")
    parser.add_argument("--seed", action="append", type=int, choices=(8, 23, 47, 153))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--idle", action="store_true", help="Stay at spawn and track the jogger and Vinnie")
    parser.add_argument("--fps", type=int, action="append", help="Comparison rate, repeatable (default 120)")
    mode.add_argument("--motion", action="store_true", help="Check per-frame player movement and game time instead")
    mode.add_argument("--inventory", action="store_true", help="Check M06 inventory selection, pause and room audio")
    mode.add_argument("--handling", action="store_true", help="Check M05 MP7 recoil and charged syringe throw")
    mode.add_argument("--crowd", action="store_true", help="Compare M06 crowd motion and panic after one MP7 shot")
    mode.add_argument("--lockpick", action="store_true", help="Time the M05 double door lock from the action prompt")
    mode.add_argument("--throws", action="store_true", help="Check M05 poison syringe and Silverballer throws")
    mode.add_argument("--impulse", action="store_true", help="Apply a lateral impulse to a flying coin in M05")
    mode.add_argument("--coins", action="store_true", help="Check M05 keyboard and pad coin throws")
    mode.add_argument("--draw", action="store_true", help="Check MP7 draw and holster timing in M03")
    mode.add_argument("--blast", action="store_true", help="Compare M05 bomb damage reaction and landing")
    mode.add_argument("--fall", action="store_true", help="Check the scripted off-screen fall in M02")
    mode.add_argument("--requiem", action="store_true", help="Check M13 slow motion through two heartbeats")
    args = parser.parse_args()
    rates = args.fps or [120]
    if any(not 30 < rate <= 240 for rate in rates):
        parser.error("Comparison rates must be between 31 and 240 fps")
    with tempfile.TemporaryDirectory(prefix="mission-timing-") as directory:
        session = args.executable.resolve(), args.data.resolve(), Path(directory)
        if args.inventory:
            for rate in [30, *rates]:
                check_inventory(*session, rate)
            return
        if args.crowd:
            for seed in args.seed or [47]:
                for fire in (False, True):
                    compare_crowd(session, rates, seed, fire)
            return
        if args.lockpick:
            for seed in args.seed or [8, 23, 47, 153]:
                reference = check_lockpick(*session, 30, seed)
                for rate in rates:
                    if abs(check_lockpick(*session, rate, seed) - reference) > 2 / 30 + 1e-6:
                        raise SystemExit(f"M05 lockpick diverged at {rate} fps for seed {seed}")
            return
        if args.throws:
            # Steam 251797, G at level aim. A rotating item's origin moves
            # around its centroid, so compare contact range, not origin speed.
            for kind, hold, low, high in (("poison", 0.5, 632, 653),
                                          ("poison", 2.0, 1224, 1226),
                                          ("pistol", 2.0, 1027, 1342)):
                for rate in [30, *rates]:
                    when, _, travel = check_throw(*session, rate, "keyboard", "G", hold, kind)
                    if rate == 30:
                        release, distance = when, travel
                    if (abs(when - 0.45) > 2 / 30 or abs(when - release) > 2 / 30
                            or abs(travel - distance) > 0.05 * distance
                            or not 0.94 * low <= travel <= 1.06 * high):
                        raise SystemExit(f"M05 {kind} held {hold}s diverged at {rate} fps")
            return
        if args.impulse:
            for rate in [30, *rates]:
                check_throw(*session, rate, "keyboard", "G", 2, "coin", impulse=True)
            return
        if args.coins:
            # Steam build 251797 at 144 Hz, Rookie. Pad has an extra
            # half-second gate before the same wind-up begins.
            for device, key, hold, retail in (("keyboard", "G", 0.5, 702),
                                              ("pad", "leftstick", 1.0, 702),
                                              ("keyboard", "G", 2.0, 1330),
                                              ("pad", "leftstick", 2.0, 1330)):
                release, speed, distance = check_throw(*session, 30, device, key, hold, "coin")
                if abs(distance - retail) > 0.06 * retail:
                    raise SystemExit(f"M05 {key} held {hold}s missed Steam range {retail}")
                for rate in rates:
                    when, velocity, travel = check_throw(*session, rate, device, key, hold, "coin")
                    if (abs(when - release) > 2 / 30 or abs(velocity - speed) > 0.05 * speed
                            or abs(travel - retail) > 0.06 * retail):
                        raise SystemExit(f"M05 coin throw diverged at {rate} fps for {key} held {hold}s")
            return
        if args.handling:
            direction, release, distance = check_handling(*session, 30)
            for rate in rates:
                other, when, travel = check_handling(*session, rate)
                angle = math.degrees(2 * math.asin(min(1, math.dist(direction, other) / 2)))
                if angle > 0.03 or abs(when - release) > 2 / 30 or abs(distance - travel) > 0.05 * distance:
                    raise SystemExit(f"M05 handling diverged at {rate} fps, angle difference {angle:.4f} degrees")
            return
        if args.blast:
            for seed in args.seed or [47]:
                reference = check_blast(*session, 30, seed)
                for rate in rates:
                    path = check_blast(*session, rate, seed)
                    gap = max(math.dist(a, b) for a, b in zip(reference, path))
                    print(f"M05 blast seed {seed}, {rate} fps, maximum separation {gap:.3f}", flush=True)
                    if gap > 1:
                        raise SystemExit(f"M05 blast diverged at {rate} fps for seed {seed}")
            return
        if args.fall:
            for seed in args.seed or [47]:
                start, reference = check_fall(*session, 30, seed)
                for rate in rates:
                    observed, path = check_fall(*session, rate, seed)
                    gap = max(math.dist(a, b) for a, b in zip(reference, path))
                    print(f"Start difference {(observed - start) / 30:+.3f}s, maximum fall separation {gap:.3f}")
                    if observed != start or gap > 1:
                        raise SystemExit(f"M02 fall diverged at {rate} fps for seed {seed}")
            return
        if args.requiem:
            reference = check_requiem(*session, 30)
            for rate in rates:
                observed = check_requiem(*session, rate)
                if max(abs(a - b) for a, b in zip(reference, observed)) > 2:
                    raise SystemExit(f"Requiem clock drifted at {rate} fps")
            return
        if args.draw:
            reference = check_draw(*session, 30)
            for rate in rates:
                observed = check_draw(*session, rate)
                # The event must fall inside both observed frame intervals,
                # allowing one game clock tick of quantization.
                for event, low, high in zip(("draw", "holster"), reference, observed):
                    if high < low - 1 / 30 - 1 / 1024 or high > low + 1 / rate + 1 / 1024:
                        raise SystemExit(f"MP7 {event} timing changed at {rate} fps")
            return
        if args.motion:
            reference, reference_speed = check_motion(*session, 30)
            for rate in rates:
                distance, speed = check_motion(*session, rate)
                # Allow one tick of travel over a second and two clock ticks
                # of rounding when measuring a partial second.
                if (abs(distance - reference) > reference_speed / 1024 or
                        abs(speed - reference_speed) > reference_speed * 4 / 1024):
                    raise SystemExit(f"Player speed changed at {rate} fps")
            return

        def run(rate, seed):
            return replay(args.executable.resolve(), args.data.resolve(), Path(directory), rate, seed, args.idle)

        for seed in args.seed or ((47, 153) if args.idle else (23, 47, 8)):
            low, path30 = run(30, seed)
            for rate in rates:
                high, path = run(rate, seed)
                # A room transfer can take one tick. For uneven intervals also
                # allow input and observation to land on adjacent frames.
                tolerance = 3 if rate % 30 else 1
                if (low.keys() != high.keys() or path30.keys() != path.keys()
                        or any(abs(round(low[k] * 30) - round(high[k] * 30)) > tolerance for k in low)):
                    raise SystemExit(f"Mission timing diverged for seed {seed} at {rate} fps")
                for name in path30[1 / 30]:
                    gap, when = max((math.dist(path30[t][name], path[t][name]), t) for t in path30)
                    print(f"{name} maximum opening separation {gap:.1f} units at {when:.3f}s", flush=True)
                    limit = 50
                    if name == "Witness":
                        limit = 20 if rate % 30 else 1
                    if gap > limit:
                        raise SystemExit(f"{name} left the opening route for seed {seed} at {rate} fps")


if __name__ == "__main__":
    main()
