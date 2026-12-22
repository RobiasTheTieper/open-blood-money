"""Level tool regressions that need neither a game installation nor Blender."""
import json
import os
from pathlib import Path
import struct
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from tools.port.editor import mission_logic, sandbox, triggers
from tools.port.scene import build_level, build_scene, gms, level_package, shadows, tex
from tools.port.scene.pc_source import PcInstall

LIBRARY_TEST = os.environ.get("OPENBLOOD_LIBRARY_TEST") or shutil.which("openblood_mod_libraries_test")
WORLD_TEST = os.environ.get("OPENBLOOD_WORLD_TEST") or shutil.which("openblood_world_test")


class LevelToolsTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.folder = self.root / "source"
        self.level = self.folder / "levels" / "example"
        self.level.mkdir(parents=True)
        self.package = self.root / "Example.obmlevel"
        self.source = self.root / "disc.iso"
        self.source.write_bytes(b"fixture")
        entry = dict(id="example", scene_code="EX1", mission_slot="M01",
                     base_scene="EX1/EX1_main", recipe="levels/example/level.json")
        recipe = dict(format=1, id="example", scene_code="EX1", base="M01", model="model.glb",
                      mission=dict(script="mission.lua"), assets=[dict(mission="M02", name="Table")])
        (self.folder / "mod.json").write_text(json.dumps(dict(id="test.example", levels=[entry])))
        (self.level / "level.json").write_text(json.dumps(recipe))
        (self.level / "mission.lua").write_text("-- example")
        (self.level / "model.glb").write_bytes(b"model")

    def test_round_trip(self):
        level_package.pack(self.folder, self.package)
        second = self.root / "second.obmlevel"
        level_package.pack(self.folder, second)
        self.assertEqual(self.package.read_bytes(), second.read_bytes())
        with level_package.unpack(self.package) as unpacked:
            self.assertEqual(level_package.cache_key(self.folder, self.source), level_package.cache_key(unpacked, self.source))
            self.assertIn("SCENES/M02/M02_MAIN.ZIP", level_package.dependencies(unpacked)["scenes"])

    def test_reject_derived_data_and_unsafe_names(self):
        for name in ("../mod.json", "levels/../a.lua", "levels/a\\b.lua", "levels/raw/b.png",
                     "levels/mod:stream.lua", "levels/CON.lua", "raw/SCENES/A.ZIP", "levels/a.exe", "/mod.json"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                level_package.validate_path(name)
        (self.folder / "raw").mkdir()
        (self.folder / "raw" / "game.zip").write_bytes(b"private")
        with self.assertRaises(ValueError):
            level_package.pack(self.folder, self.package)
        with zipfile.ZipFile(self.package, "w") as archive:
            archive.writestr("mod.json", "{}")
            archive.writestr("levels/bad/../../out.lua", "data")
        with self.assertRaises(ValueError), level_package.unpack(self.package):
            self.fail("unsafe archive accepted")

    def test_invalid_recipe_paths(self):
        with self.assertRaises(ValueError):
            build_level.level_file(self.folder, "../disc.iso")
        with self.assertRaises(ValueError):
            build_level.load_base("../../base")
        with self.assertRaises(ValueError):
            build_level.check_entry({}, dict(id="../bad", scene_code="EX1"), "mod")

    def test_cache_integrity_and_invalidation(self):
        cache = self.root / "cache"

        def compile_fixture(root, source, out, log):
            out.mkdir()
            (out / "mod.json").write_bytes((root / "mod.json").read_bytes())
            (out / "content").write_bytes(b"ok")

        with patch.object(build_level, "build", side_effect=compile_fixture) as build:
            def run():
                return level_package.cached_build(self.folder, self.source, cache, [])
            first = run()
            self.assertEqual(run(), first)
            self.assertEqual(build.call_count, 1)
            (first / "content").write_bytes(b"corrupt")
            self.assertEqual((run() / "content").read_bytes(), b"ok")
            self.assertEqual(build.call_count, 2)
            (self.level / "mission.lua").write_text("-- changed")
            second = run()
            self.assertNotEqual(second, first)
            self.source.write_bytes(b"different game data")
            self.assertNotEqual(run(), second)
            mods = self.root / "mods"
            level_package.install(first, mods)
            level_package.install(first, mods)
            with self.assertRaises(FileExistsError):
                level_package.install(second, mods)

    def test_converted_texture(self):
        buf = tex.TextureBuffer([tex.Block(b""), tex.Block(bytes(16))], 1)
        tex.add_texture(buf, bytes(4), 1, 1, "glyph", fmt="pc", texture_id=2047)
        tid = tex.add_texture(buf, bytes(24), 3, 2, "photo", fmt="pc")
        self.assertEqual(tid, 1)
        tex.replace_texels(buf, tid, bytes(range(24)))
        result = tex.parse(tex.write(buf))
        self.assertEqual(tex.images(result, [1])[1], (3, 2, bytes(range(24))))
        self.assertEqual(result.texture_list, len(result.blocks) - 1)
        self.assertEqual(tex.add_texture(result, bytes(256), 8, 8, "floor", fmt="rgba32"), 2)

    def test_palette(self):
        block = bytearray(138)
        struct.pack_into("<4sIHH7I", block, 0, b"PCTX", 6, 2, 1, 1, 0, 130, 2, 0, 128, 2)
        block[128:] = bytes([1, 0, 5, 6, 7, 8, 1, 2, 3, 4])
        self.assertEqual(tex._pc_image(block), (2, 1, bytes(range(1, 9))))

    def test_native_mip_layout(self):
        buf = tex.TextureBuffer([tex.Block(b""), tex.Block(bytes(16))], 1)
        tid = tex.add_texture(buf, bytes(32 * 16 * 4), 32, 16, "native", fmt="pc", mips=2)
        fields = tex.record(buf, tex.handles_by_id(buf)[tid])
        block = buf.data(fields["m_lOffsetTextureData"])
        self.assertEqual(fields["m_lMipLevels"], 2)
        self.assertEqual(struct.unpack_from("<4I", block, 32), (128, 2048, 2176, 512))

    @unittest.skipUnless(WORLD_TEST, "build openblood_world_test")
    def test_world_reader_stacked_navigation(self):
        from tools.port.scene import navmesh
        # The host test also exercises model isolation and collision relocation.
        output = self.root / "navigation.bin"
        subprocess.run([WORLD_TEST, str(output)], check=True)
        raw = output.read_bytes()
        arrays, offset = {}, 28
        for (name, fmt, _), n in zip(gms.PF4_ARRAYS, struct.unpack_from("<14H", raw)):
            row = struct.Struct("<"+fmt)
            arrays[name] = [row.unpack_from(raw, offset+i*row.size) for i in range(n)]
            offset += n*row.size
        self.assertEqual(offset, len(raw))
        pf = gms.Pathfinder(arrays, 0)
        self.assertEqual(len(arrays["graphs"]), 2)
        self.assertEqual(len(navmesh.connected(pf)), 18)
        for x, y in ((100, 0), (100, 300), (300, 75), (500, 225)):
            c = navmesh.get_component(pf, x, 90, y)
            self.assertAlmostEqual(navmesh.height_from_arrays(arrays, c, x, 90), y)
        # Movement traces need a neighbour even when the path planner
        # uses a pair of exit nodes instead of an ordinary divider.
        for node, divider, source, target in arrays["sub_nodes"]:
            if divider == -1:
                first = arrays["components"][source][6]
                self.assertTrue(any(c >= 0 and arrays["components"][source][5] != arrays["components"][c][5]
                                    for c, _ in arrays["corners"][first:first+3]))

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_smart_objects(self):
        # Exercise the native interaction scheduler and the exported routine together.
        seat = dict(approach=dict(x=100, y=0, z=20), yaw=90, enter="sit", idle="read", exit="rise")
        step = dict(kind="use_object", object="Seat", seconds=2, timeout=10)
        routine = f'return routine({mission_logic.lua_table([step])}, false, "pause")'
        actors = [dict(name=name, role="civilian", script=routine) for name in ("A", "B")]
        mission_logic.write_logic(self.root / "mission.lua", [], False, standalone=True,
                                  actors=actors, stations={"Seat": seat})
        harness = """
local callbacks, def, x, clips, busy = {}, nil, {[1]=-100,[2]=10}, {}, {}
local function noop() end
local function emit(event, dt)
    for _,f in ipairs(callbacks[event] or {}) do f(dt) end
end
obm = {
  save = {keep = function() end, loading = function() return false end},
  on = function(k,f) callbacks[k]=callbacks[k] or {} table.insert(callbacks[k],f) end,
  off = function(k,f) for i,v in ipairs(callbacks[k] or {}) do if f==v then callbacks[k][i]=noop end end end,
  warn = error, scene = {menu_open=function() return false end},
  mission = {define=function(d) def=d end, actor=function(n) return n=="A" and 1 or 2 end},
  world = {get_pos=function(a) return x[a],0,20 end, set_pos=function(a,p) x[a]=p end,
           set_actor_role=noop, set_yaw=function(a,yaw) assert(yaw==90) end},
  ai = {state=function(a) return {state="awake", scared=busy[a]} end,
        stop=noop, clear_patrol=noop, go_to=function(a,p) x[a]=p return true end,
        anim_info=function(a,n) if n~="missing" then return {duration=1} end end,
        play_anim=function(a,n,o)
          assert(not next(clips) and o.lock and o.anchor and o.loop==(n=="read"))
          clips[a]=n
          return true
        end,
        release=function(a,n) assert(clips[a]==n) clips[a]=nil end}
}
local mock = obm.mission
obm.mission = {}
local reset = register_libraries(obm)
obm.mission = mock
dofile("mission.lua")
def.on.start[1]({})
local I=obm.interactions
emit("frame",.1)
assert(I.status("Seat").users==1 and I.status("Seat").waiting==1)
local a,b=I.current(1),I.current(2)
assert(a and b and not a.done and not b.done)
local seen={}
for i=1,40 do
    emit("frame",.5)
    for actor,clip in pairs(clips) do seen[actor..clip]=true end
end
assert(a.done and b.done and not a.reason and not b.reason and not next(clips))
for i=1,2 do assert(seen[i.."sit"] and seen[i.."read"] and seen[i.."rise"]) end
local ticket=assert(I.use(1,"Seat"))
assert(not I.use(1,"Seat") and not I.use(2,"Seat",{wait=false}))
local second=assert(I.use(2,"Seat",{timeout=.2}))
emit("frame",.1)
emit("frame",.2)
assert(second.reason=="timeout" and not I.current(2))
busy[1]=true
emit("frame",.1)
assert(ticket.reason=="interrupted" and not next(clips))
busy[1]=false
assert(I.use(1,"Seat"))
assert(I.cancel(1) and not I.cancel(1))
assert(I.use(1,"Seat") and I.use(2,"Seat"))
I.set_enabled("Seat",false)
assert(not I.use(1,"Seat") and not I.current(2) and I.status("Seat").waiting==0)
I.define("Bad",{approach={x=0,y=0,z=0},idle="missing"})
assert(not I.use(1,"Bad") and I.status("Bad").users==0)
reset()
assert(not I.status("Seat"))
-- A level's mission can go without a word, as after the briefing. What comes after it is served all the same.
callbacks.frame=nil
I.define("Shared",{approach={x=100,y=0,z=20},yaw=90,exclusive=false})
assert(I.use(1,"Shared") and I.use(2,"Shared"))
emit("frame",.1)
assert(I.status("Shared").users==2)
reset()
assert(not I.current(1) and not I.current(2))
"""
        subprocess.run([LIBRARY_TEST], cwd=self.root, input=harness, text=True, check=True)

    def test_actor_routines(self):
        path = self.root / "mission.lua"
        actors = [dict(name="Porter", role="civilian", script="")]
        mission_logic.write_logic(path, [], False, standalone=True, actors=actors)
        idle = path.read_text()
        self.assertIn('setup("Porter", "civilian")', idle)
        self.assertNotIn("obm.ai.go_to", idle)
        self.assertNotIn('obm.on("frame"', idle)
        actors[0]["script"] = mission_logic.patrol_script(
            [(0, 0, 0), (100, 0, 200), (0, 0, 200)], "return", True,
            {"0": {"type": "wait", "seconds": 4}, "1": {"type": "look", "turns": 2}, "2": {"type": "arrive"}})
        graph = [dict(event="time", seconds=3, actions=[dict(kind="stop_patrol", value="Porter")])]
        mission_logic.write_logic(path, [], False, graph=graph, standalone=True, actors=actors)
        lua = path.read_text()
        for value in ('"return", true', "wait = 4.0", "turns = 2", "radius = 15", "if actor then stopRoutine(actor)"):
            self.assertIn(value, lua)
        with self.assertRaises(ValueError):
            mission_logic.patrol_script([(0, 0, 0)], "return", False, {})

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_routine_handoff(self):
        path = self.root / "mission.lua"
        route = mission_logic.patrol_script([(0, 0, 0), (100, 0, 0), (200, 0, 0)], "return", True,
                                            {"0": {"type": "wait", "seconds": 1}})
        actors = [dict(name="Porter", role="civilian", script=route)]
        graph = [dict(event="time", seconds=10, actions=[dict(kind="move", value="Porter", point=(500, 0, 0))])]
        mission_logic.write_logic(path, [], False, graph=graph, standalone=True, actors=actors)
        harness = """
local callbacks, def, x, awake, moves = {}, nil, 0, false, {}
local function noop() end
obm = {
  save = {keep = function() end, loading = function() return false end},
  on = function(k, f) callbacks[k] = f end,
  scene = {menu_open = function() return false end},
  mission = {define = function(d) def = d end, actor = function() return 7 end},
  world = {get_pos = function() return x, 0, 0 end, set_actor_role = noop},
  ai = {state = function() return {state = awake and "awake" or "sleeping", routine_ready = ready} end,
        stop = noop, clear_patrol = noop,
        go_to = function(a, target, y, z, run)
          assert(a == 7 and (run or target == 500))
          x = target
          table.insert(moves, x)
        end}
}
dofile("mission.lua")
local mission = {}
def.on.start[1](mission)
for i = 1, 10 do callbacks.frame(1) end
assert(#moves == 0)
awake, ready = true, false
for i = 1, 10 do callbacks.frame(1) end
assert(#moves == 0)
ready = true
callbacks.frame(0.1)
callbacks.frame(0.5)
assert(#moves == 0)
for i = 1, 11 do callbacks.frame(1) end
assert(table.concat(moves, ",") == "100,200,100,0")
def.on.time[1].run(mission)
for i = 1, 10 do callbacks.frame(1) end
assert(#moves == 5 and moves[5] == 500)
"""
        subprocess.run(["lua", "-"], cwd=self.root, input=harness, text=True, check=True)

    def test_patrol(self):
        events = {}
        patrol = dict(kind="patrol", value="Porter", points=[dict(x=1, y=0, z=2, wait=1)], run=True)
        graph = [dict(event="time", seconds=3, actions=[patrol])]
        with self.assertRaises(ValueError):
            mission_logic.graph_events(events, graph)
        patrol["points"].append(dict(x=5, y=0, z=2, wait=3))
        mission_logic.graph_events(events, graph)
        self.assertIn("pathfind=true, run=true", mission_logic.lua_table(events))

    def test_pc_paths(self):
        root = self.root / "scenes" / "m01"
        root.mkdir(parents=True)
        (root / "M01_Premission.zip").touch()
        (root / "M01_Premission.whd").touch()
        data = PcInstall(self.root, self.source)
        base = dict(archive="SCENES/M01/M01_PREM.ZIP", loose=["M01_PREM.WHD"])
        self.assertEqual([p.name for p in data.inputs(base)], ["M01_Premission.zip", "M01_Premission.whd"])

    def test_occlusion(self):
        vertices = [((x, y, 4),) for x, y in ((-2, -2), (2, -2), (0, 2))]
        level = SimpleNamespace(meshes=[dict(extras={}, triangles=[(None, vertices)])])
        occluded = shadows.bake(level)
        self.assertTrue(occluded((0, 0, 0), (0, 0, 1), 8))
        self.assertFalse(occluded((0, 0, 0), (0, 0, 1), 2))
        self.assertFalse(occluded((0, 0, 4), (0, 0, 1), 8))
        self.assertFalse(occluded((5, 0, 0), (0, 0, 1), 8))

    def test_custom_light_lists(self):
        offset = gms.light_offset
        table = SimpleNamespace(lists=[
            gms.LightList(0, [offset(50) | gms.LISTUSER_END]),
            gms.LightList(0, [offset(5) | gms.LISTUSER_FROMTO, offset(8), offset(50) | gms.LISTUSER_END]),
        ])
        # A retained inventory light, a receiver whose room was removed, two
        # new objects and a non-participant. No two owners can share a head.
        geoms = [SimpleNamespace(light_list=index, geom_and_group_con=flags)
                 for index, flags in [(1, 0x80), (0, 0x80), (None, 0x80), (None, 0x8000), (None, 0)]]
        build_scene.layout_light_lists(table, geoms)
        gms.remap_lights(table.lists, {5: 3, 7: 9, 8: 10}, drop_removed=True)
        self.assertEqual([c.light_list for c in geoms], [0, 1, 2, 3, None])
        self.assertEqual(table.lists[0].entries, [offset(3), offset(9), offset(10) | gms.LISTUSER_END])
        self.assertEqual(table.lists[1:], [gms.LightList(0, [gms.LISTUSER_END])] * 3)

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_native_mission_events(self):
        harness = r"""
local callbacks, slots, lines, sounds, completed = {}, {}, {}, {}, 0
local function noop() end
local obm = {
  save = {keep = function() end, loading = function() return false end},
  on=function(name, fn) callbacks[name]=fn end, log=noop, warn=error,
  level={active=function() return "demo" end, info=function() return {mission="levels/demo/main.lua"} end},
  scene={name=function() return "Main" end},
  scripts={on_message=noop, send=noop},
  world={actors=function() return {{ref=11,name="First"}} end,
         ref=function(n) if n=="Second" then return 12 elseif n=="Exit" then return 21 end end,
         actor=function() return {} end,
         player=function() return {room="hall",x=5,z=2} end,
         get_pos=function() return 5,0,2 end},
  api={Silevelcontrol__Settargetnum=noop,Silevelcontrol__Remove_Existing_Eventcam=noop},
  rating={live=function() return {bodies_found=1,witnesses=0} end},
  mission={complete_objective=function(n) slots[n]=true end,
           complete=function() completed=completed+1 end,
           show_info=function(s) lines[#lines+1]=s end},
  audio={play=function(path) sounds[#sounds+1]=path return path=="bell.wav" end}
}
register_libraries(obm)
assert(obm.mission.dir()=="levels/demo")
local long=string.rep("x",10000)
local m=obm.mission.define{
  level="DEMO", scene="main",
  targets={{name="first",objective=1},{name="Second",objective=1}},
  optional={{type="no_witnesses"},{type="no_bodies_found"}},
  exit={at="Exit"},
  on={target_killed={text=long.."{name}: {killed}/{total} {unknown}"},
      time={at=0.1,sound="bell.wav"}, enter_room={room="HALL",text="room {room}"},
      body_found={text="found {bodies}"}, complete={run=function(_,ctx) assert(ctx.reason=="done") end}}
}
callbacks.frame(0.25)
assert(m:remaining()==2 and lines[1]=="room hall" and lines[2]=="found 1")
assert(sounds[1]=="levels/demo/bell.wav" and sounds[2]=="bell.wav")
callbacks.actor_killed({ref=11})
assert(not slots[1] and lines[3]==long.."first: 1/2 {unknown}")
callbacks.actor_killed(12)
assert(slots[1] and m.exits_shown and m:remaining()==0)
callbacks.frame(0.25)
assert(slots[2] and slots[3] and not slots[4] and completed==1)
callbacks.mission_ended("complete","done")
assert(#sounds==2 and #lines==4)
"""
        subprocess.run([LIBRARY_TEST], input=harness, text=True, check=True)

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_mission_errors_are_recoverable(self):
        harness = r"""
local callbacks, wins, attempts = {}, 0, 0
local function noop() end
local obm = {
  save = {keep = function() end, loading = function() return false end},
  on=function(name, fn) callbacks[name]=fn end, log=noop, warn=error,
  scripts={on_message=noop, send=noop},
  world={actor=function() return {} end, actors=function() return {{ref=11,name="First"}} end, ref=noop, player=noop},
  api={Silevelcontrol__Settargetnum=noop, Silevelcontrol__Remove_Existing_Eventcam=noop},
  level={info=function() return {} end},
  mission={complete_objective=noop, complete=function() wins=wins+1 end}
}
register_libraries(obm)
local m=obm.mission.define{targets={"First"},on={exit=function(m)
    attempts=attempts+1
    m:exit_used("recursive")
    if attempts==1 then error("failed exit") end
end}}
assert(obm.mission.validate(m.def,true) and not m.started)
callbacks.scene_loaded()
callbacks.actor_killed(11)
assert(not pcall(m.exit_used,m,"exit"))
assert(m.state=="active" and not m.escaped and wins==0)
m:exit_used("retry")
m:exit_used("again")
assert(m.escaped and m.ended and m.state=="complete" and attempts==2 and wins==1)
for _,def in ipairs({{targets={"First","first"}},{targets={"missing"}},{targets={{}}},{targets={-1}},
                     {exit={show="nevr"}},{exit={radius=-3}},
                     {optional={{type="no_witneses"}}},{optional={{}}}}) do
    local ok,reason=obm.mission.validate(def,true)
    assert(not ok and type(reason)=="string")
    local bad=obm.mission.define(def)
    assert(not pcall(bad.start,bad) and not bad.started)
end
m=obm.mission.define{targets={"First"}}
callbacks.scene_loaded()
callbacks.mission_ended("fail","test")
callbacks.actor_killed(11)
callbacks.mission_ended("complete")
m:show_exits()
assert(m.ended and m.state=="failed" and m:remaining()==1 and not m.exits_shown)
obm.scripts.send=function() return false end
m=obm.mission.define{exit={cutsequence=4}}
callbacks.scene_loaded()
assert(not pcall(m.exit_used,m,"exit") and m.state=="active" and not m.escaped)
obm.scripts.send=function() return true end
m:exit_used("retry")
assert(m.escaped and m.state=="escaped" and not m.ended)
"""
        subprocess.run([LIBRARY_TEST], input=harness, text=True, check=True)

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_mission_screens(self):
        harness = r"""
local callbacks, briefings, results, objectives, begin = {}, {}, {}, 0, nil
local function noop() end
local world, saved = "world.glb", nil
local obm = {
  save = {keep = function(_, _, load) if saved then load(saved) end end, loading = function() return saved ~= nil end},
  on=function(name, fn) callbacks[name]=fn end, log=noop, warn=error,
  scripts={on_message=noop, send=noop},
  world={actor=function() return {} end, actors=function() return {{ref=11,name="First"}} end, ref=noop, player=noop},
  api={Silevelcontrol__Settargetnum=noop, Silevelcontrol__Remove_Existing_Eventcam=noop},
  level={info=function() return {world=world} end},
  mission={complete_objective=noop, complete=noop}
}
register_libraries(obm)
obm.mission.briefing=function(def, done, m, once) briefings[#briefings+1]=once or false begin=done end
obm.mission.results=function(opts, m) results[#results+1]=m.state..":"..tostring(m.reason) end
obm.mission.show_objectives=function() objectives=objectives+1 end

-- The mission waits for its briefing. The Briefing button shows it once more.
local starts=0
local m=obm.mission.define{targets={"First"}, briefing={title="Night"}, on={start=function() starts=starts+1 end}}
callbacks.scene_loaded()
assert(#briefings==1 and briefings[1]==true and starts==0)
callbacks.frame(5)
callbacks.briefing_menu()
assert(#briefings==1 and m.time==0)
begin()
assert(starts==1)
callbacks.frame(1)
assert(m.time==1)
callbacks.briefing_menu()
assert(#briefings==2 and briefings[2]==false and objectives==0)
callbacks.mission_ended("fail", "Seen")
assert(#results==1 and results[1]=="failed:Seen")
callbacks.briefing_menu()
assert(#briefings==2)

-- Without a briefing the button shows the objectives. Results can be left out,
-- and a level of the campaign has the game's own.
m=obm.mission.define{targets={"First"}, results=false}
callbacks.scene_loaded()
callbacks.briefing_menu()
assert(objectives==1)
callbacks.mission_ended("complete")
assert(m.state=="complete" and #results==1)
world=nil
m=obm.mission.define{targets={"First"}}
callbacks.scene_loaded()
callbacks.mission_ended("complete")
assert(m.state=="complete" and #results==1)

-- With the game's own briefing and results there is nothing to draw: the
-- mission starts with the level, and the screens are filled in time.
world, front = "world.glb", 3
local built = {}
function front_build(stage, m) built[#built+1]=stage..":"..m.state end
starts, begin = 0, nil
m=obm.mission.define{targets={"First"}, briefing={title="Night"}, on={start=function() starts=starts+1 end}}
callbacks.scene_loaded()
assert(#briefings==2 and starts==1 and m.started)
callbacks.mission_ended("complete")
assert(#results==1 and table.concat(built, ",")=="mission:active,results:complete", table.concat(built, ","))
"""
        subprocess.run([LIBRARY_TEST], input=harness, text=True, check=True)

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_level_define(self):
        library = (Path(triggers.__file__).with_name("level.lua")).read_text(encoding="utf-8")
        harness = """
local ran = {}
local function note(text) return function() ran[#ran+1]=text end end
editorContract = {def={targets={"Boss"}, objectives={[2]="Visit"}, optional={{objective=3}}, on={start=note("own"), exit={note("a"), note("b")}}}}
""" + library + """
local def=level.define{briefing={title="Night"}, results=false, objectives={[1]="Kill"}, optional={{objective=4}},
                       targets={{name="Boss", age=57}, "Driver"},
                       on={start=note("new"), exit={note("c"), note("d")}, failed=note("e")}}.def
assert(def.briefing.title=="Night" and def.results==false)
assert(def.objectives[1]=="Kill" and def.objectives[2]=="Visit")
assert(#def.targets==2 and def.targets[1].name=="Boss" and def.targets[1].age==57 and def.targets[2].name=="Driver")
assert(#def.optional==2 and def.optional[1].objective==3 and def.optional[2].objective==4)
for _, name in ipairs({"start","exit","failed"}) do for _, fn in ipairs(def.on[name]) do fn() end end
assert(table.concat(ran,",")=="own,new,a,b,c,d,e", table.concat(ran,","))
"""
        subprocess.run(["lua", "-"], input=harness, text=True, check=True)

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_mission_exit_lifecycle(self):
        harness = r"""
local events, messages, completed, y = {}, {}, 0, 1000
local function noop() end
local obm = {
  save = {keep = function() end, loading = function() return false end},
  on=function(name, fn) events[name]=fn end, log=noop, warn=error,
  scripts={on_message=noop, send=function(ref,msg)
    assert(ref==2)
    messages[#messages+1]=msg
  end},
  world={actor=function() return {} end,
         player=function() return {x=3,y=y,z=4} end,
         get_pos=function() return 0,10,0 end},
  api={Silevelcontrol__Settargetnum=noop,Silevelcontrol__Remove_Existing_Eventcam=noop},
  mission={complete_objective=noop, complete=function() completed=completed+1 end}
}
register_libraries(obm)
for _,mode in ipairs({"never","always","default"}) do
  messages={}
  local m=obm.mission.define{targets={1},exit={objects={2},show=mode}}
  for cycle=1,2 do
    events.scene_loaded()
    assert(m:remaining()==1 and not m.ended)
    if mode=="default" then assert(messages[1]=="ActionHide") end
    events.actor_killed(1)
    events.actor_killed(1)
    assert(m:remaining()==0)
    local expected=({never="",always="ActionShow",default="ActionHide,ActionShow"})[mode]
    assert(table.concat(messages,",")==expected)
    messages={}
  end
end
local m=obm.mission.define{targets={1},exit={at=2,radius=13}}
events.scene_loaded()
events.actor_killed(1)
events.frame(.25)
assert(not m.escaped and completed==0)
y=23
events.frame(.25)
assert(not m.escaped and completed==0)
y=22 -- exactly on the sphere, 5 horizontal and 12 vertical
events.frame(.25)
events.frame(.25)
assert(m.escaped and completed==1)
events.scene_loaded()
assert(not m.escaped and not m.exits_shown and not m.ended)
events.frame(.25)
assert(completed==1)
events.actor_killed(1)
events.frame(.25)
assert(completed==2)

-- A failed attempt ends once. Re-entering the scene resets its timer and
-- objectives, and an outcome from another level must leave it alone.
local failures, active = 0, "demo"
obm.level={active=function() return active end}
obm.mission.fail=function(reason) assert(reason=="timeout") failures=failures+1 end
m=obm.mission.define{level="demo",targets={1},exit=false,fail={time_limit=1,reason="timeout"}}
events.scene_loaded()
events.frame(1)
events.frame(1)
assert(m.ended and failures==1)
events.scene_loaded()
active="other"
events.mission_ended("failed","elsewhere")
events.frame(2)
events.actor_killed(1)
assert(not m.ended and m.time==0 and m:remaining()==1)
active="demo"
events.actor_killed(1)
assert(m.ended and completed==3 and failures==1)
"""
        subprocess.run([LIBRARY_TEST], input=harness, text=True, check=True)

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_interactions_are_per_mod(self):
        harness = """
local function mod()
  local callbacks={}
  local api={on=function(name, fn) callbacks[name]=fn end,
             off=function(name, fn) if callbacks[name]==fn then callbacks[name]=nil end end,
             ai={state=function() return {state="awake"} end}}
  local reset=register_libraries(api)
  return api.interactions,callbacks,reset
end
local spec={approach={x=0,y=0,z=0}}
local a,ca,resetA=mod()
local b,cb,resetB=mod()
a.define("Seat",spec)
assert(not b.status("Seat"))
b.define("Seat",spec)
local first,second=a.use(1,"Seat"),b.use(1,"Seat")
assert(first~=second and not first.done and not second.done)
resetA()
assert(first.done and first.reason=="reset" and not next(ca))
assert(b.current(1)==second and not second.done)
resetB()
assert(second.done and not next(cb))
"""
        subprocess.run([LIBRARY_TEST], input=harness, text=True, check=True)

    @unittest.skipUnless(LIBRARY_TEST, "build openblood_mod_libraries_test")
    def test_required_exit_and_objective_limits(self):
        goal = dict(kind="Trigger", id="b"*32, name="Archive", x=0, y=0, z=0, yaw=0,
                    length=100, width=100, height=200, effect="required", message="Visit")
        project = dict(objects=[dict(kind="Target", id="a"*32), goal])
        path = self.root / "mission.lua"
        for standalone, message in [(True, "WorldExit"), (False, "M01_ExitPlane")]:
            mission_logic.write_logic(path, ["Target"], False, triggers.objective_rows(project),
                                      True, standalone=standalone)
            with path.open("a", encoding="utf-8") as file:
                file.write("\n" + triggers.trigger_script(project, True, "test"))
            harness = """
local callbacks, hooks, player = {}, {}, {x=0, y=0, z=0}
local done, shown, slot = 0, false, nil
local function noop() end
local function fire(k, ...) for _, f in ipairs(callbacks[k] or {}) do f(...) end end
obm = {
  save = {keep = function() end, loading = function() return false end},
  on=function(k,f) callbacks[k]=callbacks[k] or {} table.insert(callbacks[k],f) end,
  log=noop, warn=error, scene={menu_open=function() return false end},
  api={Silevelcontrol__Settargetnum=noop, Silevelcontrol__Remove_Existing_Eventcam=noop},
  scripts={on_message=function(k,f) assert(not hooks[k]) hooks[k]=f end,
           send=function(_,k)
               if k=="CutSequence_StartScene2" then done=done+1 else shown = k=="ActionShow" end
           end},
  world={player=function() end, actors=function() return {{ref=1,name="Target"}} end, actor=function() return {} end,
         ref=function(n) if n=="Exit" then return 2 elseif n=="Controllers!EscapeCut" then return 3 end end},
  player={get=function() return player end}
}
register_libraries(obm)
obm.mission.complete_objective=function(i) assert(i>=1 and i<=6) slot=i end
obm.mission.show_info=noop
obm.mission.complete=function() done=done+1 end
dofile("mission.lua")
local function escape() hooks[arg[1]]({msg=arg[1]}) end
for i=1,2 do
    fire("scene_loaded")
    assert(not shown)
    if i==1 then fire("actor_killed",1) else fire("frame",0.1) end
    escape()
    assert(done==i-1 and not shown)
    if i==2 then fire("actor_killed",1) end
    fire("frame",0.1)
    assert(shown)
    escape()
    escape()
    assert(done==i and slot==3)
end
for _, bad in ipairs({7,8,0,1.5}) do
    for _, def in ipairs({{targets={{name="Target", objective=bad}}},
                          {exit={objective=bad}}, {optional={{objective=bad}}}}) do
        hooks={}
        local m=obm.mission.define(def)
        assert(not pcall(m.start,m) and not m.started)
    end
end
hooks={}
local m=obm.mission.define{exit={objective=6}}
m:start()
local complete=obm.mission.complete_objective
obm.mission.complete_objective=error
assert(not pcall(m.exit_used,m) and not m.escaped and not m.objectives_done[6])
obm.mission.complete_objective=complete
m:exit_used()
assert(slot==6 and m.escaped)
"""
            subprocess.run([LIBRARY_TEST, message], cwd=self.root, input=harness.encode(), check=True)

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_event_chain_goes_on_after_a_load(self):
        def say(text):
            return dict(kind="text", value=text)
        branch = [dict(kind="branch", test="flag", value="seen"), say("yes"), dict(kind="wait", seconds=2), say("late"),
                  dict(kind="otherwise"), say("no"), dict(kind="end_branch")]
        graph = [dict(event="start", actions=[dict(kind="flag", value="seen"), dict(kind="dialogue", speaker="A", value="hi", seconds=1),
                                              *branch, dict(kind="wait", seconds=3), say("end")])]
        path = self.root / "mission.lua"
        mission_logic.write_logic(path, [], False, graph=graph, standalone=True)
        program = """
local function copy(v)
  if type(v)~="table" then assert(type(v)~="function" and type(v)~="thread") return v end
  local r={} for k,x in pairs(v) do r[k]=copy(x) end return r
end
local def, frame, said
local function load_mission()
  said={}
  obm={on=function(k,f) if k=="frame" then frame=f end end, warn=error, scene={menu_open=function() return false end},
       dialogue={say=function(_,line) said[#said+1]=line end},
       mission={define=function(d) def=d end, say=function(line) said[#said+1]=line end}}
  dofile("mission.lua")
end
local function run(list,m)
  for _,a in ipairs(list) do (type(a)=="table" and a.run or a)(m,{}) end
end
local function check(...) assert(table.concat(said,",")==table.concat({...},","), table.concat(said,",")) said={} end
load_mission()
local m={data={}}
run(def.on.start,m)
check("hi")
frame(1) check("yes")
frame(1.5) check()
m.flags.seen=nil
-- Saved half a second before "late".
for _,stop in ipairs({.5,3}) do
  local data=copy(m.data)
  load_mission()
  m={data=data}
  run(def.on.resume,m)
  check()
  frame(stop-.1) check()
  frame(.2) check(stop==.5 and "late" or "end")
end
assert(#m.data.tasks==0)
"""
        subprocess.run(["lua", "-"], cwd=self.root, input=program.encode(), check=True)

    def test_objective_budget(self):
        path = self.root / "mission.lua"
        mission_logic.write_logic(path, ["Target"], False, [{}]*4, standalone=True)
        for index in (7, 8):
            with self.assertRaises(ValueError):
                mission_logic.write_logic(path, ["Target"], False, [{}]*(index-2), standalone=True)
        for index in (0, 6.5, 7, "8"):
            with self.assertRaisesRegex(ValueError, "1 to 6"):
                mission_logic.graph_events({}, [dict(event="start", actions=[dict(kind="objective", value=index)])])

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_sandbox_uses_registered_actor_api(self):
        project = dict(objects=[dict(id="a"*32, kind="Worker", name="VIP"),
                                dict(id="b"*32, kind="Guard", name="Escort", behavior="escort", escortTargetId="a"*32)])
        program = """
local frame, moved
local actors = {{name="Editor_Worker_1",ref=1,alive=true,x=400,y=0,z=100},
                {name="Editor_Guard_2",ref=2,alive=true,x=0,y=0,z=0}}
obm = {
  save = {keep = function() end, loading = function() return false end},
    on=function(k,f) if k=="frame" then frame=f end end,
    world={actors=function() return actors end},
    player={get=function() return {x=0,y=0,z=0} end, state=function() return {} end},
    scene={menu_open=function() return false end},
    mission={actor=function() return 2 end},
    ai={go_to=function(ref,x,y,z) assert(ref==2 and x==310 and y==0 and z==10) moved=true end}
}
""" + sandbox.script(project) + """
assert(sbFindNpcNear(400,0,100,50)==actors[1])
frame(0.1)
assert(moved)
"""
        subprocess.run(["lua", "-"], cwd=self.root, input=program.encode(), check=True)

    def test_graph(self):
        events = dict(start=dict(text="original"))
        mission_logic.graph_events(events, [dict(event="start", actions=[
            dict(kind="flag", value="arrived"), dict(kind="move", value="Porter", point=(100, 0, 25))]),
            dict(event="enter_room", room="Lobby", once=False, actions=[
                dict(kind="require", value="arrived"), dict(kind="text", value='Room "A"')])])
        self.assertEqual(events["start"][0]["text"], "original")
        lua = mission_logic.lua_table(events)
        self.assertIn("obm.ai.go_to(actor, 100, 0, 25, false)", lua)
        self.assertIn('if not m.flags["arrived"] then return end', lua)
        self.assertIn(r'Room \"A\"', lua)
        self.assertIn('["once"] = false', lua)


if __name__ == "__main__":
    unittest.main()
