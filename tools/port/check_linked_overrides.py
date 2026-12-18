"""Check that each weak game symbol has a strong definition in its intended port unit."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def definitions(path):
    apple = sys.platform == "darwin"
    cmd = ["nm", "-gm"] if apple else ["nm", "-g", "--defined-only"]
    for line in subprocess.check_output([*cmd, str(path)], text=True).splitlines():
        if apple:
            if " external " not in line or "(undefined)" in line:
                continue
            yield line.split()[-1].removeprefix("_"), "weak" in line.split()
        else:
            fields = line.split()
            if len(fields) == 3:
                yield fields[2], fields[1] in ("V", "W")


def check(build):
    units = json.loads((ROOT / "port/overrides.json").read_text())["units"]
    objects = list((build / "CMakeFiles").glob("openblood_*.dir/**/*.cpp.o"))
    by_name = defaultdict(list)
    for obj in objects:
        by_name[obj.name].append(obj)

    def unit(path, game):
        suffix = path.split("/", 1)[1] + ".o"
        prefix = "openblood_game.dir" if game else "openblood_platform.dir"
        patched = (build / "patched" / suffix[:-2]).exists()
        matches = [obj for obj in by_name[Path(suffix).name]
                   if prefix in obj.parts and str(obj).endswith("/" + suffix)
                   and (not game or ("patched" in obj.parts) == patched)]
        if len(matches) != 1:
            raise ValueError(f"{path}: expected one object, found {matches}")
        return matches[0]

    replacements = {}
    failed = []
    for target in ("openblood_xbox", "openblood_world"):
        helper = [obj for obj in objects if f"{target}.dir" in obj.parts]
        if not helper:
            raise ValueError(f"{target}: missing objects")
        undefined = subprocess.check_output(["nm", "-u", *helper], text=True)
        for line in undefined.splitlines():
            if line.strip() and line.split()[-1].lstrip("_") in {"Znwm", "Znam", "ZdlPv", "ZdaPv", "ZdlPvm", "ZdaPvm"}:
                failed.append(f"{target}: references game allocator {line.strip()}")
    for path, entries in units.items():
        symbols = [name for name, weak in definitions(unit(path, True)) if weak]
        names = subprocess.check_output(["c++filt"], input="\n".join(symbols) + "\n", text=True).splitlines()
        for name, entry in entries.items():
            dest = entry["port"]
            if dest not in replacements:
                replacements[dest] = {symbol for symbol, weak in definitions(unit(dest, False)) if not weak}
            base = name.split("#")[0]
            matches = {symbol for symbol, label in zip(symbols, names) if label.split("(")[0] == base}
            count = sum(key.split("#")[0] == base for key in entries)
            if len(matches & replacements[dest]) < count:
                failed.append(f"{path}: no weak/strong symbol pair for {name} in {dest}")
    if failed:
        sys.exit("\n".join(failed))
    print(f"Verified {sum(map(len, units.values()))} port replacements")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    check(parser.parse_args().build)
