"""Reproduce the windowed Quick Play weapon combinations from issue #25.

Run with a desktop executable and a PC installation, Steam archive or Xbox ISO.
Use --repeat 10 to exercise intermittent startup failures on the affected GPU.
"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
# The screenshot shows six Silverballer upgrades but does not identify them.
# Use a compatible selection and all eight mutually compatible equipment items.
PISTOL = "200010080c10"
EQUIPMENT = "773"
M4 = "2300500a0c04"  # Launcher "all upgrades" after resolving exclusions.
CASES = (
    ("M01", 23, "Ammo_Rifle_01"),
    ("M02", 23, "Ammo_Rifle_01"),
    ("M02", 6, "Ammo_Custom_AssaultRifle_01"),
)
# Missions can put a large gun in storage. Its ammunition stays with 47.
PROBE = """
local frames = 0
obm.on("frame", function()
    local player = obm.world.player()
    if not player or not player.alive then return end
    frames = frames + 1
    if frames ~= 100 then return end
    local items = {}
    for _, item in ipairs(obm.player.inventory()) do
        items[#items + 1] = item.template
    end
    obm.log("loadout inventory " .. table.concat(items, ","))
end)
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("install", type=Path)
    parser.add_argument("--repeat", type=int, default=1)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    with tempfile.TemporaryDirectory(prefix="obm-loadout-") as directory:
        mod = Path(directory) / "mods" / "loadout_check"
        (mod / "scripts").mkdir(parents=True)
        manifest = {"schema_version": 1, "id": "test.loadout", "name": "Loadout check", "version": "1.0.0"}
        (mod / "mod.json").write_text(json.dumps(manifest), encoding="utf-8")
        (mod / "scripts/main.lua").write_text(PROBE, encoding="utf-8")
        env = dict(os.environ, OPENBLOOD_BUILTIN_MODS_DIR=str(ROOT / "port/builtin_mods"),
                   OPENBLOOD_LAUNCHER_PLAY="quick", OPENBLOOD_LAUNCHER_FRAMES="100",
                   OPENBLOOD_NO_CRASH_DIALOG="1")
        for attempt in range(args.repeat):
            for mission, weapon, ammo in CASES:
                env["OPENBLOOD_LAUNCHER_MISSION"] = mission
                loadout = f"v2,2,35,{weapon},{PISTOL},0,0,{M4 if weapon == 6 else '0'},0,{EQUIPMENT}"
                command = [args.executable.resolve(), "--user-dir", directory, "--pc-install", args.install.resolve(),
                           "--launcher", "missions", "--window-mode", "windowed", "--width", "1280", "--height", "720",
                           "--no-movies", "--skip-intros", "--frames", "325", "--enable-mod", "test.loadout",
                           "--set", f"launcher.loadouts.1={loadout}"]
                print(f"Run {attempt + 1}, {mission}, {loadout}", flush=True)
                result = subprocess.run(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        text=True, errors="replace", timeout=90)
                log = result.stdout
                inventory = next((line.split("loadout inventory ", 1)[1].split(",")
                                  for line in log.splitlines() if "loadout inventory " in line), [])
                expected = {"Custom_Pistol", "SMG_RugerMP9_01", "Equip_Adrenaline_01", ammo}
                if (result.returncode or f"quick play: {mission} " not in log or f"loadout {loadout}" not in log
                        or not expected.issubset(inventory)):
                    raise SystemExit(f"Quick Play failed ({result.returncode})\n{log}")


if __name__ == "__main__":
    main()
