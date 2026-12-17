local Builder = require("builder")
local ui, world, draw = obm.ui, obm.world, obm.draw3d
local M = {}
local green, red, blue = 0x65ef99, 0xff6859, 0x68ceff
local key, stages, stage, index, running, clip, body, spring, anchor, box
local start, finish, route, blocks, samples, clips, search, actor, chosen
---@type string?
local status = ""
local expression, modId, live, value = "obm.world.player()", "", false, nil
local weight, fade, speed, loop, upper, blockRadius, rest = 1, 0.3, 1, true, false, 120, 100
local function point(p)
  return { x = p.x, y = p.y, z = p.z }
end
local function disconnect(h)
  if h then h:disconnect() end
end
local function output(ok, err)
  status = ok and "Ready" or tostring(err or "Unavailable")
end
function M.load(storageKey)
  key = storageKey
  stages = obm.storage.read(key) or { { name = "Start", goals = {} } }
  stage, index, status = 1, 1, ""
  running, clip, body, spring, anchor, box = nil, nil, nil, nil, nil, nil
  start, finish, route, blocks, samples = nil, nil, nil, {}, {}
  clips, search, actor, chosen = {}, nil, nil, 1
  value, live = nil, false
end
local function mission(p)
  local names = {}
  for i, node in ipairs(stages) do
    names[i] = i .. "  " .. node.name
  end
  local nextStage = ui.combo("Encounter", stage, names)
  if stage ~= nextStage then
    stage, index = nextStage, 1
  end
  if ui.button("Add encounter") then
    stage, index = #stages + 1, 1
    stages[stage] = { name = "Encounter " .. stage, goals = {} }
    return
  end
  ui.same_line()
  if #stages > 1 and ui.button("Remove encounter") then
    table.remove(stages, stage)
    for _, n in ipairs(stages) do
      for _, g in ipairs(n.goals) do
        if g.destination == stage then
          g.destination = 0
        elseif g.destination > stage then
          g.destination = g.destination - 1
        end
      end
    end
    stage, index = 1, 1
    return
  end
  local node = stages[stage]
  node.name = ui.input_text("Name", node.name)
  local goals = node.goals
  if ui.button("Add objective here") then
    index = #goals + 1
    goals[index] = { title = "Destination " .. index, radius = 120, position = point(p), destination = 0 }
  end
  if #goals > 0 then
    local titles = {}
    for i, g in ipairs(goals) do
      titles[i] = i .. "  " .. g.title
    end
    index = ui.combo("Objective", index, titles)
    local g = goals[index]
    g.title = ui.input_text("Title", g.title)
    g.radius = ui.slider_float("Trigger radius", g.radius, 5, 1000)
    table.insert(names, 1, "Stay in encounter")
    g.destination = ui.combo("On completion", g.destination + 1, names) - 1
    if ui.button("Move trigger here") then g.position = point(p) end
    ui.same_line()
    if ui.button("Delete objective") then
      table.remove(goals, index)
      index = 1
      return
    end
    local a = g.position
    a.x, a.y, a.z = ui.transform("goal", a.x, a.y, a.z, 0, 10, 15)
  end
  ui.separator()
  if ui.button("Save draft") then output(obm.storage.write(key, stages)) end
  ui.same_line()
  if ui.button("Reload draft") then
    stages = obm.storage.read(key) or stages
    stage, index = 1, 1
  end
  ui.same_line()
  if ui.button("Copy JSON") then ui.copy_to_clipboard(assert(obm.json.encode(stages))) end
  if running then
    ui.text("Preview   " .. running.id)
    for _, goal in pairs(running.active.scenario.goals) do
      ui.colored(goal.complete and green or blue, goal.title)
    end
    if ui.button("Stop preview") then
      running:disconnect()
      running = nil
    end
  elseif ui.button("Test from start") then
    local ok, def = pcall(Builder.compile, stages)
    if ok then
      running, status = obm.mission.director(def)
      status = status or "Preview running"
    else
      status = tostring(def)
    end
  end
end

local function animation(ref, filter)
  if clip and ui.button("Stop clip") then
    clip:stop()
    clip = nil
  end
  if not ref then
    ui.text("Select an actor in People")
    return
  end
  if actor ~= ref or search ~= filter then
    clips = obm.ai.anims(ref, filter) or {}
    actor, search, chosen = ref, filter, 1
  end
  if #clips == 0 then
    ui.text("No matching clips")
    return
  end
  chosen = ui.combo("Clip", chosen, clips)
  local name = clips[chosen]
  local info = obm.ai.anim_info(ref, name)
  if info then ui.text(("%.2f s   %s"):format(info.duration, info.upper_body and "Upper body" or "Full body")) end
  loop = ui.checkbox("Loop", loop)
  upper = ui.checkbox("Upper body", upper)
  speed = ui.slider_float("Speed", speed, 0.1, 3)
  fade = ui.slider_float("Blend seconds", fade, 0, 2)
  local w = ui.slider_float("Weight", weight, 0, 1)
  if w ~= weight and clip and not clip.done then clip:mix(w) end
  weight = w
  if ui.button("Play / restart") then
    if clip and (clip.ref ~= ref or clip.opts.upper_body ~= upper) then
      clip:stop()
      clip = nil
    end
    local nextClip, err =
      obm.animation.play(ref, name, { weight = w, lock = true, loop = loop, speed = speed, upper_body = upper })
    if nextClip then
      clip = nextClip
      clip:blend(fade)
    end
    output(nextClip, err)
  end
  if clip and not clip.done then
    local frame, _, _, last = obm.ai.clip(clip.ref, clip.sequence or clip.name)
    if frame then ui.text(("%s   %.1f / %d"):format(clip.name, frame, last or 0)) end
  end
end

local function releaseBody()
  disconnect(spring)
  disconnect(body)
  body, spring, anchor = nil, nil, nil
end
local function physics(p, ref)
  local row = ref and world.object(ref)
  if box and (not row or box.identity ~= row.identity) then releaseBody() end
  box = row
  if not row then
    ui.text("Choose a prop in Object tree")
    return
  end
  ui.text_wrapped(row.path)
  local components = world.components(ref)
  ui.text_wrapped(obm.debug.inspect(components))
  local v, m = obm.physics.velocity(ref)
  if v then
    ui.text(("Velocity   %.2f  %.2f  %.2f    Mass   %s"):format(v.x, v.y, v.z, tostring(m)))
    if ui.button("Zero velocity") then output(obm.physics.set_velocity(ref, { x = 0, y = 0, z = 0 })) end
    rest = ui.slider_float("Rest length", rest, 0, 1000)
    if ui.button("Anchor spring here") then
      disconnect(spring)
      anchor = point(p)
      spring, status = obm.physics.constraint(ref, anchor, { length = rest, damping = 1 })
      status = status or "Spring attached"
    end
    if spring and ui.button("Release spring") then
      disconnect(spring)
      spring, anchor = nil, nil
    end
  elseif ui.button("Attach rigid body") then
    body, status = obm.physics.body(ref)
    status = status or "Attached"
  end
  if body and ui.button("Detach preview body") then releaseBody() end
end

local function nav(p)
  if ui.button("Start here") then
    start = point(p)
    route, samples = nil, {}
  end
  ui.same_line()
  if ui.button("End here") then
    finish = point(p)
    route = nil
  end
  blockRadius = ui.slider_float("Obstacle radius", blockRadius, 10, 600)
  if ui.button("Block here") then
    local at = point(p)
    blocks[#blocks + 1] = { at = at, r = blockRadius, h = obm.navigation.obstacle(at, blockRadius) }
    route, samples = nil, {}
  end
  ui.same_line()
  if ui.button("Clear obstacles") then
    for _, b in ipairs(blocks) do
      disconnect(b.h)
    end
    blocks, route, samples = {}, nil, {}
  end
  if start and finish and ui.button("Find path") then
    local path, cost = obm.navigation.path(start, finish)
    route = { start }
    for _, pt in ipairs(path or {}) do
      route[#route + 1] = pt
    end
    route[#route + 1] = finish
    route.failed = not path
    status = path and ("Cost   " .. tostring(cost)) or "No path"
  end
  if start and ui.button("Sample reachable ground around player") then
    samples = {}
    for x = -2, 2 do
      for z = -2, 2 do
        local pt = { x = p.x + x * 100, y = p.y, z = p.z + z * 100 }
        samples[#samples + 1] = { point = pt, ok = obm.navigation.reachable(start, pt) }
      end
    end
  end
  ui.text_disabled("Green reachable   Red inaccessible   Blue obstacle")
end

local function variables(filter)
  local mods = { obm.mods.current() }
  local selected = 1
  for _, mod in ipairs(obm.mods.list()) do
    if mod.active and mod.id ~= mods[1] then mods[#mods + 1] = mod.id end
    if mod.id == modId and mod.id ~= mods[1] and mod.active then selected = #mods end
  end
  modId = mods[ui.combo("Environment", selected, mods)]
  expression = ui.input_text("Expression", expression, 512)
  live = ui.checkbox("Evaluate each draw", live)
  if ui.button("Evaluate") or live then
    local err
    value, err = obm.debug.evaluate(expression, modId)
    if err then
      live = false
      status = err
    else
      status = ""
    end
  end
  local seen, left = {}, 256
  local function show(path, item, depth)
    left = left - 1
    if type(item) ~= "table" or seen[item] or depth == 8 then
      ui.text_wrapped(path .. " = " .. (seen[item] and "<cycle>" or tostring(item)))
      return
    end
    if not ui.collapsing_header(path, depth == 0) then return end
    seen[item] = true
    local entries = {}
    for k, v in next, item do
      local name = tostring(k)
      if depth > 0 or name:lower():find(filter:lower(), 1, true) then
        entries[#entries + 1] = { key = name, item = v }
      end
      if #entries >= left then break end
    end
    table.sort(entries, function(a, b)
      return a.key < b.key
    end)
    for _, e in ipairs(entries) do
      if left <= 0 then break end
      show(path .. "." .. e.key, e.item, depth + 1)
    end
    seen[item] = nil
  end
  show(modId, value, 0)
  if left <= 0 then ui.text_disabled("Display limited to 256 entries") end
end

local function resources(filter)
  local rows = obm.debug.dependencies("*")
  local scopes = obm.debug.scopes("*")
  local layers = obm.resources.list()
  local function matches(text)
    return text:lower():find(filter:lower(), 1, true)
  end
  for _, s in ipairs(scopes) do
    local label = s.owner .. " / " .. s.label .. " #" .. s.id .. "   (" .. s.resources .. ")"
    if matches(label) and ui.collapsing_header(label, false) then
      ui.text_disabled(s.source)
      for i, r in ipairs(rows) do
        if r.owner == s.owner and r.scope == s.id then
          ui.text(
            ("#%d   %s%s%s"):format(
              i,
              r.kind,
              r.parent and "   depends on #" .. r.parent or "",
              r.child and "   owns scope #" .. r.child or ""
            )
          )
        end
      end
    end
  end
  ui.separator()
  for _, r in ipairs(layers) do
    local label = r.owner .. " / " .. r.key .. "   priority " .. r.priority
    if matches(label) then
      ui.colored(r.active and green or red, label)
      ui.text_disabled(r.source)
    end
  end
end

function M.draw(tab, p, selected, ref, filter)
  if tab == 14 then
    variables(filter)
  elseif tab == 15 then
    resources(filter)
  elseif not key or not p then
    ui.text("Load a mission first")
    return
  elseif tab == 10 then
    mission(p)
  elseif tab == 11 then
    animation(selected, filter)
  elseif tab == 12 then
    physics(p, ref)
  elseif tab == 13 then
    nav(p)
  end
  if status and status ~= "" then ui.text_wrapped(tostring(status)) end
end
local function circle(a, r, c)
  draw.circle(a.x, a.y + 2, a.z, r, c, 0.9, true)
end
local function line(a, b, c)
  draw.line(a.x, a.y, a.z, b.x, b.y, b.z, c, 1, true)
end
function M.hud(tab)
  if not key then return end
  if tab == 10 then
    for i, g in ipairs(stages[stage].goals) do
      local p = g.position
      circle(p, g.radius, i == index and green or blue)
      local target = stages[g.destination]
      if target and target.goals[1] then line(p, target.goals[1].position, blue) end
      local x, y = obm.hud.world_to_screen(p.x, p.y + 40, p.z)
      if x then obm.hud.text(x, y, 16, 0xffffff, 1, g.title) end
    end
  elseif tab == 12 and box then
    local a, b = box.bounds.min, box.bounds.max
    draw.box(
      (a[1] + b[1]) / 2,
      (a[2] + b[2]) / 2,
      (a[3] + b[3]) / 2,
      (b[1] - a[1]) / 2,
      (b[2] - a[2]) / 2,
      (b[3] - a[3]) / 2,
      green,
      1,
      true
    )
    local v = obm.physics.velocity(box.ref)
    if v then line(box, { x = box.x + v.x, y = box.y + v.y, z = box.z + v.z }, blue) end
    if spring then line(box, anchor, red) end
  elseif tab == 13 then
    if route then obm.navigation.draw(route, route.failed and red or green) end
    if start then circle(start, 30, green) end
    if finish then circle(finish, 30, red) end
    for _, b in ipairs(blocks) do
      circle(b.at, b.r, blue)
    end
    for _, sample in ipairs(samples) do
      circle(sample.point, 25, sample.ok and green or red)
    end
  end
end
return M
