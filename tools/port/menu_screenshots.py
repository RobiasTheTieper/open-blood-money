#!/usr/bin/env python3
"""Screenshot the game's menus in each input mode and aspect ratio.

Each variant (input mode x aspect ratio) starts the game with the debug server
(docs/development/port/debug-server.md) in a throwaway user directory, walks the
menus with obm.menu and saves a PNG of each screen. index.html in the output
directory shows every screen with its variants side by side; click a picture to
see it full size and move with the arrow keys (left and right between variants,
up and down between screens).

  python3 -I tools/port/menu_screenshots.py
  python3 -I tools/port/menu_screenshots.py --modes controller --aspects 4x3 --chapters premission

Modes: keyboard (keyboard and mouse prompts and handling), controller (pad
prompts and handling, Xbox icons unless --pad-icons says otherwise) and touch
(the touch overlay, as OPENBLOOD_TOUCH_CONTROLS=1 shows it on a desktop).
Aspects: 16x9 (1280x720) and 4x3 (1024x768). Pictures are of the window as
presented (/screenshot?window=1), so they include what ImGui draws over the
game: the touch controls, the port's radar and the settings overlay.

Chapters, each in a fresh game:
  launcher    the launcher's pages and each settings page (--launcher-capture)
  frontend    the profile menus (new, empty name, delete, load), main menu,
              credits, difficulty, and last the settings OPTIONS opens over the
              game (it keeps the game's input until it closes)
  mission     M00: training hints, pause menu and its save, load and quit
              pages, gameplay HUD, map, then the end of the mission, newspaper
              and save and continue
  premission  M01's briefing, objectives, weapon selection, custom weapons,
              upgrades, details, misc equipment, the start mission dialog, then
              M01's HUD and inventory (M00 has nothing to carry)

OPTIONS in the pause menu is skipped for the same reason as above; the
launcher chapter covers the settings pages. Screens a step could not reach are
listed as missing with the reason, and the tour of that chapter goes on.

The game reads the config given by --config (the user directory's
obm.config.json by default), so it uses that game data; the copy it runs with
is in the variant's directory and the original is not changed.
"""
import argparse
import datetime
import html
import json
import os
import shutil
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / "build/port/cmake/openbloodmoney"
PROFILE = "Tour"

ASPECTS = {
    "16x9": ("16:9", 1280, 720),
    "4x3": ("4:3", 1024, 768),
}

# How each mode makes the game take its input, and the button that confirms
# a screen that is not an XML menu (the newspaper, the hints).
MODES = {
    "keyboard": {
        "label": "Keyboard & mouse",
        "env": {"OPENBLOOD_PROMPTS": "keyboard"},
        "settings": {"controls.touch_controls": "off"},
        "device": "keyboard",
        "confirm": "Return",
        "map": "M",
        "down": "Down",
        "inventory": "0 60 mouseright",
    },
    "controller": {
        "label": "Controller",
        "env": {"OPENBLOOD_PROMPTS": "pad"},
        "settings": {"controls.touch_controls": "off"},
        "device": "pad",
        "confirm": "cross",
        "map": "select",
        "down": "down",
        "inventory": "0 4 right",
    },
    "touch": {
        "label": "Touch",
        "env": {"OPENBLOOD_TOUCH_CONTROLS": "1"},
        "settings": {"controls.touch_controls": "on"},
        "device": "pad",
        "confirm": "cross",
        "map": "select",
        "down": "down",
        "inventory": "0 4 right",
    },
}

# Buttons that are never pressed while looking around a menu.
# OPTIONS opens the launcher's settings over the game, which takes the input
# and which the debug server's screenshots leave out; the launcher chapter
# captures their pages instead.
SKIP_LABELS = ("BACK", "CANCEL", "ACCEPT", "QUIT", "EXIT", "RESTART", "DELETE", "RESUME", "CONTINUE", "START",
               "OPTIONS")

# The Lua that reads the open menu as JSON (nil when none is open).
MENU_LUA = "local m = obm.menu.current() return m and obm.json.encode(m) or 'null'"


class TourError(Exception):
    pass


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def default_config():
    output = subprocess.run([str(GAME), "--print-user-dir"], capture_output=True, text=True, timeout=60).stdout
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    if not lines:
        raise TourError("the game did not print its user directory; pass --config")
    return Path(lines[-1]) / "obm.config.json"


def label_text(button):
    return str(button.get("label") or button.get("name") or "")


def plain(text):
    """A label without the button glyphs (U+E000..U+E0FF) and spaces around them."""
    return "".join(ch for ch in text if not 0xE000 <= ord(ch) <= 0xE0FF).strip()


def slug(text):
    out = "".join(ch.lower() if ch.isalnum() else "_" for ch in plain(text))
    return "_".join(part for part in out.split("_") if part) or "item"


class Game:
    def __init__(self, args, mode, aspect, directory, chapter):
        self.args = args
        self.mode = MODES[mode]
        self.aspect = ASPECTS[aspect]
        self.directory = directory
        self.chapter = chapter
        self.port = free_port()
        self.process = None
        self.log = None

    # -- process -----------------------------------------------------------

    def environment(self):
        settings = {
            "display.window_mode": "windowed",
            "display.window_width": str(self.aspect[1]),
            "display.window_height": str(self.aspect[2]),
            "display.vsync": "false",
            "controls.button_icons": self.args.pad_icons,
        }
        settings.update(self.mode["settings"])
        for item in self.args.set:
            key, _, value = item.partition("=")
            settings[key.strip()] = value.strip()
        env = os.environ.copy()
        for key in ("OPENBLOOD_PROMPTS", "OPENBLOOD_TOUCH_CONTROLS", "OPENBLOOD_INPUT_SCRIPT", "OPENBLOOD_LAUNCHER_PLAY"):
            env.pop(key, None)
        env.update(self.mode["env"])
        env.update({
            "OPENBLOOD_USER_DIR": str(self.directory / "user"),
            "OPENBLOOD_CONFIG": str(self.directory / "obm.config.json"),
            "OPENBLOOD_NO_CRASH_DIALOG": "1",
            "OPENBLOOD_SETTINGS": ";".join(f"{key}={value}" for key, value in settings.items()),
        })
        return env

    def run_once(self, arguments, log_name, timeout=60):
        """Runs the game to completion (the launcher's capture); its exit code."""
        with open(self.directory / f"log_{log_name}.txt", "w") as log:
            try:
                return subprocess.run([str(self.args.binary)] + arguments, cwd=self.directory, env=self.environment(),
                                      stdout=log, stderr=subprocess.STDOUT, timeout=timeout).returncode
            except subprocess.TimeoutExpired:
                return "timeout"

    def start(self, extra=()):
        command = [str(self.args.binary), "--play", "--no-movies", "--debug-server", str(self.port)] + list(extra)
        self.log = open(self.directory / f"log_{self.chapter}.txt", "w")
        self.process = subprocess.Popen(command, cwd=self.directory, env=self.environment(), stdout=self.log,
                                        stderr=subprocess.STDOUT)
        deadline = time.time() + 120
        while time.time() < deadline:
            if self.process.poll() is not None:
                raise TourError(f"the game exited with {self.process.returncode} while starting")
            try:
                self.request("/status", method="GET", timeout=2)
                break
            except (OSError, TourError):
                time.sleep(1)
        else:
            raise TourError("the debug server did not answer")
        # The device line holds for the whole run: the game reads its input
        # from that device and shows its prompts.
        self.lua(f'obm.dev.input("0 100000000 {self.mode["device"]}") return 1')

    def stop(self):
        if not self.process:
            if self.log:
                self.log.close()
            return
        if self.process.poll() is None:
            try:
                self.request("/quit", timeout=5)
            except (OSError, TourError):
                pass
            try:
                self.process.wait(15)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        if self.log:
            self.log.close()
        self.process = None

    def alive(self):
        return self.process is not None and self.process.poll() is None

    # -- debug server ------------------------------------------------------

    def request(self, path, body=None, method="POST", timeout=60, raw=False):
        url = f"http://127.0.0.1:{self.port}{path}"
        data = body.encode() if body is not None else (b"" if method == "POST" else None)
        req = urllib.request.Request(url, data=data, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout + 10) as reply:
                payload = reply.read()
        except urllib.error.HTTPError as error:
            payload = error.read()
            try:
                message = json.loads(payload).get("error", "")
            except ValueError:
                message = payload[:200].decode(errors="replace")
            raise TourError(f"{path}: {error.code} {message}") from None
        if raw:
            return payload
        return json.loads(payload)

    def lua(self, code, timeout=60):
        path = "/lua?" + urllib.parse.urlencode({"timeout": timeout})
        results = self.request(path, code, timeout=timeout).get("results") or []
        return results[0] if results else None

    def frames(self, count):
        self.request(f"/wait?frames={count}", timeout=60)

    def wait_lua(self, expression, seconds):
        """True once the Lua expression is truthy, False after `seconds`."""
        try:
            self.request("/wait?" + urllib.parse.urlencode({"timeout": seconds}), expression, timeout=seconds)
            return True
        except TourError as error:
            if " 504 " in f" {error} ":
                return False
            raise

    def wait_picture(self, seconds=20):
        """Waits until the picture is not black (a loading bar or a fade)."""
        width, height = self.aspect[1], self.aspect[2]
        points = ", ".join(f"{{{int(width * (x + 0.5) / 6)}, {int(height * (y + 0.5) / 6)}}}"
                           for x in range(6) for y in range(6))
        return self.wait_lua(
            "(function() local sum = 0 for _, p in ipairs({" + points + "}) do "
            "local r, g, b = obm.dev.pixel(p[1], p[2]) "
            "if type(r) == 'number' then sum = sum + r + g + b end end return sum > 36 * 3 * 12 end)()", seconds)

    def select_focused(self):
        """Presses Select on the focused button of the open menu."""
        return self.lua("local m = obm.menu.current() if not m then return false end "
                        "for i, b in ipairs(m.buttons) do if b.focused then return obm.menu.select(i) end end "
                        "return obm.menu.select(1)")

    def menu(self):
        text = self.lua(MENU_LUA)
        return json.loads(text) if text else None

    def window(self):
        menu = self.menu()
        return menu["window"] if menu else None

    def screenshot(self, path):
        # window=1: the window as presented, so the touch controls and the
        # other ImGui overlays are in it (the plain shot is the game picture).
        path.write_bytes(self.request("/screenshot?window=1&timeout=30", raw=True, timeout=60))

    def press(self, name, frames=4):
        self.lua(f"obm.dev.press({json.dumps(name)}, {frames}) return 1")

    def confirm(self):
        self.press(self.mode["confirm"], 6)

    def inventory(self):
        self.lua(f"obm.dev.input({json.dumps(self.mode['inventory'])}) return 1")


class Tour:
    """Walks one chapter in one game and records each screen it reaches."""

    def __init__(self, game, directory, results, chapter):
        self.game = game
        self.directory = directory
        self.results = results
        self.chapter = chapter

    # -- recording ---------------------------------------------------------

    def shot(self, name, title, note=""):
        name = f"{self.chapter}.{name}"
        if any(entry["name"] == name for entry in self.results):
            return
        menu = None
        try:
            # A scene that is still loading shows its loading bar.
            self.game.wait_lua("not obm.scene.loading()", 60)
            self.game.frames(20)
            menu = self.game.menu()
        except TourError:
            pass
        file = f"{name}.png"
        try:
            self.game.screenshot(self.directory / file)
        except TourError as error:
            file, note = None, f"no screenshot: {error}"
        window = menu["window"] if menu else ""
        if menu and menu.get("dialog"):
            window += " (dialog)"
        self.results.append({"name": name, "chapter": self.chapter, "title": title, "file": file,
                             "window": window, "note": note})
        print(f"    {name}: {window or '-'}{'  ' + note if note else ''}", flush=True)

    def record(self, name, title, file, note):
        name = f"{self.chapter}.{name}"
        self.results.append({"name": name, "chapter": self.chapter, "title": title, "file": file,
                             "window": "", "note": note})
        print(f"    {name}", flush=True)

    def missing(self, name, title, note):
        name = f"{self.chapter}.{name}"
        self.results.append({"name": name, "chapter": self.chapter, "title": title, "file": None,
                             "window": "", "note": note})
        print(f"    {name}: MISSING {note}", flush=True)

    # -- menus -------------------------------------------------------------

    def signature(self):
        menu = self.game.menu()
        if not menu:
            return None
        return (menu.get("window"), menu.get("subwindow"), menu.get("dialog"), menu.get("depth"))

    def wait_window(self, names, seconds=60):
        names = [names] if isinstance(names, str) else list(names)
        condition = " or ".join(f"m.window == {json.dumps(name)}" for name in names)
        return self.game.wait_lua(f"(function() local m = obm.menu.current() return m and ({condition}) end)()",
                                  seconds)

    def wait_change(self, before, seconds=8):
        deadline = time.time() + seconds
        while time.time() < deadline:
            if self.signature() != before:
                self.game.frames(10)
                return True
            self.game.frames(5)
        return False

    def select(self, label):
        ok = self.game.lua(f"return obm.menu.select({json.dumps(label)})")
        return bool(ok)

    def back(self, to=None, seconds=8):
        """Back until the window is `to` (or once)."""
        for _ in range(4):
            before = self.signature()
            self.game.lua("return obm.menu.back()")
            if not self.wait_change(before, seconds):
                # Some dialogs have no back with keyboard prompts (only
                # SELECT, on OK): take their focused button.
                menu = self.game.menu()
                if menu and menu.get("dialog"):
                    self.game.select_focused()
                    self.wait_change(before, seconds)
            if to is None or self.game.window() == to:
                return True
        return to is None

    def visit(self, label, name, title=None, settle=0):
        """Selects `label`, records the screen it opens and comes back."""
        before = self.signature()
        if not self.select(label):
            self.missing(name, title or plain(label), f"no button {plain(label)!r} in {before and before[0]}")
            return False
        if not self.wait_change(before):
            return False
        if settle:
            self.game.frames(settle)
        self.shot(name, title or plain(label))
        self.back(before[0])
        return True

    def buttons(self):
        menu = self.game.menu() or {}
        out = []
        for index, button in enumerate(menu.get("buttons") or [], 1):
            text = plain(label_text(button))
            if not text or not button.get("enabled", True):
                continue
            if any(text.upper().startswith(skip) for skip in SKIP_LABELS):
                continue
            out.append((index, text))
        return out

    def visit_all(self, prefix, title):
        """Records the open menu and each screen its buttons open, one level down."""
        self.shot(prefix, title)
        home = self.signature()
        for index, text in self.buttons():
            if self.signature() != home:
                self.back(home[0])
            before = self.signature()
            self.select(index)
            if not self.wait_change(before, 4):
                continue
            self.shot(f"{prefix}.{slug(text)}", f"{title} › {text}")
            self.back(home[0])

    def confirm_until(self, condition, seconds, every=5):
        """Presses confirm every few seconds until the Lua condition holds."""
        deadline = time.time() + seconds
        while time.time() < deadline:
            if self.game.wait_lua(condition, every):
                return True
            self.game.confirm()
        return False


# -- chapters ---------------------------------------------------------------

MENU_IS = "(function() local m = obm.menu.current() return m and m.window == {} end)()"
HAS_BUTTON = ("(function() local m = obm.menu.current() if not m then return false end "
              "for _, b in ipairs(m.buttons) do if (b.label or ''):find({}, 1, true) then return true end end "
              "return false end)()")


def to_main_menu(tour):
    """From the profile menu, loads the tour's profile and waits for the main menu."""
    if not tour.wait_window(("ProfileMenu", "MainMenu"), 120):
        tour.confirm_until(MENU_IS.format('"ProfileMenu"'), 60)
    if tour.game.window() == "ProfileMenu":
        before = tour.signature()
        tour.select("LOAD")
        tour.wait_change(before)
        tour.game.wait_lua(HAS_BUTTON.format(json.dumps(PROFILE)), 10)
        tour.select(PROFILE) or tour.select(1)
    if not tour.wait_window("MainMenu", 60):
        raise TourError("the main menu did not open")
    # The background fades in and the entries slide in.
    tour.game.frames(240)


def chapter_frontend(tour):
    if not tour.wait_window("ProfileMenu", 120):
        tour.confirm_until(MENU_IS.format('"ProfileMenu"'), 60)
    tour.game.frames(60)
    tour.shot("profile", "Profile menu")
    before = tour.signature()
    if tour.select("NEW") and tour.wait_change(before):
        tour.shot("new_profile", "New profile")
        inner = tour.signature()
        if tour.select("CREATE") and tour.wait_change(inner, 4):
            tour.shot("new_profile.empty", "New profile › empty name")
        tour.back("ProfileMenu")
    before = tour.signature()
    if tour.select("DELETE") and tour.wait_change(before):
        # It looks for the profiles first.
        tour.game.wait_lua(HAS_BUTTON.format(json.dumps(PROFILE)), 10)
        tour.shot("delete_profile", "Delete profile")
        inner = tour.signature()
        if (tour.select(PROFILE) or tour.select(1)) and tour.wait_change(inner, 4):
            tour.shot("delete_profile.confirm", "Delete profile › confirm")
        tour.back("ProfileMenu")
    before = tour.signature()
    if tour.select("LOAD") and tour.wait_change(before):
        tour.game.wait_lua(HAS_BUTTON.format(json.dumps(PROFILE)), 10)
        tour.shot("load_profile", "Load profile")
        tour.back("ProfileMenu")
    to_main_menu(tour)
    tour.shot("main", "Main menu")
    tour.visit("CREDITS", "credits", "Credits")
    tour.visit("START GAME", "difficulty", "Difficulty")
    # Last, as it keeps the game's input until it closes: OPTIONS opens the
    # launcher's settings over the game (ImGui, so only window pictures show it).
    if tour.game.window() != "MainMenu":
        tour.back("MainMenu")
    if tour.select("OPTIONS"):
        tour.game.frames(60)
        tour.shot("options", "Options (settings over the game)")
    else:
        tour.missing("options", "Options (settings over the game)", "no OPTIONS")


def chapter_mission(tour):
    game = tour.game
    to_main_menu(tour)
    tour.select("START GAME")
    tour.wait_window("DifficultySelectMenu", 20)
    tour.select("NORMAL")
    started = tour.confirm_until("obm.scene.is_gameplay()", 300, every=8)
    if not started:
        raise TourError("M00 did not start")
    if tour.wait_window("TrainingBriefing", 60):
        game.frames(30)
        tour.shot("training", "Training hint")
        before = tour.signature()
        if tour.select("NEXT") and tour.wait_change(before, 4):
            tour.shot("training.next", "Training hint › next page")
    else:
        tour.missing("training", "Training hint", "no TrainingBriefing")
    # The pause menu and its pages. Hints keep coming at the start; close them.
    paused = False
    for _ in range(12):
        if game.window() and game.window() != "IngameMenu":
            tour.back()
            game.frames(30)
            continue
        if game.lua("return obm.menu.pause()") and tour.wait_window("IngameMenu", 10):
            paused = True
            break
        game.frames(60)
    if paused:
        game.frames(30)
        tour.shot("pause", "Pause menu")
        for label, name, title in (("SAVE GAME", "pause.save", "Pause › Save game"),
                                   ("LOAD GAME", "pause.load", "Pause › Load game"),
                                   ("QUIT", "pause.quit", "Pause › Quit")):
            # The save and load pages look for the saves first.
            tour.visit(label, name, title, settle=300)
        game.lua("return obm.menu.resume()")
        game.frames(60)
    else:
        tour.missing("pause", "Pause menu", "the game did not pause")
    tour.shot("gameplay", "Gameplay HUD")
    # The map and the inventory.
    game.press(game.mode["map"], 4)
    game.frames(90)
    tour.shot("map", "Map")
    game.press(game.mode["map"], 4)
    game.frames(60)
    # The end of the mission, up to save and continue.
    for _ in range(5):
        if game.window() is None:
            break
        tour.back()
    game.lua("obm.mission.complete() return 1")
    seen = set()
    deadline = time.time() + 300
    while time.time() < deadline:
        menu = game.menu()
        scene = game.lua("return obm.scene.name()") or ""
        window = (menu or {}).get("window")
        key = window or (scene if "news" in scene.lower() else None)
        if key and key not in seen and window != "TrainingBriefing":
            seen.add(key)
            # The scene fades in.
            game.wait_picture()
            game.frames(60)
            tour.shot(f"end.{slug(key)}", f"End of mission › {key}")
            if window == "SaveCompleteMenu":
                break
            # Look again: a dialog may have moved on by itself.
            continue
        if window == "TrainingBriefing":
            tour.back()
        elif window:
            game.select_focused()
        else:
            game.confirm()
        game.frames(150)
    else:
        tour.missing("end.save_and_continue", "Save and continue", "not reached in 300 s")


def chapter_premission(tour):
    game = tour.game
    to_main_menu(tour)
    game.lua('obm.scene.load("M01\\\\M01_premission.gms") return 1')
    if not tour.confirm_until(MENU_IS.format('"BriefingStandalone"'), 120, every=6):
        raise TourError("M01's briefing did not open")
    game.frames(60)
    tour.shot("briefing", "Briefing")
    tour.visit("OBJECTIVES", "briefing.objectives", "Briefing › Objectives")
    before = tour.signature()
    if not (tour.select("SELECT WEAPONS") and tour.wait_change(before)):
        raise TourError("weapon selection did not open")
    tour.shot("weapons", "Weapon selection")
    game.press(game.mode["down"], 3)
    game.frames(30)
    tour.shot("weapons.second", "Weapon selection › second weapon")
    before = tour.signature()
    if tour.select("UPGRADE") and tour.wait_change(before):
        tour.shot("custom", "Custom weapons")
        custom = tour.signature()
        if tour.select(1) and tour.wait_change(custom):
            tour.shot("custom.upgrades", "Custom weapons › handgun upgrades")
            upgrades = tour.signature()
            if tour.select("DETAILS") and tour.wait_change(upgrades):
                tour.shot("custom.details", "Custom weapons › details")
            tour.back(custom[0])
        if tour.select("MISC") and tour.wait_change(custom):
            tour.shot("custom.misc", "Custom weapons › misc equipment")
            tour.back(custom[0])
        tour.back("WeaponSelectMenu")
    else:
        tour.missing("custom", "Custom weapons", "no UPGRADE")
    # A shotgun makes the start mission dialog ask about the weapons 47
    # cannot hide.
    tour.select("SP12")
    game.frames(20)
    before = tour.signature()
    if not (tour.select("START MISSION") and tour.wait_change(before)):
        raise TourError("START MISSION did nothing")
    tour.shot("start_mission", "Start mission")
    # M01 itself: the inventory (M00 has nothing to carry) and the HUD.
    tour.select("START")
    if not tour.confirm_until("obm.scene.is_gameplay()", 300, every=8):
        raise TourError("M01 did not start")
    for _ in range(30):
        if game.lua("return obm.cutscene.playing()"):
            game.lua("obm.cutscene.skip() return 1")
        elif game.window():
            tour.back()
        else:
            break
        game.frames(100)
    game.frames(300)
    tour.shot("m01", "M01 HUD")
    game.inventory()
    game.frames(30)
    tour.shot("m01.inventory", "M01 inventory")


# The launcher's screens, which --launcher-capture draws and saves.
LAUNCHER_SCREENS = [
    ("main", "Launcher"),
    ("missions", "Launcher › Missions"),
    ("contracts", "Launcher › Contracts"),
    ("mods", "Launcher › Mods"),
    ("settings:display", "Launcher › Settings › Display"),
    ("settings:graphics", "Launcher › Settings › Graphics"),
    ("settings:audio", "Launcher › Settings › Audio"),
    ("settings:gameplay", "Launcher › Settings › Gameplay"),
    ("settings:controls", "Launcher › Settings › Controls"),
    ("settings:buttons", "Launcher › Settings › Buttons"),
    ("settings:files", "Launcher › Settings › Files"),
    ("bindings", "Launcher › Bindings"),
]


def chapter_launcher(tour):
    for screen, title in LAUNCHER_SCREENS:
        name = slug(screen)
        file = tour.directory / f"launcher.{name}.png"
        file.unlink(missing_ok=True)
        code = tour.game.run_once(["--launcher", screen, "--launcher-capture", str(file)], f"launcher_{name}")
        if file.exists():
            tour.record(name, title, file.name, "")
        else:
            tour.missing(name, title, f"no capture (exit {code})")


CHAPTERS = {
    "launcher": chapter_launcher,
    "frontend": chapter_frontend,
    "mission": chapter_mission,
    "premission": chapter_premission,
}
# Chapters that run in the game; the launcher's starts no game of its own.
GAME_CHAPTERS = ("frontend", "mission", "premission")


# -- running ------------------------------------------------------------------

def prepare_profile(args, out):
    """Creates the tour's profile once (--create-profile) for every variant to copy."""
    directory = out / "_profile"
    if directory.exists():
        shutil.rmtree(directory)
    directory.mkdir(parents=True)
    (directory / "user").mkdir()
    shutil.copyfile(args.config, directory / "obm.config.json")
    game = Game(args, "controller", "16x9", directory, "profile")
    try:
        game.start(["--profile", PROFILE, "--create-profile"])
        game.wait_lua(MENU_IS.format('"MainMenu"'), 120)
    finally:
        game.stop()
    files = list((directory / "user").rglob("*.obmprofile.json"))
    if not files:
        raise TourError("the game created no profile")
    return [(path.relative_to(directory / "user"), path.read_bytes()) for path in files]


def run_variant(args, mode, aspect, out, profile):
    variant = f"{mode}-{aspect}"
    directory = out / variant
    if directory.exists():
        shutil.rmtree(directory)
    (directory / "user").mkdir(parents=True)
    shutil.copyfile(args.config, directory / "obm.config.json")
    # Reuse the texture cache, which only speeds up loading.
    cache = args.config.parent / "texturecache"
    if cache.is_dir():
        (directory / "user/texturecache").symlink_to(cache)
    results = []
    for chapter in args.chapters:
        print(f"  {variant} {chapter}", flush=True)
        # Each chapter starts from the same profile.
        for relative, data in profile:
            (directory / "user" / relative).parent.mkdir(parents=True, exist_ok=True)
            (directory / "user" / relative).write_bytes(data)
        game = Game(args, mode, aspect, directory, chapter)
        tour = Tour(game, directory, results, chapter)
        try:
            if chapter in GAME_CHAPTERS:
                game.start()
            CHAPTERS[chapter](tour)
        except (TourError, OSError, ValueError) as error:
            alive = game.alive()
            tour.missing("stopped", f"{chapter}: stopped", f"{error}{'' if alive else ' (the game exited)'}")
            if alive:
                tour.shot("stopped_at", f"{chapter}: where it stopped")
        finally:
            game.stop()
    (directory / "results.json").write_text(json.dumps(results, indent=1))
    return results


PAGE = """<!doctype html>
<html><head><meta charset="utf-8"><title>Menu screenshots</title>
<style>
body { font: 13px -apple-system, system-ui, sans-serif; margin: 16px; background: #111; color: #ddd; }
h1 { font-size: 18px; } h2 { font-size: 15px; margin-top: 28px; border-bottom: 1px solid #333; }
table { border-collapse: collapse; } th, td { padding: 4px 6px; vertical-align: top; }
th { text-align: left; font-weight: 600; position: sticky; top: 0; background: #111; }
td.name { width: 180px; } td.name small { color: #888; display: block; }
img.thumb { width: 260px; cursor: zoom-in; border: 1px solid #333; display: block; }
img.thumb.cur { outline: 2px solid #4af; }
.missing { width: 260px; height: 80px; border: 1px dashed #844; color: #c66; padding: 6px; box-sizing: border-box; }
.note { color: #c96; max-width: 260px; } .win { color: #888; }
#view { position: fixed; inset: 0; background: rgba(0,0,0,.92); display: none; align-items: center;
        justify-content: center; flex-direction: column; }
#view img { max-width: 96vw; max-height: 88vh; image-rendering: auto; }
#view div { margin-top: 8px; }
</style></head><body>
<h1>Menu screenshots</h1>
<p>__SUMMARY__ Click a picture for full size; arrows move between variants (left, right) and screens (up, down); Esc closes.</p>
__BODY__
<div id="view"><img id="big"><div id="cap"></div></div>
<script>
const cells = [...document.querySelectorAll('img.thumb')];
const view = document.getElementById('view'), big = document.getElementById('big'), cap = document.getElementById('cap');
let cur = null;
function show(img) {
  if (!img) return;
  if (cur) cur.classList.remove('cur');
  cur = img; img.classList.add('cur');
  big.src = img.src; cap.textContent = img.dataset.caption; view.style.display = 'flex';
  img.scrollIntoView({block: 'nearest'});
}
cells.forEach(img => img.onclick = () => show(img));
view.onclick = () => view.style.display = 'none';
document.onkeydown = e => {
  if (!cur || view.style.display != 'flex') return;
  const r = +cur.dataset.row, c = +cur.dataset.col;
  const at = (r2, c2) => document.querySelector(`img.thumb[data-row="${r2}"][data-col="${c2}"]`);
  let next = null;
  if (e.key == 'Escape') { view.style.display = 'none'; return; }
  if (e.key == 'ArrowRight') for (let c2 = c + 1; c2 < 32 && !next; c2++) next = at(r, c2);
  if (e.key == 'ArrowLeft') for (let c2 = c - 1; c2 >= 0 && !next; c2--) next = at(r, c2);
  if (e.key == 'ArrowDown') for (let r2 = r + 1; r2 < 9999 && !next; r2++) { next = at(r2, c); if (!document.querySelector(`[data-row="${r2}"]`)) break; }
  if (e.key == 'ArrowUp') for (let r2 = r - 1; r2 >= 0 && !next; r2--) next = at(r2, c);
  if (next) { show(next); e.preventDefault(); }
};
</script></body></html>
"""


def write_page(out, variants):
    """index.html: one row per screen, one column per variant."""
    order, titles = [], {}
    by_variant = {}
    for variant in variants:
        path = out / variant / "results.json"
        entries = json.loads(path.read_text()) if path.exists() else []
        by_variant[variant] = {entry["name"]: entry for entry in entries}
        for entry in entries:
            if entry["name"] not in titles:
                order.append(entry["name"])
                titles[entry["name"]] = (entry["chapter"], entry["title"])
    columns = "".join(
        f"<th>{html.escape(MODES[v.split('-')[0]]['label'])}<br><span class='win'>{ASPECTS[v.split('-')[1]][0]}</span></th>"
        for v in variants)
    body, chapter, row = [], None, 0
    shots = missing = 0
    for name in order:
        if titles[name][0] != chapter:
            if chapter is not None:
                body.append("</table>")
            chapter = titles[name][0]
            body.append(f"<h2>{html.escape(chapter)}</h2><table><tr><th></th>{columns}</tr>")
        cells = []
        for col, variant in enumerate(variants):
            entry = by_variant[variant].get(name)
            if entry and entry.get("file"):
                shots += 1
                caption = f"{titles[name][1]} — {MODES[variant.split('-')[0]]['label']} {ASPECTS[variant.split('-')[1]][0]}"
                if entry.get("window"):
                    caption += f" — {entry['window']}"
                src = urllib.parse.quote(f"{variant}/{entry['file']}")
                cell = (f"<img class='thumb' loading='lazy' src='{src}' data-row='{row}' data-col='{col}' "
                        f"data-caption='{html.escape(caption, quote=True)}'>"
                        f"<span class='win'>{html.escape(entry.get('window') or '')}</span>")
                if entry.get("note"):
                    cell += f"<div class='note'>{html.escape(entry['note'])}</div>"
            else:
                missing += 1
                note = entry.get("note") if entry else "not reached"
                cell = f"<div class='missing'>{html.escape(note or 'not reached')}</div>"
            cells.append(f"<td>{cell}</td>")
        body.append(f"<tr><td class='name'>{html.escape(titles[name][1])}<small>{html.escape(name)}</small></td>"
                    f"{''.join(cells)}</tr>")
        row += 1
    if chapter is not None:
        body.append("</table>")
    summary = f"{len(order)} screens, {shots} pictures, {missing} missing."
    page = PAGE.replace("__SUMMARY__", html.escape(summary)).replace("__BODY__", "\n".join(body))
    (out / "index.html").write_text(page)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--modes", default=",".join(MODES), help="comma-separated: " + ", ".join(MODES))
    parser.add_argument("--aspects", default=",".join(ASPECTS), help="comma-separated: " + ", ".join(ASPECTS))
    parser.add_argument("--chapters", default=",".join(CHAPTERS), help="comma-separated: " + ", ".join(CHAPTERS))
    parser.add_argument("--output", type=Path, default=None, help="default build/menu-screenshots/<time>")
    parser.add_argument("--config", type=Path, default=None, help="obm.config.json to copy (default: the user's)")
    parser.add_argument("--binary", type=Path, default=GAME)
    parser.add_argument("--pad-icons", default="xbox", choices=("xbox", "playstation", "auto"),
                        help="controls.button_icons for every mode (default xbox)")
    parser.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                        help="another setting for every run, as OPENBLOOD_SETTINGS takes it")
    parser.add_argument("--page-only", action="store_true", help="rewrite index.html for --output and exit")
    parser.add_argument("--open", action="store_true", help="open index.html when done")
    args = parser.parse_args()

    modes = [m.strip() for m in args.modes.split(",") if m.strip()]
    aspects = [a.strip() for a in args.aspects.split(",") if a.strip()]
    args.chapters = [c.strip() for c in args.chapters.split(",") if c.strip()]
    for value, table, what in [(m, MODES, "mode") for m in modes] + [(a, ASPECTS, "aspect") for a in aspects] + \
            [(c, CHAPTERS, "chapter") for c in args.chapters]:
        if value not in table:
            parser.error(f"unknown {what} {value!r}")
    variants = [f"{mode}-{aspect}" for mode in modes for aspect in aspects]
    # Absolute: each game runs in its variant's directory.
    out = (args.output or ROOT / "build/menu-screenshots" / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")).resolve()
    args.binary = args.binary.resolve()
    out.mkdir(parents=True, exist_ok=True)
    if args.page_only:
        variants = [v for v in variants if (out / v / "results.json").exists()]
        print(write_page(out, variants))
        return 0
    if not args.binary.exists():
        parser.error(f"no game at {args.binary}; build it first")
    args.config = (args.config or default_config()).resolve()
    if not args.config.exists():
        parser.error(f"no config at {args.config}; pass --config")
    print(f"output: {out}", flush=True)
    started = time.time()
    profile = []
    if any(chapter in GAME_CHAPTERS for chapter in args.chapters):
        print("  creating the profile", flush=True)
        profile = prepare_profile(args, out)
    for variant in variants:
        mode, aspect = variant.split("-")
        run_variant(args, mode, aspect, out, profile)
        write_page(out, [v for v in variants if (out / v / "results.json").exists()])
    summary = write_page(out, variants)
    print(f"{summary} {time.time() - started:.0f} s. {out / 'index.html'}")
    if args.open:
        subprocess.run(["open" if sys.platform == "darwin" else "xdg-open", str(out / "index.html")])
    return 0


if __name__ == "__main__":
    sys.exit(main())
