#!/usr/bin/env python3
"""Export, run, photograph, test and measure a standalone level from the command line.

  python tools/port/level.py export my-level/scene.py build/levels/my_level --overlay my-level/mod
  python tools/port/level.py shots build/levels/my_level
  python tools/port/level.py run build/levels/my_level --lua my-level/tests/exits.lua
  python tools/port/level.py check build/levels/my_level
  python tools/port/level.py test build/levels/my_level --tests my-level/tests
  python tools/port/level.py play build/levels/my_level
  python tools/port/level.py report
  python tools/port/level.py campaign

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

check looks for faults without playing: places 47 cannot get to, faces that
bake black and limits of the engine that are nearly used up.

play writes down the way you take, and report shows the last session: a map,
where nobody got through, who noticed 47 and why.

test plays a level many times, three games at once: every room on foot, players
without a plan and the level's own tests. campaign loads every mission of the
game, for after a change to the engine.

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
from tools.port.hang_stack import CrashWatch, stack  # noqa: E402

GAMEPLAY_SECONDS = 180
# The same with a player who reads the briefing first.
BRIEFING_SECONDS = 3600
# Longer than a scene of the campaign takes to load, which keeps the game loop busy too.
HANG_SECONDS = 25
LOADING_TURNS = 5  # so many times that long for one that still writes to its log
SETTLE_FRAMES = 45
# The scenes before and after a level's own: its briefing, its results and its newspaper.
PAGES = re.compile(r"premission|postmission|news", re.I)
RECORDER = "openblood.play_recorder"
CAMPAIGN = re.compile(r"M\d\d", re.I)
PARTS = ("rooms", "openings", "nav", "people", "sight")
# Missions fade in from black.
FADE_SECONDS = 2.5
EYE = 165
# Log lines that mean the level or one of its scripts is broken.
PROBLEM = re.compile(r"^(world: |mods?: .*(error|fail|invalid|missing|could not)|lua: |(WARNING|ERROR|CRITICAL): \[mod:|"
                     r".*script error|ERROR: Scripts: )", re.I)
# "stock mission fail" says that the player lost.
HARMLESS = re.compile(r"^(world: (loaded|uploaded|budget|limits|room |map floor )|mods: stock mission )", re.I)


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


def user_folder():
    base = os.environ.get("APPDATA")
    folders = [os.environ.get("OPENBLOOD_USER_DIR"), Path(base) / "Open Blood Money" if base else None,
               Path.home() / "Library/Application Support/Open Blood Money",
               Path.home() / ".local/share/Open Blood Money"]
    path = first_file([Path(f) / "obm.config.json" for f in folders if f])
    return Path(path).parent if path else None


def user_config():
    folder = user_folder()
    return json.loads((folder / "obm.config.json").read_text(encoding="utf-8")) if folder else {}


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
                 briefing=False, gamepads=False, prompts="", watch=True, check_scripts=False):
        self.exe, self.mod, self.level, self.out = Path(exe), mod and Path(mod).resolve(), level, Path(out)
        self.hidden, self.size, self.settings, self.args = hidden, size, list(settings), list(args)
        self.config = config or {}
        self.proc = None
        self.started = 0
        self.overlay = False  # pictures with what mods draw over the game
        self.briefing = briefing  # start with the level's briefing instead of in it
        self.gamepads = gamepads  # a controller left on would change the prompts of an unattended run
        self.prompts = prompts  # "keyboard" or "pad" fixes what they show
        self.watch = watch  # leave the game to another debugger
        self.check_scripts = check_scripts  # look for damaged script memory after every script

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
        if not self.gamepads:
            env["OPENBLOOD_NO_GAMEPADS"] = "1"
        if self.prompts:
            env["OPENBLOOD_PROMPTS"] = self.prompts
        if self.check_scripts:
            env["OPENBLOOD_SCRIPT_CHECK"] = "1"
        # A build folder may hold older copies of the mods that ship with the port.
        env.setdefault("OPENBLOOD_BUILTIN_MODS_DIR", str(ROOT / "port/builtin_mods"))
        env.setdefault("OPENBLOOD_BUNDLED_MODS_DIR", str(ROOT / "port/bundled_mods"))
        self.log_path = self.out / "engine.log"
        self.started = time.monotonic()
        with self.log_path.open("wb") as log:
            self.proc = subprocess.Popen(command, cwd=self.exe.parent, env=env, stdout=log, stderr=log)
        self.crash = CrashWatch(self.proc.pid, self.exe.parent)
        if self.watch:
            self.crash.start()
        return self

    def __exit__(self, *_):
        if self.proc.poll() is None:
            try:
                request(self.port, "quit", timeout=3)
                self.proc.wait(timeout=15)
            except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired):
                self.proc.kill()
                self.proc.wait()
        # What the play recorder wrote.
        saves = self.profile / "mod_saves"
        for path in saves.glob(f"**/{RECORDER}/*.json") if saves.is_dir() else ():
            if path.stem != "list":
                folder = self.out / "recordings"
                folder.mkdir(exist_ok=True)
                shutil.copy2(path, folder / f"{time.strftime('%Y%m%d-%H%M%S')}-{path.name}")
        # Pictures and dumps a test asked for by name.
        for path in (self.profile / "debugserver").glob("*"):
            shutil.copy2(path, self.out)
        crash = self.profile / "crash.txt"
        if crash.exists():
            shutil.copy2(crash, self.out / "crash.txt")
        elif self.crash_report():
            (self.out / "crash.txt").write_text("\n    ".join(self.crash_report()) + "\n", encoding="utf-8")
        shutil.rmtree(self.profile, ignore_errors=True)

    def crash_report(self):
        """Where a game that ended by itself crashed, as seen from outside."""
        if self.crash.is_alive() and self.proc.poll() is not None:
            self.crash.join(timeout=10)
        return self.crash.report() if self.proc.poll() else []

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
        text = f"the game ended with code {code:#x}" + (f", {reason}" if reason else "") + f"; see {self.log_path}"
        return "\n    ".join([text, *self.crash_report()])

    def _watch(self, done, stuck):
        """End a game whose loop stands still, with where it hangs, rather than wait for a script's timeout."""
        still = 0
        while not done.wait(5):
            written = self.log_path.stat().st_size if self.log_path.exists() else 0
            try:
                request(self.port, f"status?timeout={HANG_SECONDS}", timeout=HANG_SECONDS + 5)
                still = 0
            except (OSError, ValueError, RuntimeError, http.client.HTTPException):
                if done.is_set() or self.proc.poll() is not None:
                    return
                still += 1
                # A large level on a busy computer loads for longer, but it tells the log what it reads.
                if still < LOADING_TURNS and self.log_path.stat().st_size > written:
                    continue
                calls = stack(self.proc.pid, self.exe.parent)
                stuck.append("\n    ".join([f"the game stood still for {HANG_SECONDS * still} s" + (", in:" if calls else ""), *calls]))
                self.proc.kill()
                return

    def frames(self, count):
        self.call(f"wait?frames={count}")

    def wait_for_level(self, limit=GAMEPLAY_SECONDS, briefing=False):
        """Seconds from starting the program to 47 standing in the level, or to the game's briefing."""
        deadline = time.monotonic() + limit
        while time.monotonic() < deadline:
            time.sleep(.25)
            if self.proc.poll() is not None:
                last = next((line for line in reversed(self.lines()) if line.strip()), "no output")
                raise RuntimeError("\n    ".join([f"the game exited with code {self.proc.returncode} while loading: {last}",
                                                  f"See {self.log_path}", *self.crash_report()]))
            try:
                status = request(self.port, "status", timeout=3)
            except (OSError, ValueError, RuntimeError):
                continue
            if any("cannot load world" in line for line in self.lines()):
                raise RuntimeError("the level did not load")
            # The game's own briefing is a scene of its own before the level's.
            before = briefing and status.get("scene_loaded") and "premission" in str(status.get("scene")).lower()
            if status.get("gameplay") or before:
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

    def wait_for_play(self, limit=60):
        """Let a restart or a load that the last script asked for finish, or a finished mission reach its next page."""
        self.frames(30)
        deadline = time.monotonic() + limit
        while time.monotonic() < deadline:
            status = self.call("status")
            if status.get("scene_loaded", True) and (status.get("gameplay") or PAGES.search(str(status.get("scene")))):
                return True
            time.sleep(.2)
        return False  # some other scene: the next script decides what that means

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


def editor_data(args):
    """What Blender needs to read the player's own copy of the game, for a scene with people to animate."""
    game = dict(user_config().get("game", {}))
    data = args.data or game.get("pc_install") or game.get("disc") or ""
    # The scene tools read a Steam folder or a PS2 image, not an Xbox 360 one.
    if data and Path(data).is_file() and is_xbox_image(Path(data)):
        if args.data:
            raise ValueError("the level editor reads a Steam installation or a PS2 disc image, not an Xbox 360 one")
        data = ""
    return dict(data=data and str(Path(data).resolve()), game=args.game or find_game())


def export(args):
    blender = args.blender or find_blender()
    if not blender:
        raise ValueError("Blender not found. Set OPENBLOOD_BLENDER or pass --blender.")
    source, target = Path(args.source).resolve(), Path(args.mod).resolve()
    if not source.is_file():
        raise ValueError(f"no such file: {source}")
    overlay = Path(args.overlay).resolve() if getattr(args, "overlay", None) else None
    if overlay and not overlay.is_dir():
        raise ValueError(f"no such folder: {overlay}")
    target.parent.mkdir(parents=True, exist_ok=True)
    only_animations = args.command == "animations"
    plan = dict(source=str(source), target=str(target), root=str(ROOT), args=args.args,
                save=str(Path(args.save).resolve()) if args.save else "", animations=only_animations, **editor_data(args))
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
    if only_animations:
        return 0
    if overlay:
        shutil.copytree(overlay, target, dirs_exist_ok=True)
    manifest = read_manifest(target)
    for level in manifest["levels"]:
        for key in ("world", "mission"):
            if level.get(key) and not (target / level[key]).is_file():
                raise ValueError(f"level {level['id']} names a missing {key} file: {level[key]}")
    print(f"exported {manifest['id']} to {target}")
    return 0


def game_path(args):
    exe = args.game or find_game()
    if not exe:
        raise ValueError("Game not found. Build the port, set OPENBLOOD_GAME or pass --game.")
    return exe


def run(args):
    if CAMPAIGN.fullmatch(args.mod) and not Path(args.mod).exists():
        mod, level = None, dict(id=args.mod.upper())
    else:
        mod = Path(args.mod).resolve()
        manifest = read_manifest(mod)
        check_alone(mod, manifest)
        level = pick_level(manifest, args.level)
    exe = game_path(args)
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
        if not args.no_record:
            config.setdefault("mods", {}).setdefault("configs", {}).setdefault(RECORDER, {}).setdefault("record", True)
        with Game(exe, mod, level, out, hidden=False, settings=settings, config=config, args=extra,
                  briefing=True, gamepads=True) as game:
            if args.show:
                try:
                    game.wait_for_level(limit=BRIEFING_SECONDS)
                    game.show(args.show)
                except (RuntimeError, OSError) as exc:
                    print("error:", exc)
            game.proc.wait()
            for line in game.problems():
                print("log:", line)
            for line in game.crash_report():
                print("crash:", line)
        return 0
    # Measure work per frame rather than the display's refresh.
    if not any(k.startswith("display.") for k, _ in settings):
        settings += [["display.vsync", "false"], ["display.frame_rate", "240"]]
    failed = False
    report = dict(level=level["id"], views=[], tests=[])
    with Game(exe, mod, level, out, hidden=not args.visible, size=args.size, settings=settings,
              config=game_config(args), args=extra, briefing=args.briefing, gamepads=args.gamepad,
              prompts=args.prompts, watch=not args.keep) as game:
        try:
            report["load_seconds"] = round(game.wait_for_level(briefing=args.briefing), 1)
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
    for name, text in (("export", "build a mod from a .blend file or a scene script"),
                       ("animations", "write the animations of a .blend file or a scene script to a folder")):
        sub = commands.add_parser(name, help=text)
        sub.add_argument("source")
        if name == "export":
            sub.add_argument("mod", help="mod folder to write; an earlier export there is replaced")
            sub.add_argument("--overlay", help="folder to copy over the export: mod.json, a written mission, sounds")
        else:
            sub.add_argument("mod", metavar="folder", help="where the .anm files go, a mod's animations folder")
        sub.add_argument("--save", help="also save the scene as this .blend file")
        sub.add_argument("--log", help="write everything Blender and the scene script print to this file")
        sub.add_argument("--blender")
        sub.add_argument("--game", help="game executable, which reads Steam data for a scene with people to animate")
        sub.add_argument("--data", help="Steam installation folder or PS2 disc image, for the same")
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
            sub.add_argument("--no-record", action="store_true", help="do not write down the way you take, for level.py report")
            continue
        sub.add_argument("--briefing", action="store_true", help="start with the level's briefing, which is otherwise skipped")
        sub.add_argument("--size", type=picture_size, default=(1280, 720))
        sub.add_argument("--visible", action="store_true", help="show the window")
        sub.add_argument("--gamepad", action="store_true", help="let connected controllers play, which are otherwise ignored")
        sub.add_argument("--prompts", choices=("keyboard", "pad"), default="", help="show the buttons of one of them")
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
    sub = commands.add_parser("check", help="look for places 47 cannot get to, faces that look the wrong way and used up limits")
    sub.add_argument("mod", help="mod folder")
    sub.add_argument("--level", help="level id, for a mod with several")
    sub.add_argument("--parts", metavar="PARTS", help="only some of places,faces,limits; limits loads the level in the game")
    sub.add_argument("--ignore", action="append", default=[], metavar="REGEX", help="leave out findings whose text this matches")
    sub.add_argument("--most", type=int, default=40, metavar="N", help="lines to print of each kind, 40 by default")
    sub.add_argument("--blender")
    sub.add_argument("--game", help="game executable")
    sub.add_argument("--data", help="Steam installation folder, or an Xbox 360 or PS2 disc image")
    sub.add_argument("--out", help="where the log and the list of findings go")
    sub.set_defaults(user_settings=False, mod_set=[])
    sub = commands.add_parser("report", help="show what happened in a recorded session")
    sub.add_argument("recording", nargs="?", help="a recording or a folder with some; without it, those of level.py play and your own")
    sub.add_argument("--number", type=int, default=1, metavar="N", help="1 for the latest, 2 for the one before")
    sub.add_argument("--list", action="store_true", help="only list the recordings, the latest first")
    sub.add_argument("--out", help="the page to write, beside the recording by default")
    sub.add_argument("--open", action="store_true", help="open the page in the browser")
    for name, text in (("test", "play the level many times: every room on foot, random players and its own tests"),
                       ("campaign", "load, play, save and load every mission of the campaign")):
        sub = commands.add_parser(name, help=text)
        if name == "test":
            sub.add_argument("mod", help="mod folder")
            sub.add_argument("names", nargs="*", metavar="NAME", help="only these tests; * stands for anything")
            sub.add_argument("--level", help="level id, for a mod with several")
            sub.add_argument("--tests", metavar="DIR", help="folder with the level's own tests")
            sub.add_argument("--random", type=int, default=3, metavar="N", help="games with a random player, 3 by default")
            sub.add_argument("--seed", type=int, default=1, help="the first random player's seed")
            sub.add_argument("--list", action="store_true", help="print the tests' names")
        else:
            sub.add_argument("missions", nargs="*", metavar="MISSION", help="mission codes such as M01; all without any")
            sub.add_argument("--random", type=int, default=0, metavar="SECONDS", help="a random player for so long as well")
            sub.add_argument("--seed", type=int, default=1, help="the random player's seed")
        sub.add_argument("--games", type=int, default=3, metavar="N", help="games at once, 3 by default")
        sub.add_argument("--game", help="game executable")
        sub.add_argument("--data", help="Steam installation folder, or an Xbox 360 or PS2 disc image")
        sub.add_argument("--out", help="where the logs, reports and pictures go")
        sub.add_argument("--set", action="append", default=[], metavar="KEY=VALUE", help="override a setting")
        sub.add_argument("--mod-set", action="append", default=[], metavar="ID:KEY=VALUE", help="set an option of a mod")
        sub.add_argument("--with", dest="with_mod", action="append", default=[], metavar="ID", help="also enable another mod")
        sub.add_argument("--user-settings", action="store_true", help="use your saved display and graphics settings")
    args = parser.parse_args(argv)
    args.args = extra
    try:
        if args.command in ("export", "animations"):
            return export(args)
        if args.command == "report":
            from tools.port import level_report
            return level_report.report(sys.modules[__name__], args)
        if args.command == "check":
            from tools.port import level_check
            wants_game = "limits" in (args.parts or "limits")
            return level_check.check(sys.modules[__name__], args, game_path(args) if wants_game else "")
        if args.command in ("test", "campaign"):
            from tools.port import level_test
            return getattr(level_test, args.command)(sys.modules[__name__], args, game_path(args))
        return run(args)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        print("error:", exc, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
