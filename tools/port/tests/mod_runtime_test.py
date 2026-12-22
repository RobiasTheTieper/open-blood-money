"""Production VM tests. Run via CTest with the linked headless driver."""
import argparse
import json
import os
import re
from pathlib import Path
import subprocess
import shutil
import tempfile
import wave
import zipfile


def package(root, name, source, **entry):
    folder = root / name
    scripts = folder / "scripts"
    scripts.mkdir(parents=True)
    (folder / "mod.json").write_text(json.dumps({
        "id": name, "name": name,
        "entry": {"lua": "scripts/main.lua", **entry},
    }))
    (scripts / "main.lua").write_text(source)
    return scripts


PORT = Path(__file__).resolve().parents[3] / "port"


def shipped(executable):
    """Load each shipped entry as an ordinary package, regardless of its launcher defaults."""
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        mods, builtin, bundled, user = (root / n for n in ("mods", "builtin", "bundled", "user"))
        for path in (mods, builtin, bundled, user):
            path.mkdir()
        # The contract library deliberately lives outside the built-in folder.
        shutil.copytree(PORT / "builtin_mods/contracts", mods / "library")
        for folder in ("builtin_mods", "bundled_mods", "mods/examples"):
            for script in sorted((PORT / folder).glob("*/scripts/main.lua")):
                source = script.parent.parent
                manifest = json.loads((source / "mod.json").read_text())
                name = manifest["id"]
                mode = manifest.get("gamemode", {}).get("id", name)
                env = {k: v for k, v in os.environ.items() if not k.startswith("OPENBLOOD_")}
                env.update(OPENBLOOD_MODS_DIR=str(mods), OPENBLOOD_BUILTIN_MODS_DIR=str(builtin),
                           OPENBLOOD_BUNDLED_MODS_DIR=str(bundled), OPENBLOOD_USER_DIR=str(user),
                           OPENBLOOD_ENABLE_MOD=name, OPENBLOOD_GAMEMODE=mode)
                shutil.copytree(source, mods / "package")
                (root / "contract.lua").write_text("assert(obm.dev and obm.mods.current() == " + json.dumps(name) + ")")
                subprocess.run([executable, name], env=env, cwd=root, check=True, timeout=30)
                shutil.rmtree(mods / "package")


def create_wave(path, frames):
    with wave.open(str(path), "wb") as track:
        track.setparams((1, 2, 8000, 0, "NONE", ""))
        track.writeframes(bytes(frames * 2))


def device_package(path):
    """Produce the same standalone ZIP exercised by the live audio run."""
    with tempfile.TemporaryDirectory() as work:
        wav = Path(work) / "device-silence.wav"
        create_wave(wav, 8000)
        path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, "x", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("mod.json", json.dumps({
                "id": "test.device", "name": "Lua device check", "entry": {"lua": "scripts/main.lua"},
            }))
            archive.write(Path(__file__).with_name("mod_device.lua"), "scripts/main.lua")
            archive.write(PORT / "builtin_mods/workbench/scripts/builder.lua", "scripts/builder.lua")
            archive.write(wav, wav.name)


def public_calls(executable):
    """Call every symbol with fixtures and unexpected input in a private host."""
    cases = Path(__file__).with_name("mod_calls.lua").read_text(encoding="utf-8")
    sdk = (PORT / "modsdk/obm.lua").read_text(encoding="utf-8")
    names = set(re.findall(r"^function obm\.([\w.]+)\(", sdk, re.M)) | {"log"}
    covered = set(re.findall(r'^check\(\s*"([\w.]+)"', cases, re.M))
    # Run the same expressions shown in the in-game explorer and guide.
    for sample in re.findall(r"^-- @example (obm\..+)$", sdk, re.M):
        cases += f"\ndo local _ = {sample} end\n"
    if names != covered:
        raise AssertionError(f"missing or extra Lua cases: {sorted(names ^ covered)}")
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        for folder in ("user", "mods", "builtin", "bundled"):
            (root / folder).mkdir()
        package(root / "mods", "probe", "")
        for name, frames in (("probe", 8000), ("second", 4000)):
            create_wave(root / "mods" / "probe" / f"{name}.wav", frames)
        env = {k: v for k, v in os.environ.items() if not k.startswith("OPENBLOOD_")}
        env.update(OPENBLOOD_MODS_DIR=str(root / "mods"), OPENBLOOD_USER_DIR=str(root / "user"),
                   OPENBLOOD_BUILTIN_MODS_DIR=str(root / "builtin"), OPENBLOOD_BUNDLED_MODS_DIR=str(root / "bundled"),
                   OPENBLOOD_ENABLE_MOD="probe")
        with zipfile.ZipFile(root / "mods" / "sound.zip", "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("mod.json",json.dumps({"id":"sound","name":"Audio fixtures"}))
            archive.write(root / "mods" / "probe" / "probe.wav", "archived.wav")
        env["OPENBLOOD_ENABLE_MOD"]="probe,sound"
        (root / "contract.lua").write_text(cases, encoding="utf-8")
        subprocess.run([executable, "probe"], env=env, cwd=root, check=True, timeout=30)


def run(executable):
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        mods, builtin, bundled, user = (root / n for n in ("mods", "builtin", "bundled", "user"))
        for path in (mods, builtin, bundled, user):
            path.mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith("OPENBLOOD_")}
        env.update(OPENBLOOD_MODS_DIR=str(mods), OPENBLOOD_BUILTIN_MODS_DIR=str(builtin),
                   OPENBLOOD_BUNDLED_MODS_DIR=str(bundled), OPENBLOOD_USER_DIR=str(user),
                   OPENBLOOD_ENABLE_MOD="alpha,console,broken,initbad,helper,budget,dependent,archive")
        with zipfile.ZipFile(mods / "archive.zip", "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("mod.json", json.dumps({"id": "archive", "name": "Archive", "entry": "scripts/main.lua"}))
            archive.writestr("scripts/main.lua", """
local files = obm.files.list("scripts")
assert(#files==2 and files[1]=="data.json" and files[2]=="main.lua")
assert(obm.files.json("scripts/data.json").answer==42)
obm.mods.provide("ready")
""")
            archive.writestr("scripts/data.json", '{"answer":42}')
        scripts = package(mods, "alpha", """
local loads = obm.storage.read("loads") or 0
assert(obm.storage.write("loads", loads+1))
if loads>0 then
    obm.task.run(function() replay=obm.task.wait_event("mission_ready") end)
end
initializations = 0
obm.on("init", function() initializations = initializations+1 end)
obm.on("scene_loaded", function(scene)
    assert(scene == "test")
    scenes = (scenes or 0) + 1
    obm.on("frame", function() end, {scope="scene"})
end)
assert(obm.lights.add_point("shared", 1,2,3))
assert(obm.ghost.set_pose("shared", 1,2,3))
obm.mods.provide("ready")
obm.on("spotted", function(person) person.name = "changed" end, {priority=10})
obm.events.on("weather.changed", function(v) v.values[1] = 9 end, {priority=10})
""", library="helper")
        (scripts / "mission.lua").write_text("obm.interactions.define('seat', {approach={x=0,y=0,z=0}}) previewed=true")
        (scripts / "a.lua").write_text("return require('b')")
        (scripts / "b.lua").write_text("return require('a')")
        (scripts / "cached.lua").write_text("return {}")
        package(mods, "helper", "").joinpath("util.lua").write_text("return obm.mods.current()")
        package(mods, "console", """
obm.exports.register("double",function(t) t.x=t.x*2 return obm.mods.current(),t end)
obm.commands.register("test",function(line) return line end)
obm.resources.priority(1)
obm.camera.set_fov(0.9)
assert(obm.mods.current() == 'console'  and obm.dev and obm.dev.frame)
assert(obm.lights.add_point("shared", 3,2,1))
assert(obm.ghost.set_pose("shared", 3,2,1))
obm.on("spotted", function(person) seen = person.name end)
obm.events.on("weather.changed", function(payload, from)
    received, sender = payload.values[1], from
end)
obm.on("init", function() count = (count or 0)+1 end)
""")
        package(mods, "budget", """
obm.on("frame",function() end)
for n=1,1000000 do end
""")
        package(mods, "broken", """
assert(obm.mods.reload())
obm.on("frame", function() error("leaked event") end)
obm.scripts.on_message("X", function() end)
obm.dev.run(function() obm.dev.wait(100) end)
obm.task.run(function() obm.task.wait(100) end)
obm.lights.add_point("orphan", 1,2,3)
obm.time.set_scale(0.5)
error("broken entry")
""")
        package(mods, "initbad", """
obm.on("init", function()
    obm.lights.add_point("orphan", 1,2,3)
    error("broken init")
end)
""")
        folder = package(mods, "dependent", 'assert(obm.mods.is_active("initbad"))')
        manifest = folder.parent / "mod.json"
        manifest.write_text(json.dumps({**json.loads(manifest.read_text()), "dependencies": ["initbad"]}))
        (root / "mutate.lua").write_text("""
assert(obm.storage.open("collect",{scope="save"}):write(11))
obm.once("game_loaded",function(slot)
    assert(slot==3 and obm.storage.open("collect",{scope="save"}):read()==42)
    restored=true
end)
""")
        (root / "pending.lua").write_text('assert(not restored and obm.save.get_data()["save:collect"]==11)')
        (root / "restored.lua").write_text('assert(restored)')
        (root / "before.lua").write_text("""
assert(obm.mods.has_feature("archive","ready"))
assert(obm.files.json("scripts/data.json","archive").answer==42)
assert(not obm.mods.is_active("dependent"))
assert(obm.debug.resources("dependent").last_error:find("initbad"))
assert(obm.files.read("scripts/main.lua"):find("loads"))
assert(obm.files.json("mod.json").id=="alpha")
assert(obm.assets.preload("mod.json").id=="alpha" and obm.assets.unload("mod.json"))
assert(not obm.files.read("broken.lua"))
assert(not obm.audio.start("missing.wav"))
assert(not obm.audio.playing("missing"))
assert(obm.debug.watch_files(true) and not obm.debug.watch_files(false))
assert(not obm.imports.get("missing") and not pcall(obm.imports.call,"console","missing"))
assert(not pcall(obm.imports.call,"console","double",{bad=function() end}))
assert(not obm.entity.get("missing"))
assert(not obm.animation.play(0,"missing"))
assert(not obm.physics.set_velocity(0,obm.vec3(0,0,0)))
assert(not obm.navigation.reachable(0,0))
assert(not obm.task.pause(0,true))
assert(not pcall(obm.storage.write,"bad",{mixed={true,x=3}}))
assert(not pcall(obm.storage.write,"bad",0/0))
assert(not pcall(obm.storage.write,"bad",{value=print}))
assert(not obm.storage.exists("bad"))
assert(not pcall(obm.world.actors,{limit=-1}))
assert(not pcall(obm.camera.path,{}))
assert(not pcall(obm.effects.fade,-1,0,1))
assert(not pcall(obm.audio.playlist,{}))
assert(not pcall(obm.ui.tabs,"bad",{}))
assert(#obm.files.list("scripts")>=4)
local timer=assert(obm.imports.get("console"))
local t={x=1}
local provider,value=timer.double(t)
assert(provider=="console" and t.x==1 and value.x==2)
assert(obm.commands.run("/test hi")=="hi")
assert(obm.commands.complete("/te")[1]=="/test")
assert(obm.commands.complete("obm.hud.rec")[1])
assert(obm.debug.evaluate("2+2")==4)
assert(#obm.debug.listeners("*")>0 and #obm.debug.profiler(true)>0)
obm.resources.priority(2)
obm.hud.set_vanilla_visible("health",false)
obm.camera.set_fov(1.2)
assert(not obm.hud.vanilla_visible("health"))
local layers=obm.resources.list(true)
assert(#layers==2 and layers[1].owner=="alpha" and layers[1].active and not layers[2].active)
local rng=obm.random(11)
assert(rng:next()==obm.random(11):next())
obm.locale.register("en",{test="Hello {name}"})
assert(obm.locale.format("test",{name="test"})=="Hello test")
local m=obm.state_machine{initial="a",states={a={go="b"},b={}}}
assert(m:dispatch("go") and m.current=="b")
local a=obm.objectives.create{id="a",required=2}
local b=obm.objectives.create{id="b",depends={"a"}}
assert(not b:advance() and a:advance(2) and b:advance() and obm.objectives.complete())
local track=obm.timeline():call(function() phase=1 end):wait(.1):call(function() phase=2 end):play()
assert(phase==1 and obm.task.pause(track.id,true))
assert(obm.task.pause(track.id,false))

local budget=obm.debug.resources("budget")
assert(budget.failed and budget.last_error:find("instruction limit exceeded") and budget.listeners==0)
assert(#obm.dev.tasks()==0)
assert(not obm.ui.is_visible())
obm.ui.set_visible(true)
assert(obm.ui.is_visible() and obm.ui.is_visible("alpha") and not obm.ui.is_visible("console"))
obm.dev.run(function()
    assert(obm.mods.current()=="alpha")
    obm.dev.wait(0)
    dev_resumed_as=obm.mods.current()
end)
assert(obm.dev.tasks()[1].owner=="alpha")
assert(obm.mods.current()=="alpha")
local deep={n=1}
for i=1,128 do deep={next=deep} end
local shared={value=1}
local sub=obm.events.on("testing.nested",function(data)
    local current=data.deep
    for i=1,128 do current=current.next end
    assert(current.n==1 and data.first==data.second and data.first~=shared)
    data.first.value=2
    nested=true
end)
assert(obm.events.emit("testing.nested",{first=shared,second=shared,deep=deep})==1)
assert(nested and shared.value==1 and sub:disconnect())
obm.log("ordinary", 42)
obm.log.debug("debug", 123)
obm.log.warn("warn", "100%")
obm.log.error("test error level")
obm.on("scene_loaded", obm.log)
assert(obm.off("scene_loaded",obm.log))
assert(not pcall(obm.on,"frame",{}))
assert(obm.build_info().lua:find("Lua 5.5",1,true))
assert(obm.platform() and obm.version() and obm.mods.current()=="alpha")
assert(obm.mods.is_active("console"))
assert(obm.mods.has_feature("alpha","ready") and not obm.mods.has_feature("console","ready"))
assert(initializations==1 and obm.dev.frame()>=0 and obm.has_feature("obm.dev.run"))
assert(obm.has_feature("world.raycast") and not obm.has_feature("world.nothing"))
assert(not obm.mods.is_active("broken") and not obm.mods.is_active("initbad"))
for _,id in ipairs({"broken","initbad"}) do
    local stats=obm.debug.resources(id)
    assert(stats.failed and stats.last_error:find("broken") and stats.listeners==0)
    assert(stats.tasks==0 and stats.lights==0 and stats.message_hooks==0)
end
assert(obm.time.get_scale()==1 and obm.debug.resources("*").lights==2)
assert(obm.debug.resources().ghosts==1 and obm.debug.resources("*").ghosts==2)
obm.lights.clear()
obm.ghost.clear()
assert(obm.debug.resources("*").lights==1 and obm.debug.resources("*").ghosts==1)
local x, y = obm.debug.profile("test",function(a) return a,42 end, "ok")
assert(x=="ok" and y==42)
local cyclic = {}; cyclic.self=cyclic
assert(obm.debug.inspect(cyclic):find("cycle"))
assert(not pcall(obm.events.emit,"test.event",cyclic))
assert(not pcall(obm.events.emit,"test.event",{f=print}))
assert(not pcall(obm.events.emit,"scene_loaded",{}))
local payload={values={4}}
assert(obm.events.emit("weather.changed",payload)==2 and payload.values[1]==4)
local ok,err=pcall(obm.on,"sceen_loaded",print)
assert(not ok and err:find("scene_loaded"))
for i=1,2 do
    ok,err=pcall(require,"a")
    assert(not ok and err:find("circular require"))
end
assert(require("cached")==require("cached") and require("util")=="alpha")
local subscription=obm.scripts.on_message("Test",function() end)
assert(subscription:disconnect() and not subscription:disconnect())
assert(obm.scripts.disable("Test"):disconnect())
assert(obm.scripts.replace("Test",{}):disconnect())
local hook=obm.intercept("pickup", function() end)
assert(hook:disconnect())
assert(obm.debug.add_tab("Temporary",function() end):disconnect())
assert(obm.storage.exists("loads") and obm.storage.size("loads")>0)
assert(not obm.storage.exists("nosuchkey"))
assert(obm.storage.update("progress",function(old) return {n=old+1} end, 2))
local doc=assert(obm.storage.open("progress",{normalize=function(old)
    assert(old.n==3)
    old.done=true
    return old
end}))
assert(doc:read().done)
assert(not doc:update(function() return {nested={[1]=1,[3]=3}} end))
assert(doc:read().done)
assert(doc:write({n=4}) and doc:write({n=5}))
assert(doc:read(1).n==4 and doc:read(2).done and doc:read(3).n==3)
local zipped=obm.storage.open("zipped",{compress=true})
assert(zipped:write(string.rep("hey",500)) and zipped:read()==string.rep("hey",500))
local slot=obm.storage.open("collect",{scope="save"})
assert(slot:write(42) and slot:read()==42)
local wins,conflicts=0,0
for i=1,2 do
    obm.task.run(function()
        local ok,reason=obm.storage.update("counter",function(n)
            obm.task.wait_frames(1)
            return n+1
        end,0)
        if ok then wins=wins+1 elseif reason=="conflict" then conflicts=conflicts+1 end
        counterOK=wins==1 and conflicts==1
    end)
end
assert(obm.storage.flush())
assert(obm.storage.write("recover",1))
assert(obm.storage.write("recover",2))
assert(obm.storage.write("recover",3))
local v=obm.vec3(3,0,4)
assert(v:length()==5 and (v+v):distance(v)==5 and (2*v):lerp(v,1)==v)
assert(v:normalized():length()==1 and v:cross(v):length()==0)
assert(v:to_world(v,30):to_local(v,30):distance(v)<1e-8)
assert(obm.math.angle_delta(350,10)==20 and obm.math.smoothstep(0.5)==0.5)
local w=obm.world
local actors,object,prop = w.actors,w.object,w.get_prop
local reads=0
w.actors=function() reads=reads+1 return {{ref=9,x=3,y=0,z=4},{ref=7,x=0,y=0,z=1}} end
w.object=function(ref) return {ref=ref} end
assert(w.tag(7,"test") and w.find_by_tag("test")[1]==7)
local origin=obm.vec3(0,0,0)
local first=w.nearest{origin=origin}
assert(first.ref==7 and first.distance==1)
assert(w.nearest{origin=origin,filter=function(row) return row.ref~=7 end}.ref==9)
first.ref=10
assert(w.query{tag="test"}[1].ref==7 and reads==1)
assert(#w.query{origin=origin,radius=2,fresh=true}==1 and reads==2)
w.actors=actors
local current=1
w.get_prop=function() return current end
local watcher
watcher=assert(w.watch(7,"test",function(value,old,ref)
    assert(value==2 and old==1 and ref==7)
    watched=true
    watcher:disconnect()
    w.get_prop=prop
    w.object=object
end))
current=2
local h
order=""
h=obm.on("frame",function()
    order=order.."a"
    assert(h:disconnect())
    obm.once("frame",function() order=order.."c" end)
end, {priority=10})
obm.once("frame",function() order=order.."b" end)
obm.task.run(function()
    scene=obm.task.wait_event("scene_loaded")
    assert(obm.task.wait_until(function() return true end))
    local value,reason=obm.task.wait_until(function() return false end,0)
    assert(not value and reason=="timeout")
end)
obm.task.after(0.15,function(a,b) delayed=a+b end,4,5)
ticks=0
obm.task.every(0,function() ticks=ticks+1 return ticks<3 end)
local cancelled=obm.task.run(function() obm.task.wait_event("frame") error("cancelled task") end)
assert(obm.task.cancel(cancelled))
obm.on("frame",function() error("deliberate repeated error") end)
""")
        (root / "break.lua").write_text("""assert(obm.debug.breakpoint("break.lua",4,true,"score","42"))
debug_job=obm.task.run(function()
    local score=42
    score=score+1
    debug_score=score
end)
local paused,stack=obm.debug.snapshot()
assert(paused and stack:find("score = 42",1,true),stack)
assert(obm.debug.resume("over"))
""")
        (root / "step.lua").write_text("""local paused,stack=obm.debug.snapshot()
assert(paused and stack:find("score = 43",1,true),stack)
assert(obm.debug.breakpoint("break.lua",4,false))
assert(obm.debug.resume(false))
""")
        (root / "watch.lua").write_text("""assert(obm.debug.breakpoint("watch.lua",4,true,"watchValue",nil,true))
local function nested()
    local watchValue=10
    watchValue=watchValue+1
    return watchValue
end
obm.task.run(function()
    local result=nested()
    watchResult=result
end)
local paused,stack=obm.debug.snapshot()
assert(paused and stack:find("watchValue = 11",1,true),stack)
assert(obm.debug.breakpoint("watch.lua",4,false))
assert(obm.debug.resume("out"))
""")
        (root / "outside.lua").write_text("""local paused,stack=obm.debug.snapshot()
assert(paused and stack:find("result = 11",1,true),stack)
assert(obm.debug.resume("continue"))
""")
        (root / "after.lua").write_text("""
assert(watchResult==11)
assert(debug_score==43 and not obm.debug.snapshot())
assert(dev_resumed_as=="alpha" and phase==2 and counterOK)
local recovered,reason=obm.storage.read("recover")
assert(recovered==2 and reason=="recovered")
assert(obm.storage.open("recover"):restore(2) and obm.storage.read("recover")==1)
assert(obm.mods.reload("broken"))
assert(scene=="test" and order=="abc" and ticks==3 and delayed==9 and watched)
local r=obm.debug.resources()
assert(r.errors==5 and r.tasks==0 and r.listeners==5, obm.debug.inspect(r))
assert(obm.mods.reload("alpha"))
""")
        (root / "other.lua").write_text("""
assert(not pcall(obm.camera.set_fov,"bad"))
assert(not pcall(obm.camera.set_fov,0/0))
assert(count==1 and seen=="original" and sender=="alpha" and received==4)
assert(obm.debug.resources().lights==1 and obm.debug.resources().ghosts==1)
""")
        (root / "reload.lua").write_text("""
assert(replay=="test" and obm.hud.vanilla_visible("health"))
local layers=obm.resources.list()
assert(#layers==1 and layers[1].owner=="console" and layers[1].active)
assert(obm.mods.is_active("broken") and obm.mods.has_feature("broken","repaired"))
assert(not obm.ui.is_visible())
assert(obm.storage.read("loads")==2 and initializations==1 and scenes==1)
assert(not order and obm.debug.resources().lights==1 and obm.debug.resources().errors==0)
assert(obm.debug.resources().listeners==5)
""")
        (root / "preview.lua").write_text("""
assert(obm.interactions.status("seat")==nil, "the briefing's run left its seat")
obm.ai.state=function() return {state="awake"} end
obm.interactions.define("seat", {approach={x=0,y=0,z=0}})
seated=assert(obm.interactions.use(1,"seat"))
""")
        (root / "previewed.lua").write_text("""
assert(seated.done and seated.reason=="unavailable", "interactions stand still after a briefing")
""")
        (root / "unloaded.lua").write_text("""
local r=obm.debug.resources()
assert(r.listeners==4 and r.lights==0 and r.ghosts==0 and r.tasks==0)
""")
        (root / "churn.lua").write_text("""
local order,handles,seen={},{},{}
for i=1,24 do
    local priority=math.random(-3,3)
    order[i]={priority=priority,index=i}
    handles[i]=obm.events.on("testing.race",function() seen[#seen+1]=i end,{priority=priority})
end
table.sort(order,function(a,b)
    if a.priority==b.priority then return a.index<b.index end
    return a.priority>b.priority
end)
assert(obm.events.emit("testing.race",{})==#order)
for i,row in ipairs(order) do
    assert(seen[i]==row.index and handles[row.index]:disconnect())
end
assert(obm.events.emit("testing.race",{})==0)
for i=1,48 do
    assert(obm.on("frame",function() end):disconnect())
    assert(obm.scripts.on_message("X",function() end):disconnect())
end
""")
        (root / "recovered.lua").write_text("""
assert(obm.mods.has_feature("initbad","repaired"))
assert(obm.mods.is_active("dependent") and not obm.debug.resources().failed)
""")
        (root / "bad.lua").write_text('obm.hud.set_vanilla_visible("health",false) obm.save.set_data({bad=true}) error("bad reload")')
        (root / "rollback.lua").write_text("""
assert(obm.mods.has_feature("alpha","ready") and obm.hud.vanilla_visible("health"))
assert(not (obm.save.get_data() or {}).bad)
assert(obm.debug.resources().listeners==5)
assert(obm.mods.reload("alpha"))
""")
        (root / "repaired.lua").write_text('obm.mods.provide("repaired")')
        sdk = (PORT / "modsdk/obm.lua").read_text(encoding="utf-8")
        names = re.findall(r"^function (obm(?:\.\w+)+)\(", sdk, re.M)
        with (root / "before.lua").open("a") as out:
            for name in names:
                out.write(f'assert(type({name})=="function", "{name}")\n')
        subprocess.run([executable], env=env, cwd=root, check=True, timeout=30 + int(os.environ.get("OBM_RELOAD_CYCLES", "32")))


def check_render(directory):
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from scene.glb import png_decode
    captures = sorted(directory.glob("frame*.png"))
    hud = panel = fade = False
    positions = set()
    for frame in captures:
        w, h, data = png_decode(frame.read_bytes())
        assert (w, h) == (800, 450), (w, h)
        def rgb(x, y):
            i = (w*y + x) * 4
            return tuple(data[i:i+3])
        if all(rgb(x, y) == expected for x, expected in [(40, (255,0,255)), (80, (0,255,255))]
               for y in (28, 38, 48)):
            hud = True
        # The panel uses ImGui window coordinates. Cover its title at both
        # standard and double pixel density, while keeping it inside the frame.
        panel |= any(sum(rgb(x, y) == (68, 255, 136)
                         for y in range(105 * scale, 145 * scale)
                         for x in range(208 * scale, 376 * scale)) > 8 for scale in (1, 2))
        fade |= all(rgb(x, 40) == (19, 51, 87) for x in (40, 80))
        marker = [x for x in range(120, 350) if rgb(x, 40) == (129, 250, 49)]
        if marker:
            positions.add(marker[0])
        if hud and panel and fade and len(positions)>=2:
            break
    assert hud and panel and fade and len(positions) >= 2, (hud, panel, fade, sorted(positions), len(captures))
    print("HUD, panel, full-screen effect and animated clip cursor passed")


def check_bindings(executable):
    """Observe the linked registration list, including duplicate action owners."""
    blocks = subprocess.check_output([executable, "--bindings"], text=True).splitlines()
    bindings = {}
    for block in blocks:
        owner = block.partition("=")[0]
        for name, value in re.findall(r"(\w+)=([^;{}]+);", block):
            bindings.setdefault(name, []).append((owner, value.strip()))
    duplicates = {key: values for key, values in bindings.items() if len(values) > 1}
    expected = {"CycleInventory": "tap(kb,i)", "Stick1h": "ana(gc,leftx)", "Stick1v": "ana(gc,lefty)"}
    assert duplicates == {key: [("HMControl", value)] * 2 for key, value in expected.items()}, duplicates


def live(executable, mission, transitions=0, pc_install=None):
    """Optional real-scene check using an installed game and private saves."""
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        # A deterministic game deliberately skips its sound device. Exercise
        # the real mixer on one ordinary run with silent SDL output.
        mixer = mission.upper() == "M01"
        package(root / "mods", "test.smoke", "local mixer=" + str(mixer).lower() + """
local iteration = (obm.storage.read("iteration") or 0) + 1
assert(obm.storage.write("iteration",iteration))
assert(obm.dev and obm.mods.current()=="test.smoke")
obm.on("hud_draw", function()
    -- check_render samples framebuffer pixels, including on Retina displays.
    local px=obm.hud.size().pixel
    obm.hud.rect(20*px,20*px,40*px,40*px,0xff00ff,1)
    obm.hud.rect(60*px,20*px,40*px,40*px,0x00ffff,1)
    obm.hud.batch{{"rect",0,0,1,1,0,0},{"line",1,1,2,2,0,0}}
end)
obm.on("mission_ready",function(scene,people)
    local player=assert(obm.world.player())
    local subset=obm.world.actors{alive=true,limit=2}
    assert(#subset<=2 and (not subset[1] or subset[1].alive))
    local entity=assert(obm.entity.get(player.ref))
    assert(entity:valid() and entity:position() and entity:components())
    local finished,voice=0
    if mixer then
        obm.audio.group("music",0.9)
        obm.audio.group("music.ambient",0.7)
        voice=assert(obm.audio.start("lua_smoke.wav",{
            position=player,group="music.ambient",stream=true,on_complete=function() finished=finished+1 end,
        }))
        local offset,duration=voice:time(0.98)
        assert(math.abs(offset-0.98)<0.001 and math.abs(duration-1)<0.001)
    end
    local sample=scene:lower()=="m02_main"
    local panel,shown,clip,bodyTest
    if sample then
        local function findProp(parent,depth)
            for _,ref in ipairs(obm.world.children(parent) or {}) do
                local info=obm.world.object(ref)
                if info and info.has_object then
                    if info.group and depth<10 then
                        local match=findProp(ref,depth+1)
                        if match then return match end
                    elseif info.class=="ZSTDOBJ" and info.radius>5 and info.radius<100 then
                        return ref
                    end
                end
            end
        end
        local source=findProp(obm.world.root(),0)
        assert(source,"no test prop")
        do
            local prop=assert(obm.entity.create("BodySample",{clone=source,position=player}))
            local ref=prop.ref
            local body=assert(obm.physics.body(ref))
            assert(prop:components().rigid_body and not obm.physics.body(ref))
            local material=assert(obm.physics.material(ref,{friction=0.25,restitution=0.1}))
            local spring=assert(obm.physics.constraint(ref,obm.vec3(player.x,player.y+20,player.z),{length=20}))
            assert(obm.physics.impulse(ref,obm.vec3(0,0.2,0)))
            bodyTest=function()
                assert(obm.physics.velocity(ref))
                assert(spring:disconnect() and material:disconnect())
                assert(body:disconnect() and not prop:components().rigid_body)
                assert(prop:destroy())
            end
        end
        local image=assert(obm.assets.preload("sample.png"))
        obm.effects.decal(image,player,60,1,obm.vec3(0,1,0))
        obm.effects.emitter(player,{obm.vec3(0,20,1),obm.vec3(0,10,5)},{lifetime=0.1,duration=0.5})
        panel=obm.ui.panel("probe",{title="Probe",x=208,y=105,width=180,height=110,
            style={text=0x44ff88,button=0x333333,rounding=3}},function(state)
            assert(not pcall(obm.ui.styled,{text=0xffffff},function() error("style unwind") end))
            obm.ui.text("Preview")
            obm.ui.layout(2,{"A","B"},function(item) obm.ui.button(item) end)
            obm.ui.transform("test",player.x,player.y,player.z,0,10,15)
            shown=true
            if not state.drawn then state.drawn=true return true end
            return false
        end)
        obm.ui.set_visible(true)
        for _,actor in ipairs(obm.world.query{type="actor",origin=player,sort="distance",limit=60}) do
            local anims=obm.ai.anims(actor.ref,"walk") or {}
            for _,name in ipairs(anims) do
                local info=obm.ai.anim_info(actor.ref,name)
                if info and info.duration>0.5 and not info.upper_body then
                    clip=obm.animation.play(actor.ref,name,{weight=0.5,mask=3,lock=true,loop=true,speed=2})
                end
                if clip then break end
            end
            if clip then break end
        end
        assert(clip and clip:mix(0.7,7,{[1]=0}),"clip did not start")
        obm.on("hud_draw",function()
            if clip.done then return end
            local frame=obm.ai.clip(clip.ref,clip.sequence or clip.name)
            local px=obm.hud.size().pixel
            if frame then obm.hud.rect((120+math.floor((frame*10)%200))*px,25*px,16*px,30*px,0x81fa31,1) end
        end,{scope="scene"})
    end
    local node=assert(obm.entity.create("LuaSceneProbe",{position=player}))
    assert(node:components().group)
    local duplicate=assert(node:clone("LuaCopy"))
    assert(duplicate:set_parent(node.ref))
    assert(duplicate:parent().ref==node.ref)
    assert(not node:set_parent(duplicate.ref))
    local tree=assert(node:clone("LuaTree",nil,true))
    assert(#tree:children()==1,"missing cloned child")
    assert(not node:clone("Invalid",duplicate.ref,true))
    assert(tree:destroy())
    local count=0
    local prefab=assert(obm.entity.prefab({id="TestRoot",children={{id="Child",components={
        counter={init=function() count=count+1 end,remove=function() count=count-1 end}
    }}}},player))
    assert(count==1 and prefab.nodes.Child:parent().ref==prefab.root.ref)
    assert(prefab:disconnect() and count==0)
    local obstacle=obm.navigation.obstacle(node.ref,10)
    assert(obstacle:disconnect())
    local gate=obm.navigation.gate(player,player,false)
    if sample then assert(gate,"no native gate") end
    if gate then assert(gate:disconnect() and not gate:disconnect()) end
    assert(obm.world.set_yaw(node.ref,30))
    local value=assert(obm.world.get_prop(node.ref,"Position"))
    local temporary=assert(obm.world.override(node.ref,"Position",{value[1]+1,value[2],value[3]}))
    assert(temporary:disconnect())
    assert(duplicate:set_parent())
    local removed=false
    duplicate:on_removed(function() removed=true end)
    assert(duplicate:destroy())
    local observed=false
    local watch=assert(obm.world.watch(node.ref,"Position",function(now,old)
        if math.abs(now[1]-old[1])>1 then observed=true end
    end))
    assert(node:move(obm.vec3(player.x+20,player.y,player.z)))
    local top=obm.vec3(player.x,player.y+75,player.z)
    obm.physics.cast(top,top-obm.vec3(0,200,0),5)
    local c=obm.checkpoint({player.ref})
    assert(c:reset())
    local shot=obm.camera.path({{position=top,target=player},{position=top+obm.vec3(10,0,0),target=player}},
        {spline=true,collision=true})
    local timer=assert(obm.imports.get("openblood.speedrun_hud"))
    timer.get_best_time(scene)
    local objective=obm.objectives.create{id="start"}
    local area=obm.trigger.box{id="start",position=player,half_extents=obm.vec3(500,500,500),
        once=true,on_enter=function(ref) assert(ref==player.ref) objective:advance() end}
    assert(area:contains(player))
    local reusable={}
    assert(obm.world.query{radius=800,out=reusable}==reusable)
    local all=obm.world.query{origin=player}
    local inside=0
    for _,row in ipairs(all) do if row.distance<=800 then inside=inside+1 end end
    assert(#reusable==inside)
    local snapshot=obm.storage.open("smoke",{scope="profile",compress=true})
    assert(snapshot:write({scene=scene}) and snapshot:read().scene==scene)
    obm.log("mission pass",iteration,scene,people,obm.dev.frame())
    for _,kind in ipairs{"actor","door","item","camera"} do
        local first=obm.world.nearest{type=kind}
        local matches=obm.world.query{type=kind,sort="distance",limit=4}
        assert((first and matches[1].ref==first.ref) or (not first and #matches==0))
        obm.log("query",kind,#matches,first and first.distance)
    end
    assert(obm.mods.has_feature("openblood.speedrun_hud","split"))
    assert(obm.debug.evaluate("obm.mods.current()","openblood.speedrun_hud")=="openblood.speedrun_hud")
    assert(obm.mods.current()=="test.smoke")
    obm.task.run(function()
        obm.task.wait_frames(sample and 58 or 4)
        if sample then
            bodyTest()
            assert(shown and panel:disconnect(),"panel did not draw")
            assert(obm.storage.read("probe").drawn)
            obm.ui.set_visible(false)
            if clip then
                assert(clip:mix(0.7,7,{[1]=0}),"lost animation sequence")
                clip:stop()
            end
            local fade=obm.effects.fade(2,1,1,0x133357)
            obm.task.wait_frames(6)
            fade:disconnect()
        end
        assert(removed,"missing removal event")
        assert(observed,"missing position change")
        assert(watch:disconnect() and node:destroy())
        assert(shot:disconnect())
        if mixer then
            for frame=1,90 do
                if finished>0 then break end
                obm.task.wait_frames(1)
            end
            assert(finished==1 and not voice:time(),"missing stream completion")
        end
        assert(objective.complete and not obm.trigger.get("start"))
        assert(obm.mods.current()=="test.smoke")
        for _,mod in ipairs(obm.mods.list()) do
            local stats=obm.debug.resources(mod.id)
            assert(not mod.failed and (stats.errors or 0)==0,mod.id.." failed")
        end
        if iteration==1 then assert(obm.mods.reload())
        elseif iteration==2 then obm.reload()
        else obm.log("ALL SMOKE CHECKS PASSED") end
    end)
end)
""")
        roundtrip = mission.upper() == "M02"
        if roundtrip:
            import sys
            sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
            from scene.glb import png_encode
            (root / "mods/test.smoke/sample.png").write_bytes(png_encode(4,4,bytes((250,120,0,255))*16))
            for name in ("test.writer", "test.reader"):
                package(root / "mods", name, """
local name=obm.mods.current()
local count=0
obm.save.keep("count",function() assert(not obm.save.loading()) return count>0 and {n=count} or nil end,
    function(kept) count=kept.n+100 end)
obm.save.keep("empty",function() end,function() error("called without a value") end)
obm.on("scene_loaded",function() loading=obm.save.loading() end)
obm.on("mission_ready",function()
    count=count+1
    local n=(obm.storage.read("written") or 0)+1
    assert(obm.storage.write("written",n))
    if n~=2 then return end
    obm.save.set_data({owner=name,items={3,5,8}})

    if name=="test.writer" then
        obm.task.run(function()
            obm.task.wait_frames(120)
            assert(obm.save.save(1,"Mod test"),"save rejected")
        end)
    end
end)
obm.on("game_saved",function(slot)
    assert(slot==1)
    obm.save.set_data({owner="changed"})
    if name=="test.writer" then
        obm.task.run(function()
            obm.task.wait_frames(7)
            assert(obm.save.load(1),"load rejected")
        end)
    end
end)
obm.on("game_loaded",function(slot)
    local data=assert(obm.save.get_data())
    assert(slot==1 and data.owner==name and data.items[3]==8)
    assert(loading and not obm.save.loading() and count>100,"kept "..count)
    obm.log("SAVE PASSED",name)
end)
""")
        if mixer:
            device_package(root / "mods/device.zip")
            create_wave(root / "mods" / "test.smoke" / "lua_smoke.wav", 8000)
        env = {k: v for k, v in os.environ.items() if not k.startswith("OPENBLOOD_")}
        env.update(SDL_AUDIO_DRIVER="dummy", OPENBLOOD_NO_CRASH_DIALOG="1",
                   OPENBLOOD_USER_DIR=str(root), OPENBLOOD_MODS_DIR=str(PORT / "mods/examples"),
                   OPENBLOOD_BUILTIN_MODS_DIR=str(PORT / "builtin_mods"),
                   OPENBLOOD_BUNDLED_MODS_DIR=str(PORT / "bundled_mods"))
        if transitions:
            package(root / "mods", "test.travel", "local total=" + str(transitions) + """
local visits=0
obm.on("mission_ready",function(scene)
    if not obm.storage.read("departed") then
        if obm.storage.read("first") then
            assert(obm.storage.write("departed",true))
        else
            assert(obm.storage.write("first",true))
            return
        end
    end
    visits=visits+1
    obm.log("VISIT",visits,scene)
    if visits>total then obm.log("TRAVEL PASSED") return end
    obm.task.run(function()
        obm.task.wait_frames(30)
        local nextScene=visits%2==1 and "M04" or "M03"
        obm.scene.load(nextScene.."/"..nextScene.."_Main")
    end)
end)
""")
        startup = None
        if os.name == "nt":
            startup = subprocess.STARTUPINFO()
            startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            startup.wShowWindow = subprocess.SW_HIDE
        # Quick Play excludes the tutorial. Load its scene directly.
        # Requiem advances by 1/1024 s per frame during the credits.
        # Allow four game seconds both before and after the full reload.
        frames = "9000" if mission.upper() == "M13" else "440"
        start = ["--scene", "M00/M00_Main"] if mission.upper() == "M00" else ["--mission", mission]
        args = [executable, "--play", "--skip-intros", "--no-movies", *start,
                "--profile", "LuaTest", "--create-profile", "--only-mods", "--enable-mod",
                "test.smoke,openblood.return_route,openblood.speedrun_hud,openblood.tactical_gadgets,openblood.mission_stats",
                "--width", "800", "--height", "450", "--window-mode", "windowed",
                "--fps", "144", "--vsync", "off", "--frames", frames]
        if mixer:
            args[args.index("--enable-mod") + 1] += ",test.device"
        if roundtrip:
            args[args.index("--enable-mod")+1] += ",test.writer,test.reader"
            env["OPENBLOOD_CAPTURE_OVERLAY"] = "1"
            captures = root / "captures"
            captures.mkdir()
            args += ["--capture-dir", str(captures), "--capture-every", "4", "--capture-limit", "48"]
        if transitions:
            args[args.index("--enable-mod")+1] += ",test.travel"
            args[-1] = str(440 + transitions * 60)
        if pc_install:
            args += ["--pc-install", str(pc_install.resolve())]
        if not mixer:
            args.append("--deterministic")
        game = subprocess.run(args, cwd=root, env=env, startupinfo=startup, timeout=90 + transitions * 10,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        output = game.stdout.decode(errors="replace")
        if (root / "log.txt").exists():
            output += (root / "log.txt").read_text(encoding="utf-8", errors="replace")
        expected = f"mission pass 3 {mission}_main".lower()
        if (game.returncode or "ALL SMOKE CHECKS PASSED" not in output or
                expected not in output.lower() or "stack traceback:" in output):
            raise RuntimeError(f"{mission} failed ({game.returncode})\n{output[-6000:]}")
        if mixer:
            statuses = [line for line in output.splitlines() if "DEVICE " in line]
            assert "DEVICE PASSED" in output and "DEVICE FAILED" not in output, statuses
        if transitions:
            assert "TRAVEL PASSED" in output, output[-3000:]
            for visit in range(1, transitions+2):
                scene = "M03" if visit % 2 else "M04"
                assert f"VISIT {visit} {scene}_Main" in output, output[-2500:]
            print(f"{transitions} transitions passed")
        if roundtrip:
            for name in ("test.writer", "test.reader"):
                assert "SAVE PASSED " + name in output, output[-3500:]
            check_render(captures)
        print(f"{mission} passed scene queries, delayed tasks, storage and both kinds of reload")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, nargs="?")
    parser.add_argument("--device-package", type=Path, metavar="OUT.zip",
                        help="Write a standalone on-device smoke test package")
    parser.add_argument("--live", nargs="+", metavar="MISSION",
                        help="Use the actual game binary and installed assets for the listed scene codes (e.g. M01)")
    parser.add_argument("--pc-install", type=Path, help="Game installation or Xbox 360 ISO for live tests")
    parser.add_argument("--transitions", type=int, default=0,
                        help="Also alternate M03 and M04 this many times in one process")
    args = parser.parse_args()
    if args.device_package:
        device_package(args.device_package)
        if not args.executable:
            raise SystemExit(0)
    if not args.executable:
        parser.error("provide a test executable or --device-package")
    binary = args.executable.resolve()
    if args.transitions:
        live(binary, "M03", args.transitions, args.pc_install)
    if args.live:
        for code in args.live:
            live(binary, code, pc_install=args.pc_install)
    elif not args.transitions:
        check_bindings(binary)
        run(binary)
        public_calls(binary)
        shipped(binary)
