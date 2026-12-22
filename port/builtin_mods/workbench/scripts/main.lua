local Catalogue = require("catalogue")
local Generate = require("generate")
local Levels = require("levels")
local Validate = require("validate")
local Schedule = require("schedule")
local Photos = require("photos")
local ui = obm.ui
local Inspect = require("inspect")
local Studio = require("studio")
local sections = {
  "People",
  "Items",
  "Map and rooms",
  "Placements",
  "Events",
  "Seed tests",
  "Object tree",
  "Runtime",
  "Profiler",
  "Mission editor",
  "Animation preview",
  "Physics inspector",
  "Navigation",
  "Lua variables",
  "Resource dependencies",
  "Level view",
}
local parts = {
  { "rooms", "Rooms" },
  { "openings", "Openings (red: hidden by a door)" },
  { "nav", "Walkable floor (red: out of reach)" },
  { "people", "People and their paths" },
  { "sight", "What people see and last noticed" },
  { "xray", "Through walls" },
}
local kinds = { "Spawn", "Interaction", "Patrol", "Meeting", "Object", "Trigger", "Objective" }
local tab, index, kind = 1, 1, 1
local filter, message = "", ""
local points, events, plans = {}, {}, {}
local selected, partner, test, tracing, preview, portrait
local level, key, model
local tested, placed = {}, {}
local selection, snap, degrees, handles = {}, 10, 15, true

local function loaded(scene)
  tested, placed, selection = {}, {}, {}
  level = scene:upper():match("^(M%d%d)_MAIN$")
  key = "points_" .. scene:gsub("[^%w_]", "_"):sub(1, 48)
  Studio.load("studio_" .. key:sub(8))
  Inspect.load("edits_" .. key:sub(8))
  points = obm.storage.read(key) or {}
  selected, partner, test, portrait = nil, nil, nil, nil
  plans, message, index, model = {}, "", 1, nil
end

local function trace(name, ...)
  if name == "frame" or name == "hud_draw" or name == "ui_draw" then return end
  local data = obm.json.encode({ ... }) or ""
  table.insert(events, 1, string.format("%.2f  %s  %s", obm.mission.level_time(), name, data:sub(1, 300)))
  events[41] = nil
end

local function listed(items)
  local names, matches = {}, {}
  for _, item in ipairs(items) do
    local name = (item.name or item.kind or item.text or "")
      .. "   "
      .. (item.room or item.class or item.role or "")
    if name:lower():find(filter:lower(), 1, true) then
      names[#names + 1] = name
      matches[#matches + 1] = item
    end
  end
  if #names == 0 then
    ui.text("No matches")
    return
  end
  index = ui.combo("Object", math.min(index, #names), names)
  return matches[index]
end

local function people(p)
  local actor = listed(obm.world.actors())
  if not actor then return end
  selected = actor.ref
  ui.text_wrapped(obm.json.encode(actor))
  ui.text_wrapped(obm.json.encode(obm.ai.observe(selected) or {}))
  ui.text_wrapped(obm.json.encode(obm.ai.state(selected) or {}))
  if ui.button("Select meeting partner") then partner = selected end
  ui.same_line()
  if ui.button("Capture visible portrait") then
    local result, reason = Photos.capture(selected, "inspection")
    portrait, message = result, reason or "Portrait captured"
  end
  if ui.button("Walk here") then message = obm.ai.go_to(selected, p.x, p.y, p.z) and "Walking" or "No path" end
  ui.same_line()
  if ui.button("Stop patrol") then
    plans[selected] = nil
    obm.ai.clear_patrol(selected)
    obm.ai.stop(selected)
  end
end

local function equipment(p)
  model = nil
  local item = listed(obm.world.item_templates())
  if not item then return end
  ui.text_wrapped(obm.json.encode(item))
  model = item.name
  ui.text_wrapped("Catalogue   " .. (Catalogue[item.name] or "Unlisted"))
  if ui.button("Give to player") then
    local ref, error = obm.player.grant_item(item.name)
    message = ref and "Delivered " .. ref or error or "Delivery failed"
  end
  ui.same_line()
  if ui.button("Place here") then
    local ref = obm.world.spawn_item(item.name, p.x, p.y + 10, p.z)
    message = ref and "Placed " .. tostring(ref) or "Placement failed"
  end
  for _, entry in ipairs(obm.player.inventory()) do
    if entry.template == item.name then ui.text_wrapped(obm.json.encode(entry)) end
  end
end

local function map(p)
  local room = obm.world.room_at(p.x, p.y, p.z)
  ui.text_wrapped(obm.json.encode(room or {}))
  ---@type table[]
  local icons = obm.world.map_icons({ navigation = true })
  for _, entry in ipairs(obm.world.rooms()) do
    icons[#icons + 1] = entry
  end
  for _, label in ipairs(obm.world.map_labels()) do
    icons[#icons + 1] = label
  end
  local icon = listed(icons)
  if icon then ui.text_wrapped(obm.json.encode(icon)) end
end

local function interacted()
  obm.mission.show_info("TEST INTERACTION", false)
end

local function placements(p)
  kind = ui.combo("Kind", kind, kinds)
  local aim = obm.camera.get_pose()
  local function at_cursor()
    if not aim then return end
    return obm.world.raycast(
      aim.x,
      aim.y,
      aim.z,
      aim.x + aim.fx * 10000,
      aim.y + aim.fy * 10000,
      aim.z + aim.fz * 10000
    )
  end
  if ui.button("Record here") then
    points[#points + 1] = { x = p.x, y = p.y, z = p.z, kind = kinds[kind], radius = 180, wait = 2 }
    index = #points
  end
  ui.same_line()
  if ui.button("Place at crosshair") then
    local hit = at_cursor()
    if hit then
      points[#points + 1] = { x = hit.x, y = hit.y, z = hit.z, kind = kinds[kind], radius = 180, wait = 2 }
      index, preview = #points, true
    else
      message = "Aim at a surface"
    end
  end
  ui.same_line()
  if ui.button("Save") then message = obm.storage.write(key, points) and "Saved " .. key or "Write failed" end
  ui.same_line()
  if ui.button("Copy JSON") then ui.copy_to_clipboard(obm.json.encode(points, true)) end
  preview = ui.checkbox("Draw points in game", preview or false)
  if #points == 0 then return end
  local names, route = {}, {}
  for i, point in ipairs(points) do
    names[i] = string.format("%d   %s   %.0f, %.0f, %.0f", i, point.kind, point.x, point.y, point.z)
    if point.kind == "Patrol" then route[#route + 1] = point end
  end
  index = ui.combo("Point", math.min(index, #points), names)
  local point = points[index]
  selection[point] = ui.checkbox("Include in group", selection[point] or false)
  ui.same_line()
  if ui.button("Clear group") then selection = {} end
  handles = ui.checkbox("Drag axes and yaw in scene", handles)
  snap = ui.slider_int("Grid spacing", snap, 0, 100)
  degrees = ui.slider_int("Angle snap", degrees, 0, 90)
  local function transform(x, y, z, yaw)
    local delta = yaw - (point.yaw or 0)
    local origin = obm.vec3(point.x, point.y, point.z)
    for _, p in ipairs(points) do
      if p == point or selection[p] then
        local offset = obm.vec3(p.x, p.y, p.z) - origin
        offset = offset:rotate_y(delta)
        p.x, p.y, p.z = x + offset.x, y + offset.y, z + offset.z
        p.yaw = ((p.yaw or 0) + delta) % 360
        if placed[p] then placed[p]:move(p, p.yaw) end
      end
    end
  end
  if handles then
    local x, y, z, yaw, changed =
      ui.transform("point" .. index, point.x, point.y, point.z, point.yaw or 0, snap, degrees)
    if changed then transform(x, y, z, yaw) end
  end
  for _, axis in ipairs({ "x", "y", "z", "yaw" }) do
    local step = math.max(1, axis == "yaw" and degrees or snap)
    local delta = 0
    if ui.small_button("-##" .. axis) then delta = -step end
    ui.same_line()
    ui.text(string.format("%s  %.1f", axis, point[axis] or 0))
    ui.same_line()
    if ui.small_button("+##" .. axis) then delta = step end
    if delta ~= 0 then
      transform(
        point.x + (axis == "x" and delta or 0),
        point.y + (axis == "y" and delta or 0),
        point.z + (axis == "z" and delta or 0),
        (point.yaw or 0) + (axis == "yaw" and delta or 0)
      )
    end
  end
  if ui.button("Duplicate selection") then
    local copies = {}
    for i = 1, #points do
      local item = points[i]
      if item == point or selection[item] then
        local clone = {}
        for k, v in pairs(item) do
          clone[k] = v
        end
        clone.x = clone.x + math.max(1, snap)
        points[#points + 1] = clone
        copies[clone] = true
        if item == point then index = #points end
      end
    end
    selection = copies
    return
  end
  if point.kind == "Object" then
    point.source = ui.input_text("Source object path", point.source or "")
    if ui.button("Create preview") then
      local ref = obm.world.ref(point.source)
      if ref then
        if placed[point] then placed[point]:destroy() end
        local object, reason = obm.entity.create("Preview" .. index, { clone = ref, position = point })
        placed[point], message = object, reason or "Preview created"
      else
        message = "Select a valid source path"
      end
    end
    if placed[point] then
      placed[point]:move(point, point.yaw)
      if ui.button("Clear preview") then
        placed[point]:destroy()
        placed[point] = nil
      end
    end
  end
  if point.kind == "Trigger" or point.kind == "Objective" then
    point.title = ui.input_text("Message", point.title or "Reached the marker")
    if tested[point] then
      if ui.small_button("Stop test") then
        tested[point]:remove()
        tested[point] = nil
      end
    elseif ui.small_button("Test zone") then
      local slot
      if point.kind == "Objective" then slot = obm.mission.add_objective(point.title, false) end
      tested[point] = obm.trigger.sphere({
        id = "workbench_" .. obm.dev.frame(),
        position = point,
        radius = point.radius,
        once = true,
        on_enter = function()
          if slot then obm.mission.complete_objective(slot, true) end
          obm.mission.show_info(point.title, false)
          tested[point] = nil
        end,
      })
    end
  end
  if point.kind == "Interaction" or point.kind == "Trigger" or point.kind == "Objective" then
    point.radius = ui.slider_int("Radius", point.radius, 30, 600)
  end
  if point.kind == "Patrol" then point.wait = ui.slider_int("Wait", point.wait, 0, 60) end
  if ui.button("Move here") then transform(p.x, p.y, p.z, point.yaw or 0) end
  ui.same_line()
  if ui.button("Visit") then obm.world.set_pos(p.ref, point.x, point.y, point.z) end
  ui.same_line()
  if ui.button("Remove") then
    if tested[point] then
      tested[point]:remove()
      tested[point] = nil
    end
    if placed[point] then
      placed[point]:destroy()
      placed[point] = nil
    end
    selection[point] = nil
    table.remove(points, index)
    return
  end
  if point.kind == "Interaction" and ui.button("Test interaction here") then
    obm.actions.register(
      "workbench",
      { label = "TEST", x = point.x, y = point.y, z = point.z, radius = point.radius },
      interacted
    )
  end
  if ui.button("Remove test interaction") then obm.actions.unregister("workbench") end
  if selected and #route >= 2 and #route <= 12 and ui.button("Test selected person's patrol") then
    message = obm.ai.set_patrol(selected, route, 140, { pathfind = true }) and "Patrolling" or "No route"
  end
  if selected and partner and selected ~= partner and point.kind == "Meeting" and ui.button("Test meeting") then
    Schedule.meet(plans, selected, partner, point, obm.mission.level_time(), 30)
    message = "Meeting every 30 seconds"
  end
end

local function inspect_events()
  local usage = obm.debug.resources("*")
  ui.text(
    string.format(
      "Listeners %d/%d   Tasks %d/%d   Dropped %d",
      usage.listeners,
      usage.limits.listeners,
      usage.tasks,
      usage.limits.tasks,
      usage.dropped_events
    )
  )
  if ui.button(tracing and "Stop recording" or "Record events") then
    if tracing then
      tracing:disconnect()
      tracing = nil
    else
      tracing = obm.on("*", trace)
    end
  end
  ui.same_line()
  if ui.button("Clear") then events = {} end
  for _, event in ipairs(events) do
    if event:lower():find(filter:lower(), 1, true) then ui.text_wrapped(event) end
  end
end

local function seeds()
  if not Levels[level] then
    ui.text("No contract data for this map")
    return
  end
  if ui.button("Check 1,024 seeds") then test = { snap = Generate.snapshot(), seed = 0 } end
  if not test then return end
  ui.text(test.seed .. " / 1024   " .. (test.code or ""))
  if test.failure then
    ui.text(test.failure)
    if ui.button("Copy failing code") then ui.copy_to_clipboard(test.code) end
  elseif test.seed < 1024 and ui.button("Stop") then
    test = nil
  end
end

local function level_view()
  local view, changed = obm.dev.view(), false
  for _, part in ipairs(parts) do
    local value, clicked = ui.checkbox(part[2], view[part[1]])
    if clicked then
      view[part[1]], changed = value, true
    end
  end
  local range, moved = ui.slider_float("Range (m)", view.range / 100, 5, 100)
  if moved then
    view.range, changed = range * 100, true
  end
  if changed then obm.dev.view(view) end
end

local function draw()
  local p = obm.world.player()
  local choice = ui.combo("Inspect", tab, sections)
  if choice ~= tab then
    tab, index, filter, message = choice, 1, "", ""
  end
  if tab ~= 4 and tab ~= 6 and tab ~= 16 then filter = ui.input_text("Filter", filter) end
  if tab <= 7 and (not p or not key) then
    ui.text("Load a mission first")
    return
  end
  if p and key and ui.button("Export scene") then
    local data = Generate.snapshot()
    data.template_set = nil
    data.scene = obm.scene.name()
    message = obm.storage.write("dump_" .. key:sub(8):lower(), data) and "Exported" or "Export failed"
  end
  ui.same_line()
  ui.text(message)
  ui.separator()
  if tab == 1 then
    people(p)
  elseif tab == 2 then
    equipment(p)
  elseif tab == 3 then
    map(p)
  elseif tab == 4 then
    placements(p)
  elseif tab == 5 then
    inspect_events()
  elseif tab == 6 then
    seeds()
  elseif tab == 7 then
    Inspect.tree(filter)
  elseif tab == 8 then
    Inspect.runtime(filter)
  elseif tab == 9 then
    Inspect.profiler(filter)
  elseif tab == 16 then
    level_view()
  else
    Studio.draw(tab, p, selected, Inspect.selected(), filter)
  end
end

local function frame()
  if next(plans) then Schedule.update(plans, obm.mission.level_time()) end
  if test and not test.failure and test.seed < 1024 then
    test.code, test.failure = Validate.seed(level, test.snap, test.seed)
    if not test.failure then test.seed = test.seed + 1 end
  end
end

local function hud()
  if obm.debug.is_open() then
    Studio.hud(tab)
    local size = obm.hud.size()
    if portrait and tab == 1 then obm.hud.image(portrait.id, size.w - 170, size.h - 220, 150, 200) end
    if model and tab == 2 then obm.hud.item_silhouette(size.w - 135, size.h - 120, 230, 160, model, 1) end
  end
  if not preview then return end
  local previous
  for i, point in ipairs(points) do
    if point.kind == "Patrol" then
      if previous then
        obm.draw3d.line(previous.x, previous.y, previous.z, point.x, point.y, point.z, 0x66ee99, 1, true)
      end
      previous = point
    elseif point.kind == "Trigger" or point.kind == "Objective" then
      obm.draw3d.sphere(point.x, point.y, point.z, point.radius, 0xfcca49, 0.6, true)
    end
    local x, y = obm.hud.world_to_screen(point.x, point.y + 30, point.z)
    if x then
      obm.hud.circle(x, y, 5, selection[point] and 0x66ee99 or 0xfcca49, 1)
      obm.hud.text(x + 10, y, 16, 0xffffff, 1, i .. " " .. point.kind)
    end
  end
end

obm.on("scene_loaded", loaded)
obm.on("frame", frame)
obm.on("hud_draw", hud)
obm.debug.add_tab("Workbench", draw)
