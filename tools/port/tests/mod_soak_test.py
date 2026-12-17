"""Run a deterministic gameplay soak across full Lua reloads and scene changes."""
import argparse
import os
import re
from pathlib import Path
import subprocess
import tempfile

from mod_runtime_test import PORT, package

DRIVER = """
local state=obm.storage.read("state") or {seconds=0,cycles=0}
obm.on("mission_ready",function(scene)
    local expected=math.floor(state.cycles/5)%2==0 and "M03_Main" or "M04_Main"
    assert(scene:lower()==expected:lower(),"unexpected soak scene "..scene)
    local elapsed,done=0,false
    obm.time.set_scale(4,false)
    obm.on("frame",function(dt)
        if done then return end
        elapsed=elapsed+dt
        if elapsed<interval and state.seconds+elapsed<duration then return end
        done=true
        state.seconds=state.seconds+elapsed
        state.cycles=state.cycles+1
        assert(obm.storage.write("state",state))
        obm.log("SOAK",state.cycles,scene,state.seconds,obm.dev.frame())
        if state.seconds>=duration then
            obm.log("SOAK PASSED",state.seconds)
            obm.dev.quit()
        elseif state.cycles%5==0 then
            local nextScene=state.cycles%10==0 and "M03" or "M04"
            obm.scene.load(nextScene.."/"..nextScene.."_Main")
        else
            assert(obm.mods.reload())
        end
    end,{scope="scene"})
end)
"""


def run(executable, seconds, interval):
    with tempfile.TemporaryDirectory(prefix="lua-soak-") as directory:
        root = Path(directory)
        package(root / "mods", "test.soak",
                f"local duration,interval={seconds},{interval}\n" + DRIVER)
        env = {k: v for k, v in os.environ.items() if not k.startswith("OPENBLOOD_")}
        env.update(SDL_AUDIO_DRIVER="dummy", OPENBLOOD_NO_CRASH_DIALOG="1",
                   OPENBLOOD_USER_DIR=directory, OPENBLOOD_MODS_DIR=str(PORT / "mods/examples"),
                   OPENBLOOD_BUILTIN_MODS_DIR=str(PORT / "builtin_mods"),
                   OPENBLOOD_BUNDLED_MODS_DIR=str(PORT / "bundled_mods"))
        startup = None
        if os.name == "nt":
            startup = subprocess.STARTUPINFO()
            startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            startup.wShowWindow = subprocess.SW_HIDE
        args = [executable.resolve(), "--play", "--skip-intros", "--no-movies", "--mission", "M03",
                "--profile", "LuaSoak", "--create-profile", "--only-mods", "--enable-mod",
                "test.soak,openblood.return_route,openblood.speedrun_hud", "--width", "480",
                "--height", "270", "--window-mode", "windowed", "--fps", "30",
                "--vsync", "off", "--deterministic", "--frames", str(seconds * 60 + 3000)]
        result = subprocess.run(args, cwd=root, env=env, startupinfo=startup,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                timeout=seconds * 2 + 120)
        output = result.stdout.decode(errors="replace")
        if (root / "log.txt").exists():
            output += (root / "log.txt").read_text(encoding="utf-8", errors="replace")
        if result.returncode or "SOAK PASSED" not in output or "stack traceback:" in output:
            raise RuntimeError(f"Soak failed ({result.returncode})\n{output[-3500:]}")
        records = {}
        for match in re.finditer(r"SOAK (\d+) (\w+) ([\d.]+) (\d+)", output):
            records[int(match[1])] = (match[2], float(match[3]), int(match[4]))
        previous = frames = 0
        for cycle in range(1, len(records) + 1):
            scene, elapsed, frame = records[cycle]
            expected = "m04_main" if (cycle - 1) // 5 % 2 else "m03_main"
            if scene.lower() != expected or elapsed <= previous or frame <= frames:
                raise RuntimeError(f"Invalid soak progress at cycle {cycle}, {records[cycle]}")
            previous, frames = elapsed, frame
        if previous < seconds:
            raise RuntimeError(f"Soak ended after {previous} game seconds")
        changes = (len(records) - 1) // 5
        reloads = len(records) - 1 - changes
        print(f"Soak passed after {frames} frames ({previous:.2f} game seconds), "
              f"{reloads} reloads and {changes} scene changes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--seconds", type=int, default=7200, help="Simulated gameplay seconds")
    parser.add_argument("--interval", type=int, default=120, help="Seconds between reloads")
    options = parser.parse_args()
    if min(options.seconds, options.interval) < 1:
        parser.error("seconds and interval must be positive")
    run(options.executable, options.seconds, options.interval)
