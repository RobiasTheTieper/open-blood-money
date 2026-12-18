"""Replay the A New Life hedge burst at 30 and 120 fps using local game data."""

import argparse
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
    end
end
return alert, moving, safe, positions
"""


def replay(executable, data, directory, fps, seed):
    config = {"schema_version": 1, "game": {"version": "pc", "fast_loads": True},
              "launcher": {"defaults_chosen": True, "loadout_slot": 1,
                           "loadouts": ["v2,2,5,0,0,0,0,0,0,0", "", "", "", ""]}}
    (directory / "obm.config.json").write_text(json.dumps(config))
    args = [executable, "--play", "--skip-intros", "--mission", "M05", "--no-movies",
            "--window-mode", "windowed", "--width", "512", "--height", "288",
            "--user-dir", directory, "--pc-install", data, "--difficulty", "0",
            "--fps", str(fps), "--debug-server", "0", "--deterministic"]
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

    with log.open("w") as stream:
        process = subprocess.Popen(args, stdout=stream, stderr=subprocess.STDOUT,
                                   env=dict(os.environ, OPENBLOOD_DETERMINISTIC_AUDIO="1"))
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
        events = {
            round(fps * 0.8): 'for _, a in ipairs(obm.player.inventory()) do '
                              'if a.class == "smg" then return obm.player.equip(a.ref) end end return false',
            round(fps * 1.45): 'return obm.player.aim_at(-3850,45,-1940)',
        }
        for shot in range(5):
            events[round(fps * (1.8 + shot / 4))] = "return obm.player.fire()"
        events[round(fps * 3.4)] = "return obm.player.weapon_state().magazine == 20"
        milestones, path = {}, {}
        previous = 0
        # Sample only at times common to both rates. Round inputs to the nearest frame.
        samples = set(range(fps // 30, fps * 24 + 1, fps // 30))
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
                    path[frame / fps] = positions
                for name, seen in zip(("alert", "movement", "panic room"), flags):
                    if seen:
                        milestones.setdefault(name, frame / fps)
                if len(milestones) == 3:
                    break
        print(f"{seed=} {fps=} {milestones}", flush=True)
        return milestones, path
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("data", type=Path, help="PC install, Steam ZIP or Xbox 360 ISO")
    parser.add_argument("--seed", action="append", type=int, choices=(23, 47))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="mission-timing-") as directory:
        for seed in args.seed or (23, 47):
            (low, path30), (high, path120) = [
                replay(args.executable.resolve(), args.data.resolve(), Path(directory), rate, seed)
                for rate in (30, 120)
            ]
            # A room transfer can be reported on the following simulation step.
            if (len(low) != 3 or len(high) != 3 or path30.keys() != path120.keys()
                    or any(abs(round(low[k] * 30) - round(high[k] * 30)) > 1 for k in low)):
                raise SystemExit(f"Mission timing diverged for seed {seed}")
            for name in path30[1 / 30]:
                gap, when = max((math.dist(path30[t][name], path120[t][name]), t) for t in path30)
                print(f"{name} maximum opening separation {gap:.1f} units at {when:.3f}s", flush=True)
                # Allow small steering differences but catch route changes.
                if gap > (1 if name == "Witness" else 50):
                    raise SystemExit(f"{name} left the opening route for seed {seed}")


if __name__ == "__main__":
    main()
