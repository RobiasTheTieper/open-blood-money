#!/usr/bin/env python3
"""Export, run, photograph and measure a standalone level from the command line.

  python tools/port/level.py export my-level/scene.py build/levels/my_level --overlay my-level/mod
  python tools/port/level.py shots build/levels/my_level
  python tools/port/level.py run build/levels/my_level --lua my-level/tests/exits.lua
  python tools/port/level.py play build/levels/my_level

export runs the add-on's exporter in headless Blender. The source is a .blend
file or a Python script that builds the scene with bpy; --overlay copies
hand-written files (mod.json, mission.lua, sounds) over the result.

shots and run start the game in a throwaway user directory with a hidden
window, the debug server and only this mod. They exit with an error when the
level does not load, a script fails or the log reports a problem with the mod.
A view is {"name", "at": [x, y, z], "to": [x, y, z], "fov": degrees} in game
units. Cameras in the Blender scene become views on export. --show draws the
rooms, openings, walkable floor and people over the game. When the game stands
still, the run ends and reports where it hangs.

docs/modding/levels/command-line.md describes everything.

A mission code such as M01 in place of the mod folder opens that part of the
campaign, to compare a level with.

Any Python 3.10 or newer works, including the one Blender ships.
"""
import argparse
import http.client
import json
import math
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.port.editor.playtest import request  # noqa: E402
from tools.port.hang_stack import stack  # noqa: E402

GAMEPLAY_SECONDS = 180
# Longer than any scene takes to load, which keeps the game loop busy too.
HANG_SECONDS = 25
SETTLE_FRAMES = 45
CAMPAIGN = re.compile(r"M\d\d", re.I)
PARTS = ("rooms", "openings", "nav", "people")
# Missions fade in from black.
FADE_SECONDS = 2.5
EYE = 165
# Log lines that mean the level or one of its scripts is broken.
PROBLEM = re.compile(r"^(world: |mods?: .*(error|fail|invalid|missing|could not)|lua: |(WARNING|ERROR|CRITICAL): \[mod:|"
                     r".*script error)", re.I)
# "stock mission fail" says that the player lost.
HARMLESS = re.compile(r"^(world: (loaded|uploaded|budget|room |map floor )|mods: stock mission )", re.I)


def first_file(paths):
    return next((str(p) for p in paths if p and Path(p).is_file()), "")


def find_blender():
    roots = [Path(os.environ[k]) for k in ("ProgramFiles", "ProgramW6432") if os.environ.get(k)]
    installed = [exe for root in roots for exe in root.glob("Blender Foundation/Blender */blender.exe")]
    installed.sort(key=lambda p: [int(n) for n in re.findall(r"\d+", p.parent.name)], reverse=True)
    return first_file([os.environ.get("OPENBLOOD_BLENDER"), shutil.which("blender"), *installed,
                       "/Applications/Blender.app/Contents/MacOS/Blender", Path.home() / ".local/bin/blender"])


def find_game():
    build = ROOT / "build/port"
    return first_file([os.environ.get("OPENBLOOD_GAME"), build / "windows/openbloodmoney.exe",
                       build / "cmake/openbloodmoney", build / "cmake/openbloodmoney.exe",
                       build / "cmake/OpenBloodMoney.app/Contents/MacOS/openbloodmoney"])


def user_config():
    base = os.environ.get("APPDATA")
    folders = [os.environ.get("OPENBLOOD_USER_DIR"), Path(base) / "Open Blood Money" if base else None,
               Path.home() / "Library/Application Support/Open Blood Money",
               Path.home() / ".local/share/Open Blood Money"]
    path = first_file([Path(f) / "obm.config.json" for f in folders if f])
    return json.loads(Path(path).read_text(encoding="utf-8")) if path else {}


def read_manifest(mod):
    manifest = json.loads((mod / "mod.json").read_text(encoding="utf-8"))
    levels = manifest.get("levels") or []
    if not levels:
        raise ValueError(f"{mod / 'mod.json'} has no levels")
    return manifest


def check_alone(mod, manifest):
    """The game looks for mods in the folder above and takes the first with an id, which could be another copy."""
    for other in sorted(mod.parent.glob("*/mod.json")):
        if other.parent == mod:
            continue
        try:
            same = json.loads(other.read_text(encoding="utf-8")).get("id", "").lower() == manifest["id"].lower()
        except (ValueError, OSError, AttributeError):
            continue
        if same:
            raise ValueError(f"{other.parent} has the same id, {manifest['id']}. Keep copies of a mod in different folders.")


def pick_level(manifest, name):
    levels = manifest["levels"]
    if not name:
        return levels[0]
    for level in levels:
        if name == level["id"]:
            return level
    raise ValueError(f"no level {name!r}; choose from {', '.join(l['id'] for l in levels)}")


def room_views(glb):
    """Two opposite corners of every room volume at eye height."""
    from tools.port.scene.glb import Gltf
    source = Gltf.load(glb)
    views = []
    for node in source.nodes():
        if not node["name"].startswith("room_") or node["mesh"] is None:
            continue
        points = [p for prim in source.mesh_primitives(node["mesh"], node["world"]) for p in prim[1]]
        lo = [min(p[i] for p in points) * 100 for i in range(3)]
        hi = [max(p[i] for p in points) * 100 for i in range(3)]
        # glTF is right-handed with -Z forward; the engine mirrors Z.
        lo[2], hi[2] = -hi[2], -lo[2]
        inset = [min(60, (hi[i] - lo[i]) * .12) for i in range(3)]
        y = min(lo[1] + EYE + 30, hi[1] - 20)
        a = (lo[0] + inset[0], y, lo[2] + inset[2])
        b = (hi[0] - inset[0], y, hi[2] - inset[2])
        aim = ((lo[0] + hi[0]) / 2, min(lo[1] + 90, y), (lo[2] + hi[2]) / 2)
        stem = node["name"][5:]
        views += [dict(name=stem + "_a", at=a, to=aim), dict(name=stem + "_b", at=b, to=aim)]
    return views


class Game:
    """One isolated run of the game with the debug server. Without a mod it plays the campaign."""

    def __init__(self, exe, mod, level, out, *, hidden=True, size=(1280, 720), settings=(), config=None, args=(),
                 briefing=False):
        self.exe, self.mod, self.level, self.out = Path(exe), mod and Path(mod).resolve(), level, Path(out)
        self.hidden, self.size, self.settings, self.args = hidden, size, list(settings), list(args)
        self.config = config or {}
        self.proc = None
        self.started = 0
        self.overlay = False  # pictures with what mods draw over the game
        self.briefing = briefing  # start with the level's briefing instead of in it

    def __enter__(self):
        self.out.mkdir(parents=True, exist_ok=True)
        (self.out / "crash.txt").unlink(missing_ok=True)
        self.profile = Path(tempfile.mkdtemp(prefix="obm-level-"))
        (self.profile / "obm.config.json").write_text(json.dumps(self.config), encoding="utf-8")
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            self.port = sock.getsockname()[1]
        mods = self.mod.parent if self.mod else self.profile / "no-mods"
        command = [str(self.exe), "--user-dir", str(self.profile), "--mods-dir", str(mods), "--only-mods",
                   "--mission", self.level["id"], "--no-movies", "--debug-server", str(self.port)]
        if self.mod:
            command += ["--enable-mod", read_manifest(self.mod)["id"]]
        else:
            command.append("--play")
        for key, value in self.settings:
            command += ["--set", f"{key}={value}"]
        if self.hidden:
            command += ["--hidden-window", "--window-mode", "windowed",
                        "--width", str(self.size[0]), "--height", str(self.size[1])]
        command += self.args
        # The config named by the environment would replace the profile's.
        env = {k: v for k, v in os.environ.items() if k not in ("OPENBLOOD_CONFIG", "OPENBLOOD_USER_DIR")}
        env.update(OPENBLOOD_NO_CRASH_DIALOG="1", OPENBLOOD_WORLD_ROOMS="1",
                   OPENBLOOD_EDITOR_SKIP_BRIEFING="0" if self.briefing else "1")
        # A build folder may hold older copies of the mods that ship with the port.
        env.setdefault("OPENBLOOD_BUILTIN_MODS_DIR", str(ROOT / "port/builtin_mods"))
        env.setdefault("OPENBLOOD_BUNDLED_MODS_DIR", str(ROOT / "port/bundled_mods"))
        self.log_path = self.out / "engine.log"
        self.started = time.monotonic()
        with self.log_path.open("wb") as log:
            self.proc = subprocess.Popen(command, cwd=self.exe.parent, env=env, stdout=log, stderr=log)
        return self

    def __exit__(self, *_):
        if self.proc.poll() is None:
            try:
                request(self.port, "quit", timeout=3)
                self.proc.wait(timeout=15)
            except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired):
                self.proc.kill()
                self.proc.wait()
        # Pictures and dumps a test asked for by name.
        for path in (self.profile / "debugserver").glob("*"):
            shutil.copy2(path, self.out)
        crash = self.profile / "crash.txt"
        if crash.exists():
            shutil.copy2(crash, self.out / "crash.txt")
        shutil.rmtree(self.profile, ignore_errors=True)

    def call(self, endpoint, body="", timeout=60):
        if self.proc.poll() is not None:
            raise RuntimeError(f"the game exited with code {self.proc.returncode}; see {self.log_path}")
        return request(self.port, endpoint, body, timeout=timeout)

    def lua(self, code, timeout=60):
        done, stuck = threading.Event(), []
        watch = threading.Thread(target=self._watch, args=(done, stuck), daemon=True)
        watch.start()
        try:
            return self.call(f"lua?timeout={int(timeout)}", code, timeout + 5)["results"]
        except (OSError, http.client.HTTPException) as exc:
            done.set()
            watch.join()
            if stuck:
                raise RuntimeError(stuck[0]) from exc
            raise RuntimeError(self._gone(exc)) from exc
        finally:
            done.set()

    def _gone(self, exc):
        """What became of a game that closed the connection: its exit code if it ended."""
        try:
            code = self.proc.wait(timeout=15) & 0xffffffff
        except subprocess.TimeoutExpired:
            return f"the game did not answer: {exc}"
        reason = {0xc0000005: "access violation", 0xc00000fd: "stack overflow", 0xc0000409: "failed check",
                  0xc0000374: "heap corruption"}.get(code)
        return f"the game ended with code {code:#x}" + (f", {reason}" if reason else "") + f"; see {self.log_path}"

    def _watch(self, done, stuck):
        """End a game whose loop stands still, with where it hangs, rather than wait for a script's timeout."""
        while not done.wait(5):
            try:
                request(self.port, f"status?timeout={HANG_SECONDS}", timeout=HANG_SECONDS + 5)
            except (OSError, ValueError, RuntimeError, http.client.HTTPException):
                if done.is_set() or self.proc.poll() is not None:
                    return
                calls = stack(self.proc.pid, self.exe.parent)
                stuck.append("\n    ".join([f"the game stood still for {HANG_SECONDS} s" + (", in:" if calls else ""), *calls]))
                self.proc.kill()
                return

    def frames(self, count):
        self.call(f"wait?frames={count}")

    def wait_for_level(self, limit=GAMEPLAY_SECONDS):
        """Seconds from starting the program to 47 standing in the level."""
        deadline = time.monotonic() + limit
        while time.monotonic() < deadline:
            time.sleep(.25)
            if self.proc.poll() is not None:
                last = next((line for line in reversed(self.lines()) if line.strip()), "no output")
                raise RuntimeError(f"the game exited with code {self.proc.returncode} while loading: {last}\n"
                                   f"See {self.log_path}")
            try:
                status = request(self.port, "status", timeout=3)
            except (OSError, ValueError, RuntimeError):
                continue
            if any("cannot load world" in line for line in self.lines()):
                raise RuntimeError("the level did not load")
            if status.get("gameplay"):
                active = self.lua("return obm.level.active()") if self.mod else None
                if self.mod and (not active or active[0] != self.level["id"]):
                    raise RuntimeError(f"another level loaded: {active}")
                elapsed = time.monotonic() - self.started
                # The main loop spins without drawing while the scene starts.
                while time.monotonic() < deadline and self.call("stats")["samples"] < SETTLE_FRAMES:
                    time.sleep(.05)
                time.sleep(FADE_SECONDS)
                return elapsed
        raise RuntimeError(f"the level did not start within {limit} seconds; see {self.log_path}")

    def view(self, view):
        """Look from a view and return its picture and cost."""
        if "at" in view:
            numbers = ",".join(f"{float(v):.3f}" for v in (*view["at"], *view["to"]))
            fov = f",horizontal_fov={float(view['fov'])}" if view.get("fov") else ""
            self.lua(f"obm.camera.set_override({numbers},1,{{render_only=true{fov}}})")
        self.frames(20)
        # The first frames of a view create its pipelines and textures.
        self.frames(40)
        stats = self.call("stats?frames=30")
        name = re.sub(r"[^A-Za-z0-9_-]+", "_", view["name"])
        path = self.out / f"{name}.png"
        path.write_bytes(self.call("screenshot?window=1" if self.overlay else "screenshot"))
        last = stats["last"]
        return dict(name=view["name"], file=path.name, frame_ms=round(stats["average_frame_ms"], 2),
                    worst_ms=round(stats["slowest_frame_ms"], 2),
                    work_ms=round(last["update_ms"] + last["render_ms"] - last["swapchain_ms"], 2),
                    draws=last["draw_calls"], vertices=last["vertices"])

    def show(self, parts):
        """Draw the level's structure over the game."""
        if parts:
            self.lua(f"obm.dev.view({{{','.join(f'{part}=true' for part in parts)}}})")

    def lines(self):
        return self.log_path.read_text(encoding="utf-8", errors="replace").splitlines()

    def problems(self):
        # The log prefixes each line with its time.
        lines = [re.sub(r"^\S*\d+[.:]\d+\S*\s+", "", line) for line in self.lines()]
        return list(dict.fromkeys(l for l in lines if PROBLEM.search(l) and not HARMLESS.search(l)))


def table(rows):
    if not rows:
        return ""
    keys = [k for k in rows[0] if k != "file"]
    widths = [max(len(k), *(len(str(r[k])) for r in rows)) for k in keys]
    text = ["  ".join(k.ljust(w) for k, w in zip(keys, widths))]
    text += ["  ".join(str(r[k]).ljust(w) for k, w in zip(keys, widths)) for r in rows]
    return "\n".join(text)


def is_xbox_image(path):
    """An Xbox 360 disc image, which the port reads like a PC installation."""
    with path.open("rb") as image:
        for start in (0, 0x2080000, 0xFD90000, 0x18300000):
            image.seek(start + 0x10000)
            if image.read(20) == b"MICROSOFT*XBOX*MEDIA":
                return True
    return False


def game_config(args):
    saved = user_config()
    game = dict(saved.get("game", {}))
    if args.data:
        path = Path(args.data).resolve()
        pc = path.is_dir() or is_xbox_image(path)
        game = dict(pc_install=str(path), version="pc") if pc else dict(disc=str(path), version="ps2")
    if not game:
        raise ValueError("no game data: run the launcher once or pass --data")
    config = dict(game=game)
    if args.user_settings:
        config = {k: v for k, v in saved.items()
                  if k in ("display", "graphics", "enhancements", "audio", "controls", "game")}
    options = {}
    for text in args.mod_set:
        found = re.fullmatch(r"([^:=]+):([^=]+)=(.*)", text)
        if not found:
            raise ValueError(f"--mod-set expects ID:KEY=VALUE, not {text}")
        mod, key, value = found.groups()
        try:
            value = json.loads(value)
        except ValueError:
            pass  # a string or a choice
        options.setdefault(mod, {})[key] = value
    if options:
        config["mods"] = dict(configs=options)
    return config


def export(args):
    blender = args.blender or find_blender()
    if not blender:
        raise ValueError("Blender not found. Set OPENBLOOD_BLENDER or pass --blender.")
    source, target = Path(args.source).resolve(), Path(args.mod).resolve()
    if not source.is_file():
        raise ValueError(f"no such file: {source}")
    overlay = Path(args.overlay).resolve() if args.overlay else None
    if overlay and not overlay.is_dir():
        raise ValueError(f"no such folder: {overlay}")
    target.parent.mkdir(parents=True, exist_ok=True)
    plan = dict(source=str(source), target=str(target), root=str(ROOT), args=args.args,
                save=str(Path(args.save).resolve()) if args.save else "")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "plan.json"
        path.write_text(json.dumps(plan), encoding="utf-8")
        command = [blender, "--background", "--factory-startup", "--python-exit-code", "1", "--python",
                   str(ROOT / "tools/port/editor/headless_export.py"), "--", str(path)]
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                              encoding="utf-8", errors="replace")
        lines = done.stdout.splitlines()
        if args.log:
            Path(args.log).write_text(done.stdout, encoding="utf-8")
        if done.returncode:
            # A traceback, without the exporter's progress before it.
            print("\n".join(line for line in lines if "| INFO: " not in line), file=sys.stderr)
            raise ValueError(f"Blender could not export {source.name}")
        for line in lines:
            if line.startswith("export:") or "warning" in line.lower():
                print(line)
    if overlay:
        shutil.copytree(overlay, target, dirs_exist_ok=True)
    manifest = read_manifest(target)
    for level in manifest["levels"]:
        for key in ("world", "mission"):
            if level.get(key) and not (target / level[key]).is_file():
                raise ValueError(f"level {level['id']} names a missing {key} file: {level[key]}")
    print(f"exported {manifest['id']} to {target}")
    return 0


def run(args):
    if CAMPAIGN.fullmatch(args.mod) and not Path(args.mod).exists():
        mod, level = None, dict(id=args.mod.upper())
    else:
        mod = Path(args.mod).resolve()
        manifest = read_manifest(mod)
        check_alone(mod, manifest)
        level = pick_level(manifest, args.level)
    exe = args.game or find_game()
    if not exe:
        raise ValueError("Game not found. Build the port, set OPENBLOOD_GAME or pass --game.")
    out = Path(args.out).resolve() if args.out else ROOT / "build/level-runs" / level["id"]
    views = []
    if args.command == "shots":
        if args.views:
            views = json.loads(Path(args.views).read_text(encoding="utf-8"))
        elif not mod:
            views = [dict(name="start")]
        else:
            saved = mod.with_name(mod.name + ".views.json")
            if saved.is_file():
                views = json.loads(saved.read_text(encoding="utf-8"))
        if mod and (args.rooms or not views):
            views += room_views(mod / level["world"])
        if args.only:
            wanted = re.compile(args.only, re.I)
            views = [v for v in views if wanted.search(v["name"])]
        if not views:
            raise ValueError("no views: add cameras or room volumes, or pass --views")
        for old in out.glob("*.png"):
            old.unlink()
    settings = [s.split("=", 1) for s in args.set]
    extra = list(args.args)
    for name in args.with_mod:
        extra += ["--enable-mod", name if "." in name else "openblood." + name]
    if args.command == "play":
        config = game_config(args)
        with Game(exe, mod, level, out, hidden=False, settings=settings, config=config, args=extra,
                  briefing=True) as game:
            if args.show:
                try:
                    game.wait_for_level()
                    game.show(args.show)
                except (RuntimeError, OSError) as exc:
                    print("error:", exc)
            game.proc.wait()
            for line in game.problems():
                print("log:", line)
        return 0
    # Measure work per frame rather than the display's refresh.
    if not any(k.startswith("display.") for k, _ in settings):
        settings += [["display.vsync", "false"], ["display.frame_rate", "240"]]
    failed = False
    report = dict(level=level["id"], views=[], tests=[])
    with Game(exe, mod, level, out, hidden=not args.visible, size=args.size, settings=settings,
              config=game_config(args), args=extra, briefing=args.briefing) as game:
        try:
            report["load_seconds"] = round(game.wait_for_level(), 1)
            print(f"{level['id']}: in the level after {report['load_seconds']} s")
            for line in game.lines():
                if "world: loaded" in line or "world: budget" in line:
                    print(line[line.index("world:"):])
            game.show(args.show)
            if views:
                game.overlay = not args.hide_hud or bool(args.show)
                if args.hide_hud:
                    game.lua('obm.hud.set_vanilla_visible("all", false)')
            for view in views:
                report["views"].append(game.view(view))
            if views:
                game.lua("obm.camera.clear_override()")
                print(table(report["views"]))
            for script in args.lua:
                started = time.monotonic()
                try:
                    results = game.lua(Path(script).read_text(encoding="utf-8"), args.timeout)
                    report["tests"].append(dict(script=script, ok=True, results=results))
                    shown = json.dumps(results, ensure_ascii=False) if results else ""
                    print(f"ok    {script} ({time.monotonic() - started:.1f} s) {shown}")
                except (RuntimeError, OSError) as exc:
                    failed = True
                    report["tests"].append(dict(script=script, ok=False, error=str(exc)))
                    print(f"FAIL  {script}: {exc}")
                    if game.proc.poll() is not None:
                        break
            if args.keep:
                print(f"debug server: http://127.0.0.1:{game.port}/  (Ctrl+C or /quit ends the run)")
                game.proc.wait()
        except KeyboardInterrupt:
            pass
        except (RuntimeError, OSError) as exc:
            failed = True
            report["error"] = str(exc)
            print("error:", exc)
        report["problems"] = game.problems()
    for line in report["problems"]:
        print("log:", line)
    if (out / "crash.txt").exists():
        failed = True
        print("crash:", (out / "crash.txt").read_text(errors="replace").splitlines()[0])
    (out / "report.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"results in {out}")
    return int(failed or bool(report["problems"]))


def picture_size(text):
    match = re.fullmatch(r"(\d+)x(\d+)", text)
    if not match:
        raise argparse.ArgumentTypeError("expected WIDTHxHEIGHT")
    return int(match[1]), int(match[2])


def parts(text):
    found = PARTS if text == "all" else tuple(text.split(","))
    if not set(found) <= set(PARTS):
        raise argparse.ArgumentTypeError(f"expected all or some of {','.join(PARTS)}")
    return found


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    # Arguments after -- go to the scene script or the game.
    extra = []
    if "--" in argv:
        cut = argv.index("--")
        argv, extra = argv[:cut], argv[cut + 1:]
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    sub = commands.add_parser("export", help="build a mod from a .blend file or a scene script")
    sub.add_argument("source")
    sub.add_argument("mod", help="mod folder to write; an earlier export there is replaced")
    sub.add_argument("--overlay", help="folder to copy over the export: mod.json, a written mission, sounds")
    sub.add_argument("--save", help="also save the scene as this .blend file")
    sub.add_argument("--log", help="write everything Blender and the scene script print to this file")
    sub.add_argument("--blender")
    for name, text in (("shots", "take a picture from every view and measure it"),
                       ("run", "load the level, run Lua tests and check the log"),
                       ("play", "play the level in a normal window with a throwaway profile")):
        sub = commands.add_parser(name, help=text)
        sub.add_argument("mod", help="mod folder, or a mission code such as M01")
        sub.add_argument("--level", help="level id, for a mod with several")
        sub.add_argument("--game", help="game executable")
        sub.add_argument("--data", help="Steam installation folder, or an Xbox 360 or PS2 disc image")
        sub.add_argument("--out", help="where the log, report and pictures go")
        sub.add_argument("--set", action="append", default=[], metavar="KEY=VALUE", help="override a setting")
        sub.add_argument("--mod-set", action="append", default=[], metavar="ID:KEY=VALUE",
                         help="set an option of this mod or of one that ships with the port")
        sub.add_argument("--with", dest="with_mod", action="append", default=[], metavar="ID",
                         help="also enable another mod, such as openblood.randomiser")
        sub.add_argument("--show", type=parts, default=(), metavar="PARTS",
                         help=f"draw the level's structure: all, or some of {','.join(PARTS)}")
        sub.add_argument("--user-settings", action="store_true", default=name == "play",
                         help="use your saved display, graphics and control settings")
        if name == "play":
            continue
        sub.add_argument("--briefing", action="store_true", help="start with the level's briefing, which is otherwise skipped")
        sub.add_argument("--size", type=picture_size, default=(1280, 720))
        sub.add_argument("--visible", action="store_true", help="show the window")
        sub.add_argument("--keep", action="store_true", help="leave the game running with its debug server")
        sub.add_argument("--lua", action="append", default=[], metavar="FILE",
                         help="run a Lua file in the level; an error fails the run")
        sub.add_argument("--timeout", type=float, default=120, help="seconds allowed for each Lua file")
        if name == "shots":
            sub.add_argument("--views", help="JSON file with the views to use")
            sub.add_argument("--rooms", action="store_true", help="add two views of every room volume")
            sub.add_argument("--only", metavar="REGEX", help="limit the views by name")
            sub.add_argument("--hud", dest="hide_hud", action="store_false",
                             help="keep the HUD in the pictures, with what mods draw")
    args = parser.parse_args(argv)
    args.args = extra
    try:
        return export(args) if args.command == "export" else run(args)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        print("error:", exc, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
