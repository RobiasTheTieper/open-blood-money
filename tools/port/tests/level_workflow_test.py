"""Level tool regressions that need neither a game installation nor Blender."""
import json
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

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_world_collision_relocation(self):
        world = Path(__file__).resolve().parents[3] / "port/engine/mods/_sdl/world"
        # A changed OCT prefix moves every tree, including PC material
        # variants used by the ground model of a disguise.
        helpers = (world / "objects.inc").read_text().split("-- Read the packed serializer")[0]
        blocks = (world / "geometry.inc").read_text().split("local function textures()")[0]
        fixture = """
local bytes, directory, expected = {}, {zeros(16)}, {}
local offset = 16
local function record(kind, base, fx, id, result)
    local data = pack("<I2I2",129,kind)..zeros(44)..word(id)..zeros(base-52)
    if fx then data = data..fx..zeros(316) end
    data = align(data)
    bytes[#bytes+1] = data
    directory[#directory+1] = pack("<I4I4I4I4",offset,#data,1,0)
    expected[offset+48] = result
    offset = offset+#data
end
for kind,base in pairs({[0]=72,[1]=144,[6]=96}) do
    record(kind,base,nil,101,53)
    record(kind,base,"PMFX",101,53)
    record(kind,base,"DATA",101,101)
    record(kind,base,nil,0,0)
end
record(3,72,nil,101,101)
function resource()
    return word(offset)..word(#directory)..zeros(8)..concat(bytes)..concat(directory)
end
function supply(kind,data)
    for pos,id in pairs(expected) do assert(at(data,pos)==id,"bad tree at "..pos) end
end
"""
        program = "\n".join(helpers.splitlines()[1:] + [fixture] + blocks.splitlines()[1:]
                            + ["finishPrims(nil,{[101]=53})"])
        subprocess.run(["lua", "-"], input=program.encode(), check=True)

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_world_reader_stacked_navigation(self):
        from tools.port.scene import navmesh
        reader = Path(__file__).resolve().parents[3] / "port/engine/mods/_sdl/world/navigation.inc"
        # Run the same reader as the game against two overlapping decks
        # and a ramp returning to a landing at the upper elevation.
        fixture = """
local pack, concat = string.pack, table.concat
local objects, walk = {start={pos={0,0,0}}}, {}
local function bounds() return {1e8,1e8,1e8,-1e8,-1e8,-1e8} end
local function extend(b,p)
    for i=1,3 do b[i]=math.min(b[i],p[i]); b[i+3]=math.max(b[i+3],p[i]) end
end
local function tile(x,z,h,y)
    local a,b,c,d={x,h,z},{x,h,z+200},{x+200,y,z+200},{x+200,y,z}
    walk[#walk+1]={a,b,c}
    walk[#walk+1]={a,c,d}
end
tile(0,0,0,0)
tile(200,0,0,150)
tile(400,0,150,300)
tile(600,0,300,300)
for i=0,3 do tile(i*200,200,300,300) end
tile(0,0,300,300)
"""
        program = fixture + "\n".join(reader.read_text().splitlines()[1:-1]) + """
local out = assert(io.open("navigation.bin", "wb"))
assert(out:write(navigation({})))
assert(out:close())
"""
        # Windows text stdout expands embedded LF bytes in packed records.
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["lua", "-"], input=program.encode(), cwd=tmp, check=True)
            raw = (Path(tmp) / "navigation.bin").read_bytes()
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

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_smart_objects(self):
        # Exercise the actual embedded runtime and the exported routine together.
        source = Path(__file__).resolve().parents[3] / "port/engine/mods/_sdl/interactions.inc"
        library = source.read_text(encoding="utf-8").split('R"OBM(', 1)[1].split(')OBM"', 1)[0]
        (self.root / "library.lua").write_text(library, encoding="utf-8")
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
  on = function(k,f) callbacks[k]=callbacks[k] or {} table.insert(callbacks[k],f) end,
  off = function(k,f) for i,v in ipairs(callbacks[k]) do if f==v then callbacks[k][i]=noop end end end,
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
dofile("library.lua")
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
emit("scene_unload")
assert(not I.status("Seat"))
I.define("Shared",{approach={x=100,y=0,z=20},yaw=90,exclusive=false})
assert(I.use(1,"Shared") and I.use(2,"Shared"))
emit("frame",.1)
assert(I.status("Shared").users==2)
emit("shutdown")
assert(not I.current(1) and not I.current(2))
"""
        subprocess.run(["lua", "-"], cwd=self.root, input=harness, text=True, check=True)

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

    @unittest.skipUnless(shutil.which("lua"), "requires a Lua interpreter")
    def test_required_exit_and_objective_limits(self):
        source = Path(__file__).resolve().parents[3] / "port/engine/mods/_sdl/modluamission.cpp"
        library = source.read_text(encoding="utf-8").split('R"LUA(', 1)[1].split(')LUA"', 1)[0]
        (self.root / "library.lua").write_text(library, encoding="utf-8")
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
  on=function(k,f) callbacks[k]=callbacks[k] or {} table.insert(callbacks[k],f) end,
  log=noop, warn=error, scene={menu_open=function() return false end},
  api={Silevelcontrol__Settargetnum=noop, Silevelcontrol__Remove_Existing_Eventcam=noop},
  scripts={on_message=function(k,f) assert(not hooks[k]) hooks[k]=f end,
           send=function(_,k)
               if k=="CutSequence_StartScene2" then done=done+1 else shown = k=="ActionShow" end
           end},
  world={actors=function() return {{ref=1,name="Target"}} end, actor=function() return {} end,
         ref=function(n) if n=="Exit" then return 2 elseif n=="Controllers!EscapeCut" then return 3 end end},
  player={get=function() return player end}
}
obm.mission=dofile("library.lua")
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
            subprocess.run(["lua", "-", message], cwd=self.root, input=harness.encode(), check=True)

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
    on=function(k,f) if k=="frame" then frame=f end end,
    world={actors=function() return actors end},
    player={get=function() return {x=0,y=0,z=0} end},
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
