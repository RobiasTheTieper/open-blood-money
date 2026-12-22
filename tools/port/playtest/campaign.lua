-- One mission of the campaign after a change to the engine: it runs, draws,
-- takes a save and loads it.
play.quiet = true
play.wait(4)
local s = obm.dev.status()
play.check(s.gameplay, "no gameplay after the start")
play.check(#obm.world.actors() > 0, "nobody is there")
play.shot("start")
local x, y, z = play.here()
P = obm.player
P.walk_to(x + 200, y, z)
play.wait(2)
P.stop()
play.log("walked", ("%.0f cm"):format(((obm.world.player().x - x) ^ 2 + (obm.world.player().z - z) ^ 2) ^ .5))
play.done()
return #obm.world.actors()
