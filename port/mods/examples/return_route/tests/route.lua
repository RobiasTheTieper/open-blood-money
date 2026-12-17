-- Simulated walk. The first frame puts the player inside both triggers.
local x, frame = 0, 0
local original = obm.world.get_pos
rawset(obm.world, "get_pos", function()
  return x, 0, 0
end)
obm.on("frame", function()
  frame = frame + 1
  if frame == 1 then
    assert(not obm.objectives.complete())
    x = 1200
  elseif frame == 2 then
    assert(obm.objectives.get("out").complete and not obm.objectives.complete())
    x = 5
  elseif frame == 3 then
    assert(obm.objectives.complete())
    assert(obm.storage.read("practice").sim > 0)
    rawset(obm.world, "get_pos", original)
  end
end, { priority = -10 })
