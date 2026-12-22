"""Run an isolated, instrumented level playtest. No Blender imports in this process."""
import http.client
import json
import math
import os
from pathlib import Path
import socket
import subprocess
import sys
import time


def request(port, endpoint, body="", timeout=6):
    client = http.client.HTTPConnection("127.0.0.1", port, timeout=timeout)
    try:
        client.request("POST", "/" + endpoint, body.encode())
        response = client.getresponse()
        raw = response.read()
        if response.status == 200 and endpoint.startswith("screenshot") and raw.startswith(b"\x89PNG"):
            return raw
        result = json.loads(raw)
        if not result.get("ok"):
            raise RuntimeError(result.get("error", endpoint))
        return result
    finally:
        client.close()


class Run:
    def __init__(self, path):
        self.root = path.parent
        self.plan = json.loads(path.read_text(encoding="utf-8"))
        self.issues, self.samples = [], {}
        self.patrols = {}
        self.current = ""
        self.proc = None
        self.shots = []

    def progress(self, stage, obj=""):
        self.current = obj
        self.stage = stage
        tmp = self.root / "progress.tmp"
        tmp.write_text(json.dumps(dict(stage=stage, object=obj, issues=self.issues, screenshots=self.shots,
                                       samples=self.samples, patrols=self.patrols), indent=2), encoding="utf-8")
        tmp.replace(self.root / "progress.json")

    def issue(self, message, obj=None, severity="error"):
        self.issues.append(dict(object=self.current if obj is None else obj, severity=severity, message=message))

    def lua(self, body):
        return request(self.port, "lua", body)["results"]

    def shot(self, **details):
        path = self.root / f"{len(self.shots)+1:03}.png"
        path.write_bytes(request(self.port, "screenshot"))
        self.shots.append(dict(file=path.name, stage=self.stage, object=self.current, **details))

    def prepare_rehearsal(self):
        # Only the disposable test copy receives this hook. Exercise normal
        # mission handlers without requiring a playthrough or an actor death.
        key = self.plan["level"]
        path = self.root/"mods"/key/"levels"/key/"mission.lua"
        code = path.read_text(encoding="utf-8")
        token = "obm.mission.define {"
        if "local editorContract = "+token in code:
            code += "\nlocal rehearsal = editorContract\n"
        else:
            if token not in code:
                raise ValueError("No generated mission for exit rehearsal")
            code = code.replace(token,"local rehearsal = "+token,1)
        path.write_text(code+"""
local checked, delay = false, 0
obm.on("frame", function(dt)
  if checked or not rehearsal.started or rehearsal.ended then return end
  delay = delay-dt
  if delay>0 then return end
  delay = .4
  if not obm.level.load_json("rehearse.json") then return end
  checked = true
  for _,t in ipairs(rehearsal.targets) do
    if t.ref and not t.dead then rehearsal:killed(t.ref) end
  end
end)
""", encoding="utf-8")

    def escape(self):
        self.progress("Rehearsing escape")
        (self.root/"mods"/self.plan["level"]/"rehearse.json").write_text("true",encoding="utf-8")
        self.wait(1)
        exits = [i for i in self.lua("return obm.world.map_icons()")[0] if i["kind"]=="exit"]
        if not exits:
            self.issue("No exit marker after simulated targets")
            return
        x,y,z = (float(exits[0][k]) for k in ("x","y","z"))
        self.lua(f"assert(obm.world.set_pos(obm.player.get().ref,{x},{y},{z}))")
        self.wait(.7)
        actions = self.lua("return obm.player.actions()")[0] or []
        self.shot(actions=actions)
        for row in actions:
            if row["ref"]==exits[0]["ref"] or "escape" in str(row).lower():
                if row["index"]==1:
                    request(self.port, "input", "0 185 keyboard 1\n1 38 E")
                else:
                    self.lua(f'assert(obm.player.do_action({int(row["index"])}))')
                break
        else:
            self.issue("Escape unavailable after simulated targets. Check required goals and exit placement",severity="warning")
            return
        for _ in range(24):
            self.wait(.25)
            # Standalone missions return to the launcher without a stock
            # rating screen. Their outcome is visible in the engine log.
            log = (self.root/"engine.log").read_text(encoding="utf-8", errors="replace")
            if "mods: stock mission complete" in log or "mission: outcome complete" in log:
                self.shot(outcome={"result":"complete"})
                return
            result = self.lua("return obm.mission.outcome()")
            if result and result[0]:
                if result[0]["result"]!="complete":
                    self.issue("Mission failed on exit")
                self.shot(outcome=result[0])
                return
        self.issue("No mission outcome observed after using the exit")

    def wait(self, duration):
        until = time.monotonic() + duration
        while time.monotonic() < until:
            if (self.root / "stop").exists():
                raise RuntimeError("Playtest cancelled")
            if self.proc.poll() is not None:
                raise RuntimeError(f"Game exited with code {self.proc.returncode}")
            time.sleep(.1)

    def start(self):
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            self.port = sock.getsockname()[1]
        profile = self.root / "profile"
        profile.mkdir()
        source = self.plan["source"]
        game = dict(pc_install=source, version="pc") if Path(source).is_dir() else dict(disc=source, version="ps2")
        config = dict(game=game, mods=dict(configs={"openblood.interaction":dict(gaze=True, outline=True)}))
        (profile / "obm.config.json").write_text(json.dumps(config), encoding="utf-8")
        env = dict(os.environ, OPENBLOOD_USER_DIR=str(profile), OPENBLOOD_MODS_DIR=str(self.root / "mods"),
                   OPENBLOOD_ONLY_MODS="1", OPENBLOOD_ENABLE_MOD=self.plan["mod"], OPENBLOOD_LAUNCHER_PLAY="quick",
                   OPENBLOOD_LAUNCHER_MISSION="13", OPENBLOOD_DEBUG_SERVER=str(self.port),
                   OPENBLOOD_NO_MOVIES="1", OPENBLOOD_EDITOR_SKIP_BRIEFING="1", OPENBLOOD_NO_CRASH_DIALOG="1")
        exe = Path(self.plan["exe"])
        with (self.root / "engine.log").open("wb") as log:
            self.proc = subprocess.Popen([str(exe)], cwd=exe.parent, env=env, stdout=log, stderr=log)
        deadline = time.monotonic() + 120
        while time.monotonic() < deadline:
            self.wait(.5)
            try:
                status = request(self.port, "status", timeout=2)
            except (OSError, RuntimeError):
                continue
            if status.get("gameplay"):
                self.wait(1)
                if self.lua("return obm.level.active()")[0] != self.plan["level"]:
                    raise ValueError("Unexpected level loaded")
                return
        raise TimeoutError("No gameplay after 120 seconds")

    def inspect(self):
        self.progress("Checking map and inventory")
        self.shot(inventory=self.lua("return obm.player.inventory()")[0])
        targets, exits, items = self.lua("""
local t,e=0,0
for _,i in ipairs(obm.world.map_icons()) do
 if i.kind=="target" then t=t+1 elseif i.kind=="exit" then e=e+1 end
end
return t,e,#obm.player.inventory()""")
        if targets != self.plan["targets"] or not exits:
            self.issue(f"Map has {targets} target(s) and {exits} exit(s)")
        if not items:
            self.issue("Empty starting inventory", severity="warning")
        self.progress("Observing patrols")
        # Sample independently of the interaction pass so the player does
        # not disturb a routine by entering its restricted area.
        actors = self.plan["actors"]
        seen = {key:set() for key in actors}
        end = time.monotonic() + self.plan["seconds"]
        while True:
            rows = self.lua("""local r={}
for _,a in ipairs(obm.world.actors()) do
 if a.name and a.x then r[a.name]={a.x,a.y,a.z} end
end return r""")[0] or {}
            for key, entry in actors.items():
                if key not in rows:
                    continue
                self.samples[key] = rows[key]
                for i, p in enumerate(entry["points"]):
                    if math.dist(p, rows[key]) < 100:
                        seen[key].add(i)
            if time.monotonic() >= end:
                break
            self.wait(.45)
        for key, entry in actors.items():
            total = len(entry["points"])
            missing = [i+1 for i in range(total) if i not in seen[key]]
            if total:
                self.patrols[key] = dict(total=total, missed=missing)
            if key not in self.samples:
                self.issue("Actor missing from runtime", entry["name"])
            elif total and len(seen[key]) != total:
                self.issue(f"Observed {len(seen[key])}/{total} stops. First unseen stop {missing[0]}", entry["name"], "warning")
        for item in self.plan["checks"]:
            self.progress("Approaching " + item["role"].lower(), item["name"])
            xyz = ",".join(str(float(v)) for v in item["pos"])
            if not self.lua(f"return obm.world.set_pos(obm.player.get().ref,{xyz})")[0]:
                self.issue("Could not place player at approach point")
                continue
            aim = ",".join(str(float(v)) for v in item["aim"])
            self.lua(f"obm.player.face({aim})")
            self.wait(.65)
            if item["role"]=="DOOR":
                x,y,z = item["pos"]
                tx,ty,tz = item["aim"]
                self.lua(f"obm.camera.set_override({x},{y+150},{z},{tx},{ty+105},{tz},1,{{render_only=true}})")
                self.wait(.1)
            actions = self.lua("return obm.player.actions()")[0] or []
            self.shot(actions=actions)
            if item["role"] in {"DISGUISE","PICKUP"} and not actions:
                self.issue("No action at approach point",severity="warning")
            if item["role"] != "DOOR":
                continue
            door = self.lua('return obm.world.ref("Door_' + item["id"] + '")')[0]
            if not door:
                self.issue("Missing door controller")
                self.lua("obm.camera.clear_override()")
                continue
            d = self.lua(f"return obm.world.door({door})")[0]
            if not d:
                self.issue("Door was not bound")
                self.lua("obm.camera.clear_override()")
                continue
            for action, expected in (("open", True), ("close", False)):
                if not self.lua(f'return obm.world.set_door({door},"{action}")')[0]:
                    self.issue("Could not " + action + " door")
                    break
                for _ in range(25):
                    self.wait(.12)
                    pct = abs(self.lua(f"return obm.world.door({door}).openness")[0])
                    if (pct >= .99 if expected else pct <= .01):
                        break
                else:
                    nearby = self.lua(f"""local list={{}}
for _,ref in ipairs(obm.world.actors_near({aim},180)) do
 local a=obm.world.actor(ref)
 if a then list[#list+1]=a.name end
end return list""")[0] or []
                    suffix = " with nearby actors " + ", ".join(nearby) if nearby else ""
                    self.issue("Door did not finish " + action + suffix, severity="warning")
                self.shot(command=action,openness=pct)
            self.lua("obm.camera.clear_override()")
        self.progress("Checking mission state")
        outcome = self.lua("return obm.mission.outcome()")
        if outcome and outcome[0] and outcome[0]["result"]=="fail":
            self.issue("Mission failed during checks")
        self.shot()
        if self.plan.get("test_exit"):
            self.escape()

    def run(self):
        self.progress("Loading level")
        try:
            if self.plan.get("test_exit"):
                self.prepare_rehearsal()
            self.start()
            self.inspect()
        except Exception as exc:
            self.issue(str(exc))
        finally:
            if self.proc and self.proc.poll() is None:
                try:
                    request(self.port, "quit", timeout=2)
                    self.proc.wait(timeout=6)
                except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired):
                    self.proc.terminate()
                    try:
                        self.proc.wait(timeout=4)
                    except subprocess.TimeoutExpired:
                        self.proc.kill()
                        self.proc.wait()
            crash = self.root / "profile/crash.txt"
            if crash.exists():
                lines = crash.read_text(errors="replace").splitlines()
                self.issue(lines[0] if lines else "The port crashed. See engine.log")
            self.progress("Finished", self.current)
        return int(any(i["severity"]=="error" for i in self.issues))


if __name__ == "__main__":
    sys.exit(Run(Path(sys.argv[1]).resolve()).run())
