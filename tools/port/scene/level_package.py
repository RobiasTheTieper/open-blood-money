"""Share a source-only .obmlevel and compile it into a private, content-addressed cache."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import ntpath
import os
import re
from pathlib import Path, PurePosixPath, PureWindowsPath
import shutil
import subprocess
import sys
import tempfile
import traceback
import zipfile

ROOT = Path(sys._MEIPASS) if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
if getattr(sys, "frozen", False):
    from tools.port.scene import prp_schema
    prp_schema.load_compiled(ROOT / "schema.json")
from tools.port.scene import build_level
from tools.port.scene.pc_source import PcInstall

LIMIT = 512 * 1024 * 1024
ASSETS = {".glb", ".png", ".wav", ".lua", ".json"}


def _reserved_windows_name(name):
    if hasattr(ntpath, "isreserved"):
        return ntpath.isreserved(name)
    return PureWindowsPath(name).is_reserved()  # Python before 3.13


def validate_path(name):
    parts = name.split("/")
    if (not name or "\\" in name or ":" in name or any(
            p in ("", ".", "..") or p.endswith((" ", ".")) or p.lower() in ("raw", "build")
            or _reserved_windows_name(p) for p in parts)
            or (name != "mod.json" and (parts[0] != "levels" or PurePosixPath(name).suffix.lower() not in ASSETS))):
        raise ValueError(f"Invalid source package member {name!r}")


def dependencies(root):
    """Collect game-side requirements without reading or distributing a game archive."""
    manifest, levels = build_level.load_mod(root)
    _check_mod_id(manifest["id"])
    if len(levels) != len(manifest["levels"]) or len(levels) > 8:
        raise ValueError("A source package can contain up to eight recipe levels")
    scenes, props = set(), set()
    ids, codes = set(), set()
    for _, recipe, folder in levels:
        if recipe["id"].lower() in ids or recipe["scene_code"] in codes:
            raise ValueError("Duplicate level id or scene code")
        ids.add(recipe["id"].lower())
        codes.add(recipe["scene_code"])
        base = build_level.load_base(recipe["base"])
        scenes.update(spec["archive"] for spec in (base["base"], *base.get("front_end", {}).values()))
        for item in recipe.get("assets", []):
            from tools.port.editor.missions import archive_for
            scenes.add(archive_for(item["mission"]))
            props.add((item["mission"], item["name"]))
        for relative in (recipe["model"], recipe["mission"]["script"]):
            build_level.level_file(folder, relative)
    return dict(mod=manifest["id"], levels=sorted(ids), scenes=sorted(scenes), props=sorted(props))


def sources(root):
    root = Path(root)
    dependencies(root)
    seen = set()
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Links cannot be packaged: {path}")
        if path.is_file():
            name = path.relative_to(root).as_posix()
            validate_path(name)
            if name.casefold() in seen:
                raise ValueError(f"Duplicate package member {name}")
            seen.add(name.casefold())
            yield name, path


def pack(root, output):
    files = list(sources(root))
    if len(files) > 4096 or sum(p.stat().st_size for _, p in files) > LIMIT:
        raise ValueError("Source package exceeds 4096 files or 512 MiB")
    with zipfile.ZipFile(output, "x") as archive:
        for name, path in files:
            info = zipfile.ZipInfo(name)
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, path.read_bytes())


@contextmanager
def unpack(package):
    with tempfile.TemporaryDirectory(prefix="obm-source-") as tmp:
        root = Path(tmp)
        with zipfile.ZipFile(package) as archive:
            entries = archive.infolist()
            if len(entries) > 4096 or sum(i.file_size for i in entries) > LIMIT:
                raise ValueError("Source package exceeds 4096 files or 512 MiB")
            seen = set()
            for item in entries:
                validate_path(item.filename)
                key = item.filename.casefold()
                if key in seen:
                    raise ValueError(f"Duplicate package member {item.filename}")
                seen.add(key)
                path = root / item.filename
                path.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(item) as src, path.open("xb") as dest:
                    shutil.copyfileobj(src, dest)
        dependencies(root)
        yield root


def digest(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def cache_key(root, source):
    files = list(sources(root))
    tools = ROOT / "tools" / "port"
    if getattr(sys, "frozen", False):
        files.append(("compiler", Path(sys.executable)))
    else:
        from tools.port.scene import prp_schema
        files.append(("properties", prp_schema.PROPERTIES_SOURCE))
    for folder in (tools, tools / "scene", tools / "editor"):
        files.extend(("builder/" + str(p.relative_to(tools)), p) for p in sorted(folder.glob("*.py")))
    inputs = set()
    for _, recipe, _ in build_level.load_mod(root)[1]:
        base = build_level.load_base(recipe["base"])
        files.append(("preset/" + recipe["base"], build_level.BASES / (recipe["base"] + ".json")))
        if isinstance(source, PcInstall):
            for spec in (base["base"], *base.get("front_end", {}).values()):
                inputs.update(source.inputs(spec))
            for prop in recipe.get("assets", []):
                from tools.port.editor.missions import archive_for
                inputs.add(source.archive(archive_for(prop["mission"])))
    if isinstance(source, PcInstall):
        files.append(("converter", source.converter))
        files.extend(("steam/" + p.relative_to(source.root).as_posix(), p) for p in sorted(inputs))
    else:
        files.append(("disc", source))
    return hashlib.sha256(json.dumps([(name, digest(p)) for name, p in files]).encode()).hexdigest()


def cached_build(root, source, cache, log):
    key = cache_key(root, source)
    cache = Path(cache)
    cache.mkdir(parents=True, exist_ok=True)
    target = cache / key
    if target.exists():
        try:
            entries = json.loads((target / "checksums.json").read_bytes())
            if "mod.json" in entries and all((target / name).is_file() and digest(target / name) == value
                                            for name, value in entries.items()):
                log.append(f"Reused level cache {key}")
                return target
        except (OSError, ValueError):
            pass
        # Preserve corrupt cache contents for diagnosis and rebuild from source.
        damaged = Path(tempfile.mkdtemp(dir=cache, prefix=".damaged-"))
        target.rename(damaged / key)
    with tempfile.TemporaryDirectory(dir=cache, prefix=".building-") as tmp:
        staging = Path(tmp) / "compiled"
        build_level.build(root, source, staging, log)
        for path in (staging / "raw").rglob("*"):
            if path.is_file() and path.stat().st_size > 256 << 20:
                raise ValueError(f"{path.name} exceeds the port's 256 MiB file limit. Reduce texture quality.")
        manifest = json.loads((staging / "mod.json").read_bytes())
        for entry in manifest["levels"]:
            entry.pop("recipe", None)
        (staging / "mod.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        entries = {p.relative_to(staging).as_posix(): digest(p) for p in staging.rglob("*")
                   if p.is_file() and p.relative_to(staging).parts[0] != "build"}
        (staging / "checksums.json").write_text(json.dumps(entries), encoding="utf-8")
        try:
            staging.rename(target)
        except OSError:
            if not (target / "mod.json").is_file():
                raise
    log.append(f"Built level cache {key}")
    return target


def _check_mod_id(ident):
    if not re.fullmatch(r"[a-z0-9][a-z0-9._-]{0,62}", ident) or ".." in ident or ident.endswith("."):
        raise ValueError(f"Invalid mod id {ident!r}")


def install(compiled, mods):
    """Publish a complete folder, without replacing an existing user mod."""
    manifest = json.loads((compiled / "mod.json").read_bytes())
    ident = manifest["id"]
    _check_mod_id(ident)
    mods.mkdir(parents=True, exist_ok=True)
    target = mods / ("level-" + ident)
    if target.exists():
        marker = target / ".obm-build"
        if marker.is_file() and marker.read_text() == compiled.name:
            return
        raise FileExistsError(f"An earlier copy exists at {target}. Move it out of the mods folder first.")
    with tempfile.TemporaryDirectory(dir=mods, prefix=".import-") as tmp:
        staging = Path(tmp) / "level"
        shutil.copytree(compiled, staging, ignore=shutil.ignore_patterns("build", "checksums.json"))
        (staging / ".obm-build").write_text(compiled.name)
        staging.rename(target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    export = commands.add_parser("pack")
    export.add_argument("folder", type=Path)
    export.add_argument("output", type=Path)
    inspect = commands.add_parser("inspect")
    inspect.add_argument("package", type=Path)
    play = commands.add_parser("play")
    play.add_argument("package", type=Path)
    play.add_argument("--game-exe", type=Path, required=True)
    src = play.add_mutually_exclusive_group(required=True)
    src.add_argument("--iso", type=Path)
    src.add_argument("--pc-install", type=Path)
    play.add_argument("--user-dir", type=Path, default=Path.home() / ".openblood-levels")
    play.add_argument("--build-only", action="store_true")
    play.add_argument("--install-to", type=Path, help="Install into a mods folder without launching")
    args = parser.parse_args()
    if args.action == "pack":
        pack(args.folder, args.output)
        return
    if args.action == "inspect":
        with unpack(args.package) as root:
            print(json.dumps(dependencies(root), indent=2))
        return
    exe = args.game_exe.resolve()
    data = PcInstall(args.pc_install.resolve(), exe) if args.pc_install else args.iso.resolve()
    user = args.user_dir.resolve()
    log = []
    cache = user / "level_cache"
    try:
        with unpack(args.package) as root:
            compiled = cached_build(root, data, cache, log)
        print(log[-1], compiled, flush=True)
        if args.install_to:
            install(compiled, args.install_to)
            return
    except Exception:
        cache.mkdir(parents=True, exist_ok=True)
        (cache / "last-error.txt").write_text("\n".join(log) + "\n" + traceback.format_exc(), encoding="utf-8")
        raise
    if args.build_only:
        return
    manifest = json.loads((compiled / "mod.json").read_bytes())
    profile = user / "play" / compiled.name
    mods = profile / "mods"
    install(compiled, mods)
    config = profile / "obm.config.json"
    if not config.exists():
        game = {"pc_install": str(data), "version": "pc"} if args.pc_install else {"version": "pc"}
        config.write_text(json.dumps({"game": game}), encoding="utf-8")
    # The game already scans <user>/mods. A second search path would
    # register the package twice and report a duplicate mod id.
    env = dict(os.environ, OPENBLOOD_USER_DIR=str(profile), OPENBLOOD_MODS_DIR="",
               OPENBLOOD_ENABLE_MOD=manifest["id"], OPENBLOOD_ONLY_MODS="1", OPENBLOOD_LAUNCHER_PLAY="quick",
               OPENBLOOD_LAUNCHER_MISSION="13", OPENBLOOD_NO_MOVIES="1")
    return subprocess.call([str(exe)], cwd=exe.parent, env=env)


if __name__ == "__main__":
    sys.exit(main())
