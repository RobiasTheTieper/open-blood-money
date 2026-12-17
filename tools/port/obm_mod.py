"""Create, inspect and exercise Open Blood Money mods without an installed game."""
import argparse
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
PORT = ROOT / "port"
SDK = PORT / "modsdk"
MODULES = PORT / "engine/mods/_sdl/lua"
IGNORE = {".git", ".idea", ".vscode", "__pycache__", ".DS_Store", "Thumbs.db"}
ORDER = ("dependencies", "optional_dependencies", "load_before", "load_after", "conflicts")


def valid_id(name):
    return (isinstance(name, str) and re.fullmatch(r"[a-z0-9][a-z0-9_.-]{0,62}", name)
            and ".." not in name and not name.endswith("."))


def create(folder, name, template):
    if not valid_id(name):
        raise ValueError(f"invalid mod id {name!r}")
    folder.mkdir(parents=True, exist_ok=False)
    (folder / "scripts").mkdir()
    (folder / "tests").mkdir()
    manifest = {"id": name, "name": name, "entry": {"lua": "scripts/main.lua"}}
    (folder / "mod.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (folder / "scripts/main.lua").write_text((SDK / "templates" / (template + ".lua")).read_text(encoding="utf-8"),
                                              encoding="utf-8")
    (folder / "tests/smoke.lua").write_text(f'assert(obm.mods.current() == "{name}")\n', encoding="utf-8")
    settings = {**json.loads((ROOT / ".luarc.json").read_text()), "workspace.library": [str(SDK)]}
    editor = folder / ".vscode"
    editor.mkdir()
    script = str(Path(__file__).resolve())
    commands = [{"label": f"Mod {command}", "type": "process", "command": sys.executable,
                 "args": [script, command, "${workspaceFolder}"], "problemMatcher": []}
                for command in ("lint", "run", "test")]
    launch = {"name": "Debug mod test host", "type": "debugpy", "request": "launch",
              "program": script, "args": ["test", "${workspaceFolder}"], "console": "integratedTerminal"}
    for file, spec in [("tasks", {"version": "2.0.0", "tasks": commands}),
                       ("launch", {"version": "0.2.0", "configurations": [launch]})]:
        (editor / f"{file}.json").write_text(json.dumps(spec, indent=2) + "\n", encoding="utf-8")
    (folder / ".luarc.json").write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


def paths(root):
    if not root.is_dir():
        raise ValueError(f"expected a mod directory at {root}")
    seen = set()
    for path in sorted(root.rglob("*")):
        relative = path.relative_to(root)
        if any(part in IGNORE for part in relative.parts):
            continue
        if path.is_symlink():
            raise ValueError(f"package cannot include a symbolic link at {relative}")
        if path.is_file():
            key = relative.as_posix().lower()
            if key in seen:
                raise ValueError(f"duplicate package path {relative}")
            seen.add(key)
            yield relative.as_posix()


def manifest(root):
    text = (root / "mod.json").read_bytes()
    if len(text) > 1024 * 1024:
        raise ValueError("mod.json exceeds 1 MiB")
    obj = json.loads(text)
    if not isinstance(obj, dict) or not valid_id(obj.get("id")) or not isinstance(obj.get("name"), str) or not obj["name"]:
        raise ValueError("mod.json requires a valid id and name")
    return obj


def entry(data, files):
    item = data.get("entry", {})
    if isinstance(item, str):
        item = {"lua": item}
    if not isinstance(item, dict):
        raise ValueError("expected an entry object or script path")
    if "scripts/main.lua" in files and "lua" not in item:
        item = {**item, "lua": "scripts/main.lua"}
    return item


def dependencies(data, field):
    values = data.get(field, [])
    if not isinstance(values, list) or len(values) > 8:
        raise ValueError(f"{field} should contain at most eight ids")
    names = [v.get("id") if isinstance(v, dict) and field == "dependencies" else v for v in values]
    if not all(valid_id(v) for v in names) or len(set(names)) != len(names) or data["id"] in names:
        raise ValueError(f"invalid, repeated or self-referencing id in {field}")
    return names


def catalogue(roots):
    result = {}
    for folder in roots:
        for path in sorted(folder.glob("*/mod.json")):
            try:
                item = manifest(path.parent)
            except ValueError:
                continue
            result[item["id"]] = path.parent
    return result


def lua():
    local = ROOT / "build/port" / ("windows/obm-lua.exe" if os.name == "nt" else "linux/obm-lua")
    binary = os.environ.get("OBM_LUA") or (local if local.is_file() else None) or shutil.which("lua5.5") or shutil.which("lua5.4") or shutil.which("lua")
    if not binary:
        raise ValueError("build the obm-lua CMake target or set OBM_LUA to a standalone Lua executable")
    return binary


def validate(root, roots, lint=False):
    data = manifest(root)
    files = set(paths(root))
    entries = entry(data, files)
    required = []
    for field in ORDER:
        values = dependencies(data, field)
        if field == "dependencies":
            required.extend(values)
    if "library" in entries:
        required.append(entries["library"])
    for name in [entries.get("launcher"), entries.get("lua"), data.get("icon")]:
        if name is not None and (not isinstance(name, str) or name not in files):
            raise ValueError(f"missing package file {name!r}")
    libs = catalogue([PORT / "builtin_mods", PORT / "bundled_mods", root.parent, *roots])
    visiting, visited = set(), set()

    def visit(package):
        item = manifest(package)
        name = item["id"]
        if name in visiting:
            raise ValueError(f"circular dependency on {name}")
        if name in visited:
            return
        visiting.add(name)
        for dep in required if package == root else dependencies(item, "dependencies"):
            if not valid_id(dep) or dep not in libs:
                raise ValueError(f"missing dependency {dep!r} of {name}")
            visit(libs[dep])
        visiting.remove(name)
        visited.add(name)

    visit(root)
    scripts = sorted(p for p in files if p.endswith(".lua"))
    if scripts:
        command = 'for i=1,#arg do assert(loadfile(arg[i],"t")) end'
        subprocess.run([lua(), "-", *scripts], input=command, cwd=root, text=True, check=True)
    if lint:
        api = (SDK / "obm.lua").read_text(encoding="utf-8")
        declared = set(re.findall(r"^function (obm(?:\.\w+)+)\(", api, re.M)) | {"obm.log"}
        problems = []
        for script in scripts:
            for n, line in enumerate((root / script).read_text(encoding="utf-8").splitlines(), 1):
                line = line.split("--", 1)[0]
                for call in re.findall(r"\b(obm(?:\.\w+)+)\s*\(", line):
                    if call not in declared and not call.startswith("obm.api."):
                        problems.append(f"{script}:{n} unknown call {call}")
                for asset in re.findall(r"""obm\.(?:files\.(?:read|json)|assets\.preload)\(\s*["']([^"']+)["']\s*\)""", line):
                    if asset not in files:
                        problems.append(f"{script}:{n} missing {asset}")
        if problems:
            raise ValueError("\n".join(problems))
    return data, entries, files, libs


def package(root, dest, files):
    if dest.is_relative_to(root):
        raise ValueError("choose a zip destination outside the mod")
    with zipfile.ZipFile(dest, "x") as archive:
        for name in sorted(files):
            if name.startswith("tests/") or name == ".luarc.json":
                continue
            info = zipfile.ZipInfo(name)
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            archive.writestr(info, (root / name).read_bytes(), compress_type=zipfile.ZIP_DEFLATED)


def inspect(path):
    if path.is_dir():
        return manifest(path), sorted(paths(path))
    with zipfile.ZipFile(path) as archive:
        if archive.getinfo("mod.json").file_size > 1024 * 1024:
            raise ValueError("manifest is too large")
        names = archive.namelist()
        if any(PurePosixPath(n).is_absolute() or ".." in PurePosixPath(n).parts for n in names):
            raise ValueError("invalid archive path")
        return json.loads(archive.read("mod.json")), names


def doctor(roots):
    """Diagnose the selected set without executing code or extracting archives."""
    packages, assets, errors = {}, {}, []
    candidates = set()
    for root in roots:
        root = root.resolve()
        if root.is_file() or (root / "mod.json").is_file():
            candidates.add(root)
        elif root.is_dir():
            candidates.update(p for p in root.iterdir()
                              if (p / "mod.json").is_file() or p.suffix.lower() == ".zip")
        else:
            errors.append(f"missing directory {root}")
    if not candidates:
        errors.append("no packages found")
    for path in sorted(candidates):
        try:
            data, files = inspect(path)
            if not isinstance(data, dict) or not valid_id(data.get("id")) or not data.get("name"):
                raise ValueError("invalid manifest")
            name = data["id"]
            if name in packages:
                raise ValueError(f"duplicate id {name} also in {packages[name][0]}")
            links = {field: dependencies(data, field) for field in ORDER}
            entries = entry(data, files)
            if "library" in entries:
                if not valid_id(entries["library"]):
                    raise ValueError("invalid entry library")
                links["dependencies"].append(entries["library"])
            packages[name] = path, links
            seen = set()
            for item in files:
                key = item.replace(chr(92), "/").casefold()
                if key in seen:
                    errors.append(f"{name} duplicate path {item}")
                seen.add(key)
                if (key.endswith(("/", ".lua")) or key in ("mod.json", "readme.md", "license")
                        or item == data.get("icon")):
                    continue
                assets.setdefault(key, set()).add(name)
        except (ValueError, KeyError, OSError, zipfile.BadZipFile) as exc:
            errors.append(f"{path} {exc}")

    graph = {name: set() for name in packages}
    for name, (_, links) in sorted(packages.items()):
        for field, names in links.items():
            for other in names:
                if other not in packages:
                    if field == "dependencies":
                        errors.append(f"{name} missing dependency {other}")
                elif field == "conflicts":
                    errors.append("declared conflict " + " / ".join(sorted((name, other))))
                elif field == "load_before":
                    graph[other].add(name)
                else:
                    graph[name].add(other)
    # A cycle report should show the actual chain, not every mod blocked by it.
    done, stack = set(), []
    def visit(name):
        if name in stack:
            errors.append("ordering cycle " + " -> ".join(stack[stack.index(name):] + [name]))
        elif name not in done:
            stack.append(name)
            for dep in sorted(graph[name]):
                visit(dep)
            stack.pop()
            done.add(name)
    for name in sorted(graph):
        visit(name)
    for asset, names in sorted(assets.items()):
        if len(names) > 1:
            print(f"shared asset {asset} in {', '.join(sorted(names))} (last loaded wins)")
    if errors:
        raise ValueError("\n".join(sorted(set(errors))))
    print(f"Checked {len(packages)} packages")


def simulate(root, data, entries, files, libs, frames, tests, runtime):
    suites = sorted(p for p in files if p.startswith("tests/") and p.endswith(".lua")) if tests else []
    if tests and not suites:
        raise ValueError("no tests/*.lua files")
    with tempfile.TemporaryDirectory() as work:
        temp = Path(work)
        if runtime:
            for folder in ("user", "mods", "builtin", "bundled"):
                (temp / folder).mkdir()
            mods = temp / "mods"
            pending = [data["id"]]
            libs[data["id"]] = root
            selected = []
            while pending:
                name = pending.pop()
                if name in selected:
                    continue
                selected.append(name)
                path = libs[name]
                if not (mods / name).exists():
                    shutil.copytree(path, mods / name, ignore=shutil.ignore_patterns(*IGNORE))
                info = manifest(path)
                pending.extend(dependencies(info, "dependencies"))
                library = entry(info, set(paths(path))).get("library")
                if library and not (mods / library).exists():
                    shutil.copytree(libs[library], mods / library)
            env = {k: v for k, v in os.environ.items() if not k.startswith("OPENBLOOD_")}
            env.update(OPENBLOOD_MODS_DIR=str(mods), OPENBLOOD_USER_DIR=str(temp / "user"),
                       OPENBLOOD_BUILTIN_MODS_DIR=str(temp / "builtin"), OPENBLOOD_BUNDLED_MODS_DIR=str(temp / "bundled"),
                       OPENBLOOD_ENABLE_MOD=",".join(selected))
            scripts = ["(function()\n" + (root / s).read_text(encoding="utf-8") + "\nend)()" for s in suites]
            (temp / "contract.lua").write_text(";\n".join(scripts), encoding="utf-8")
            subprocess.run([runtime, "--simulate", data["id"], str(frames)], cwd=temp, env=env, check=True, timeout=60)
        else:
            order = re.search(r"foreach\(module (standard .+?)\)", (PORT / "CMakeLists.txt").read_text())[1].split()
            bundle = "\n".join((MODULES / (name + ".lua")).read_text(encoding="utf-8") for name in order)
            (temp / "library.lua").write_text(bundle, encoding="utf-8")
            library = libs.get(entries.get("library"), root)
            subprocess.run([lua(), SDK / "simulate.lua", temp / "library.lua", data["id"], entries["lua"],
                            str(frames), library, *suites], cwd=root, check=True, timeout=60)


def generate_settings(root):
    """Compile the declarative Lua list into the launcher's manifest."""
    data = manifest(root)
    result = subprocess.run([lua(), SDK / "settings.lua", root / "settings.lua"],
                            check=True, stdout=subprocess.PIPE, timeout=5)
    rows = json.loads(result.stdout)
    if not isinstance(rows, list) or len(rows) > 32:
        raise ValueError("settings.lua must return a list of at most 32 declarations")
    seen = set()
    for row in rows:
        key = row.get("key") if isinstance(row, dict) else None
        if not isinstance(key, str) or not key or len(key.encode()) >= 48 or key in seen:
            raise ValueError(f"invalid or duplicate setting {key!r}")
        seen.add(key)
        kind, default = row.get("type", "bool"), row.get("default")
        if kind in ("int", "float"):
            bounds = [row.get("min", 0), row.get("max", 100 if kind == "int" else 10),
                      row.get("step", 1 if kind == "int" else 0.1), default]
            valid = all(type(x) in (int, float) and (kind == "float" or int(x) == x) for x in bounds)
            valid = valid and bounds[0] <= default <= bounds[1] and bounds[2] > 0
        elif kind == "choice":
            options = row.get("choices")
            valid = (isinstance(options, list) and 1 <= len(options) <= 8
                     and all(isinstance(x, str) and 0 < len(x.encode()) < 48 for x in options)
                     and len(set(options)) == len(options) and default in options)
        elif kind == "string":
            length = row.get("max_length", 63)
            valid = type(length) is int and 1 <= length <= 63 and isinstance(default, str) and len(default.encode()) <= length
        else:
            valid = (kind == "bool" and isinstance(default, bool)) or kind == "action"
        if not valid:
            raise ValueError(f"invalid {kind} declaration for {key}")
    data["settings"] = rows
    text = json.dumps(data, ensure_ascii=False, indent=2) + "\n"
    if len(text.encode()) > 1024 * 1024:
        raise ValueError("generated manifest exceeds 1 MiB")
    with tempfile.NamedTemporaryFile("w", dir=root, encoding="utf-8", delete=False) as output:
        output.write(text)
    Path(output.name).replace(root / "mod.json")


def main(argv=None):
    parser = argparse.ArgumentParser(prog="obm-mod", description=__doc__)
    parser.add_argument("command", choices=["doctor", "new", "validate", "lint", "inspect", "package", "test", "run", "settings"])
    parser.add_argument("path", type=Path, nargs="?", default=Path.cwd())
    parser.add_argument("--id")
    parser.add_argument("--template", choices=sorted(path.stem for path in (SDK / "templates").glob("*.lua")), default="basic")
    parser.add_argument("--mods", type=Path, action="append", default=[], help="extra directory of packages")
    parser.add_argument("--runtime", type=Path, help="headless production driver openblood_mod_runtime_test")
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("-o", "--output", type=Path)
    args = parser.parse_args(argv)
    root = args.path.resolve()
    if args.command == "doctor":
        doctor([root, *args.mods])
    elif args.command == "new":
        create(root, args.id or root.name, args.template)
    elif args.command == "settings":
        generate_settings(root)
    elif args.command == "inspect":
        data, files = inspect(root)
        print(json.dumps({"manifest": data, "files": files}, indent=2))
        return
    else:
        data, entries, files, libs = validate(root, args.mods, args.command == "lint")
        if args.command == "package":
            package(root, (args.output or root.parent / (root.name + ".zip")).resolve(), files)
        elif args.command in ("run", "test"):
            if args.frames < 0 or "lua" not in entries:
                raise ValueError("simulation requires an entry script and non-negative frame count")
            simulate(root, data, entries, files, libs, args.frames, args.command == "test",
                     args.runtime.resolve() if args.runtime else None)
    print(f"{args.command} passed for {root.name}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, subprocess.SubprocessError) as error:
        sys.exit(f"obm-mod: {error}")
