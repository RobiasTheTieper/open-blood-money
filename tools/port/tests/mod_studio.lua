-- Drive the same Workbench panels with deterministic inputs in the portable host.
obm.draw3d = {}
local Studio = require("studio")
local selected, branch
local ui = obm.ui
local function noop() end
local function identity(_, v)
    return v
end
ui.text, ui.text_wrapped, ui.text_disabled, ui.colored = noop, noop, noop, noop
ui.same_line, ui.separator, ui.copy_to_clipboard = noop, noop, noop
ui.button = function(label)
    return label == selected
end
ui.input_text, ui.checkbox, ui.slider_float = identity, identity, identity
ui.collapsing_header = function()
    return true
end
ui.combo = function(label, index)
    if label == "On completion" and branch then return branch end
    return index
end
ui.transform = function(_, x, y, z)
    return x, y, z
end
obm.draw3d.line, obm.draw3d.circle, obm.draw3d.box = noop, noop, noop
obm.debug.evaluate = function()
    local t = { a = 3, b = { 1, 2 } }
    t.self = t
    return t
end
local p = obm.world.player()
local function press(tab, label)
    selected = label
    Studio.draw(tab, p, 2, 2, "")
    Studio.hud(tab)
end
Studio.load("studio")
press(10, "Add objective here")
press(10, "Add encounter")
press(10, "Add objective here")
press(10, "Save draft")
local nodes = obm.storage.read("studio")
assert(#nodes == 2 and nodes[2].goals[1].radius == 120)
nodes[1].goals[1].destination = 2
obm.storage.write("studio", nodes)
press(10, "Reload draft")
press(10, "Test from start")
local goal = assert(obm.objectives.get("workbench.1"))
assert(goal:advance() and obm.objectives.get("workbench.1") ~= goal)
press(10, "Stop preview")
assert(not obm.objectives.get("workbench.1"))
local stopped
obm.ai.anims = function()
    return { "walk" }
end
obm.ai.anim_info = function()
    return { duration = 1 }
end
obm.ai.clip = function()
    return 1, 0, 1, 25
end
obm.animation.play = function()
    return {
        ref = 2,
        name = "walk",
        opts = {},
        blend = noop,
        stop = function()
            stopped = true
        end,
    }
end
press(11, "Play / restart")
press(11, "Stop clip")
assert(stopped)
obm.world.object = function()
    return {
        identity = 42,
        ref = 2,
        x = 0,
        y = 0,
        z = 0,
        path = "sample",
        bounds = { min = { 0, 0, 0 }, max = {
            1,
            1,
            1,
        } },
    }
end
obm.world.components = function()
    return { rigid_body = true }
end
obm.physics.velocity = function()
    return obm.vec3(1, 0, 0), 1
end
local released = false
obm.physics.constraint = function()
    return {
        disconnect = function()
            released = true
        end,
    }
end
press(12, "Anchor spring here")
press(12, "Release spring")
assert(released)
obm.world.path = function()
    return {}, 0
end
for _, label in ipairs({
    "Start here",
    "End here",
    "Block here",
    "Find path",
    "Clear obstacles",
    "Sample reachable ground around player",
}) do
    press(13, label)
end
press(14, "Evaluate")
local scope = obm.scope("preview")
scope:run(function()
    obm.on("frame", noop)
end)
press(15)
scope:disconnect()
