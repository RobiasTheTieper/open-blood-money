-- Run twice on animated_level.py: the first run plays its animations on 47 and
-- the guard, saves and loads. The second finds the guard still at it.
local KNOCK, TIE = "animations/knock.anm", "animations/straighten_tie.anm"
local guard
for _, person in ipairs(obm.world.actors()) do
    if person.name:find("Night_Guard") then guard = person.ref end
end

local function frame(ref, name)
    return (obm.ai.clip(ref, name))
end
local function advances(ref, name)
    local first = frame(ref, name)
    assert(first, name .. " does not play")
    obm.dev.wait_until(function() return frame(ref, name) ~= first end, 60)
    assert(frame(ref, name) ~= first, name .. " stands still")
end
-- 47 is busy for exactly as long as his animation, and stays where he is.
local function tie()
    local from, start = obm.player.get(), nil
    obm.dev.wait_until(function() start = obm.player.play_anim(TIE) return start end, 600)
    local began = obm.time.now()
    assert(start and not obm.player.play_anim(TIE), "47 does not straighten his tie")
    obm.dev.wait_until(function() return obm.player.play_anim(TIE) == true end, 600)
    local took, to = obm.time.now() - began, obm.player.get()
    assert(math.abs(took - 1.8) < .2, ("the tie took %.2f s"):format(took))
    assert((to.x - from.x) ^ 2 + (to.z - from.z) ^ 2 < 1, "47 moved")
end
local function knock()
    assert(obm.ai.play_anim(guard, KNOCK, { upper_body = true, loop = true, lock = true }))
    obm.dev.wait(20)
    advances(guard, KNOCK)
end

ANIMATED_RUN = (ANIMATED_RUN or 0) + 1
if ANIMATED_RUN == 1 then
    local names = obm.ai.anims(guard, "animations/")
    assert(#names == 2 and table.concat(names, " "):find(KNOCK, 1, true), "the mod's animations are not listed")
    local info = obm.ai.anim_info(guard, KNOCK)
    assert(info.upper_body and math.abs(info.duration - 1.56) < .01, "the knock is not what was exported")
    assert(not obm.ai.anim_info(guard, TIE).upper_body, "the tie plays on the upper body only")
    assert(not obm.ai.play_anim(guard, TIE, { upper_body = true }), "a whole-body animation played over the legs")
    assert(not obm.ai.play_anim(guard, "animations/missing.anm"), "a missing animation played")
    knock()
    tie()
    assert(obm.save.quick_save(), "cannot save here")
    obm.dev.wait(30)
    obm.ai.release(guard, KNOCK)
    obm.dev.wait(60)
    assert(not frame(guard, KNOCK), "the guard goes on after the release")
    assert(obm.save.quick_load(), "cannot load")
    return "saved and loading"
end

obm.dev.wait_until(function() return obm.scene.loading() end, 2000)
obm.dev.wait_until(function() return not obm.scene.loading() and obm.player.get() end, 40000)
for _, person in ipairs(obm.world.actors()) do
    if person.name:find("Night_Guard") then guard = person.ref end
end
advances(guard, KNOCK)
-- The clock hardly moves in the first frames after loading.
local loaded = obm.time.now()
obm.dev.wait_until(function() return obm.time.now() > loaded + .5 end, 5000)
advances(guard, KNOCK)
obm.ai.release(guard, KNOCK)
obm.dev.wait(60)
assert(not frame(guard, KNOCK), "the guard goes on after the release")
knock()
obm.ai.release(guard, KNOCK)
tie()
return "the animations play, and go on after loading"
