"""Check delayed pistol pickups when another weapon arrives during the animation (#42)."""

import argparse
from pathlib import Path
import tempfile

from mission_timing_test import mission_session


PISTOL = "Gun_HKusp_01"
AMMO = "Ammo_45ACP_01"


def check(executable, data, fps, incoming):
    with tempfile.TemporaryDirectory(prefix="obm-pickup-") as directory, mission_session(
        executable, data, Path(directory), fps, 47, "M05", audio=False
    ) as (request, lua):
        request(f"/step?frames={2 * fps}")
        ref, = lua(f'local p=obm.world.player() return obm.world.spawn_item("{PISTOL}", '
                   'p.x+35*p.fx, p.y+10, p.z+35*p.fz)')
        request(f"/step?frames={fps // 2}")
        actions, = lua("return obm.player.actions()")
        index = next(a["index"] for a in actions if a["action"] == "pickup" and a["ref"] == ref)
        if lua(f"return obm.player.do_action({index})") != [True]:
            raise RuntimeError("Could not start the pistol pickup")
        request("/step?frames=2")
        # Model the inventory change from a disarm without depending on guard AI.
        if incoming and lua(f'return obm.player.give_item("{incoming}")') != [True]:
            raise RuntimeError("Could not queue the second weapon")
        request(f"/step?frames={2 * fps}")
        items, = lua("return obm.player.inventory()")
        pistols = [i["ref"] for i in items if i["template"] == PISTOL]
        rounds = sum(i["quantity"] for i in items if i["template"] == AMMO)
        if incoming and not any(i["template"] == incoming for i in items):
            raise RuntimeError(f"Missing second weapon {incoming}")
        if incoming == PISTOL:
            if len(pistols) != 1 or ref in pistols or rounds != 12:
                raise RuntimeError(f"Expected one retained pistol and 12 spare rounds, got {pistols=} {rounds=}")
        elif pistols != [ref]:
            raise RuntimeError(f"Expected to pick up pistol {ref}, got {pistols}")
        print(f"{fps} fps, incoming {incoming}, {pistols=}, {rounds=}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("data", type=Path, help="PC install, Steam ZIP or Xbox 360 ISO")
    args = parser.parse_args()
    for rate, weapon in ((60, PISTOL), (30, PISTOL), (144, PISTOL), (60, None), (60, "Gun_HKusp_Silenced_01")):
        check(args.executable.resolve(), args.data.resolve(), rate, weapon)
