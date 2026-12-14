"""Headless Blender worker for local, reference-only Asset Browser files."""
import array
import json
from pathlib import Path
import re
import struct
import sys
import tempfile
import uuid

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from tools.port.editor import missions, preview_bank, thumbnail
from tools.port.scene.pc_source import PcInstall

VERSION = 1
CATEGORIES = {
    "Furniture": "chair|table|desk|couch|sofa|stool|bed|bench|cabinet|shelf|shelves|wardrobe|cupboard|bookcase",
    "Vehicles": "vehicle|sedan|limo|car_|truck|taxi|bike|van_|boat|helicopter|ambulance|bus_",
    "Plants": "tree|bush|plant|flower|hedge|grass|palm|ivy|branch|leaf|leaves",
    "Lighting": "lamp|chandelier|light|candle|lantern|sconce",
    "Architecture": "wall|roof|floor|ceil|window|door|building|stairs|column|pillar|fence|gate|rail|bridge|arch_",
    "Decor": "painting|picture|vase|curtain|rug|carpet|poster|frame|sculpture|statue|mirror|sign",
    "Kitchen": "kitchen|glass|bottle|food|plate|fork|spoon|pan_|pot_|cup_|bowl|cake",
    "Storage": "barrel|box|crate|suitcase|basket|trash|bin_|bag_|container",
    "Electronics": "computer|phone|monitor|television|radio|speaker|tv_|screen|camera",
}


def category(kind, name):
    if kind != "prop":
        return {"actor": "Characters", "pickup": "Pickups", "outfit": "Outfits"}[kind]
    group = next((title for title, pattern in CATEGORIES.items() if re.search(pattern, name, re.I)), "Other")
    return "Props/" + group


def catalog_id(path):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "openblood:library/" + path))


def catalogs(folder):
    paths = set()
    for code, info in missions.MISSIONS.items():
        for group in ["Characters", "Pickups", "Outfits", "Props/Other", *("Props/" + k for k in CATEGORIES)]:
            paths.update(("Props", group, f"{group}/{code} - {info['title']}"))
    rows = ["VERSION 1"] + [f"{catalog_id(p)}:{p}:{p.split('/')[-1]}" for p in sorted(paths)]
    (folder / "blender_assets.cats.txt").write_text("\n".join(rows) + "\n", encoding="utf-8")


def build(folder, install, code):
    title = missions.MISSIONS[code]["title"]
    bank = preview_bank.bank(install, code)
    # This shared placeholder is replaced after append. No original meshes
    # or textures are written into the browser library.
    proxy = bpy.data.meshes.new("OBM reference")
    proxy.from_pydata([(-.1,-.1,0),(.1,-.1,0),(.1,.1,0),(-.1,.1,0),(0,0,.2)], [],
                      [(3,2,1,0),(0,1,4),(1,2,4),(2,3,4),(3,0,4)])
    proxy.update()
    images, assets, seen, counts = {}, set(), set(), {}
    skipped = 0
    for number, (kind, name) in bank.names.items():
        key = (kind, bank.models[number] if kind in ("prop", "actor") else name)
        if key in seen:
            continue
        seen.add(key)
        try:
            parts = bank.geometry(number)
            for tid, *_ in parts:
                if tid and tid not in images:
                    images[tid] = bank.image(tid, 128)
            size = 160 if kind in ("actor", "outfit") else 112
            rgba = thumbnail.thumbnail_rgba(parts, images, size, size)
            if not any(rgba[3::4]):
                continue
        except (ValueError, KeyError, IndexError, TypeError, ArithmeticError, struct.error) as error:
            skipped += 1
            if not str(error).startswith("No visible model"):
                print(code, number, name, str(error), flush=True)
            continue
        short = name.split("!")[-1] or name
        label = re.sub(r"(?<=[a-z])(?=[A-Z])", " ", short.replace("_", " ")).strip()
        obj = bpy.data.objects.new(f"{label[:48]} [{code}]", proxy)
        obj["obm_source"], obj["obm_geom"] = code, number
        obj["obm_resource"], obj["obm_kind"] = name, kind
        obj["obm_library_drop"] = VERSION
        if kind == "prop":
            obj["obm_asset"], obj["obm_solid"] = name, True
        obj.asset_mark()
        meta = obj.asset_data
        group = category(kind, name)
        meta.catalog_id = catalog_id(f"{group}/{code} - {title}")
        meta.description = f"{title} / {name} (#{number})"
        for tag in [code, title, group.split("/")[-1], short[:60]]:
            meta.tags.new(tag, skip_if_exists=True)
        preview = obj.preview_ensure()
        preview.image_size = (size, size)
        stride = size * 4
        preview.image_pixels = array.array("i", b"".join(rgba[i:i+stride] for i in range(len(rgba)-stride, -1, -stride)))
        assets.add(obj)
        counts[kind] = counts.get(kind, 0) + 1
    if not assets:
        raise RuntimeError(f"No visible assets for {code}")
    with tempfile.TemporaryDirectory(dir=folder.parent) as scratch:
        path = Path(scratch) / f"{code}.blend"
        bpy.data.libraries.write(str(path), assets, fake_user=True, compress=True)
        path.replace(folder / path.name)
    print(code, counts, "skipped", skipped, flush=True)
    (folder / (code + ".json")).write_text(json.dumps(counts), encoding="utf-8")


if __name__ == "__main__":
    root, exe, target, mission = sys.argv[sys.argv.index("--") + 1:]
    folder = Path(target)
    folder.mkdir(parents=True, exist_ok=True)
    if mission == "catalogs":
        catalogs(folder)
    else:
        build(folder, PcInstall(Path(root), Path(exe)), mission)
