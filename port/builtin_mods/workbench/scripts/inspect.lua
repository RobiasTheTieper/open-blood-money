local ui, world, debug = obm.ui, obm.world, obm.debug
local M = {}
local current, undo, property, edit, status, page
local redo, saved, saveKey, persist
local watch, watches, conflicts, sources = "", {}, false, false

function M.reset()
  redo, saved, saveKey, persist = {}, {}, nil, false
  current, undo, property, edit, status, page = nil, {}, nil, "", "", 1
end
M.reset()

local function matches(text, filter)
  return text:lower():find(filter:lower(), 1, true) ~= nil
end

function M.selected()
  return current
end
local function select_node(ref)
  current, property, edit, page = ref, nil, "", 1
end

local function change(ref, key, value)
  local ok, saved, err = pcall(world.set_prop, ref, key, value)
  status = ok and saved and "Updated " .. key or tostring(err or saved)
  return ok and saved
end

function M.load(key)
  M.reset()
  saveKey = key
  saved = obm.storage.read(key) or {}
  for _, row in ipairs(saved) do
    local ref = world.ref(row.path)
    if ref then change(ref, row.name, row.value) end
  end
end

local function save_change(row, value)
  for i = #saved, 1, -1 do
    if saved[i].path == row.path and saved[i].name == row.name then table.remove(saved, i) end
  end
  if value ~= nil then saved[#saved + 1] = { path = row.path, name = row.name, value = value } end
  if not obm.storage.write(saveKey, saved) then status = "Could not save overrides" end
end

local function history(from, to, forward)
  local row = from[#from]
  if not row then return end
  local current_node = world.object(row.ref)
  if not current_node or current_node.path ~= row.path then
    status = "Object changed"
    return
  end
  local value, stored = row.value, row.previous
  if forward then
    value, stored = row.next, row.next
  end
  if change(row.ref, row.name, value) then
    table.remove(from)
    to[#to + 1] = row
    if row.persist then save_change(row, stored) end
    select_node(row.ref)
  end
end

function M.tree(filter)
  local root = world.root()
  if not root then return end
  local node = world.object(current or root)
  if not node then
    select_node(root)
    return
  end
  ui.text_wrapped(node.path)
  if ui.button("Root") then
    select_node(root)
    return
  end
  ui.same_line()
  if ui.button("Parent") and node.parent ~= 0 then
    select_node(node.parent)
    return
  end
  ui.same_line()
  if ui.button("Undo (" .. #undo .. ")") then
    history(undo, redo, false)
    return
  end
  ui.same_line()
  if ui.button("Redo (" .. #redo .. ")") then
    history(redo, undo, true)
    return
  end
  persist = ui.checkbox("Remember edits for this scene", persist)
  if #saved > 0 and ui.collapsing_header("Persistent overrides") then
    for i, row in ipairs(saved) do
      if ui.small_button("Forget##" .. i) then
        save_change(row, nil)
        return
      end
      ui.same_line()
      ui.text_wrapped(row.path .. "  " .. row.name .. " = " .. debug.inspect(row.value))
    end
  end
  local components = world.components(node.ref)
  if components then ui.text_disabled(debug.inspect(components)) end
  local children = world.children(node.ref) or {}
  if page > 1 and ui.small_button("Previous") then page = page - 1 end
  if page * 40 < #children and ui.small_button("Next 40") then page = page + 1 end
  for i = (page - 1) * 40 + 1, math.min(page * 40, #children) do
    local obj = world.object(children[i])
    if obj and matches(obj.name, filter) and ui.small_button(obj.name .. "##" .. obj.ref) then
      select_node(obj.ref)
      return
    end
  end
  ui.separator()
  ui.text_wrapped(status)
  for _, field in ipairs(world.props(node.ref) or {}) do
    if matches(field.name, filter) then
      local label = field.name .. " = " .. debug.inspect(field.value)
      if field.writable then
        if ui.small_button(label .. "##" .. field.class) then
          property, edit = field.name, obm.json.encode(field.value) or ""
        end
        if property == field.name then
          edit = ui.input_text("Value (JSON)", edit, 512)
          if ui.button("Apply") then
            local ok, parsed = pcall(obm.json.decode, edit)
            if not ok or parsed == nil then
              status = "Invalid JSON value"
            elseif change(node.ref, field.name, parsed) then
              local row = {
                ref = node.ref,
                path = node.path,
                name = field.name,
                value = field.value,
                next = parsed,
                persist = persist,
              }
              if persist then
                for _, old in ipairs(saved) do
                  if old.path == row.path and old.name == field.name then row.previous = old.value end
                end
                save_change(row, parsed)
              end
              redo = {}
              undo[#undo + 1] = row
              if #undo > 64 then table.remove(undo, 1) end
            end
          end
        end
      else
        ui.text_disabled(label)
      end
    end
  end
end

local baseline
function M.runtime(filter)
  local enabled, changed = ui.checkbox("Watch Lua sources", debug.watch_files())
  if changed then debug.watch_files(enabled) end
  watch = ui.input_text("Watch expression", watch, 256)
  if ui.button("Add watch") and watch ~= "" then
    watches[#watches + 1], watch = watch, ""
  end
  for i = #watches, 1, -1 do
    local value, err = debug.evaluate(watches[i])
    if ui.small_button("Remove##watch" .. i) then
      table.remove(watches, i)
    else
      ui.same_line()
      ui.text_wrapped(watches[i] .. " = " .. (err or debug.inspect(value)))
    end
  end
  ui.text_disabled("Highest priority wins. The latest request breaks a tie.")
  conflicts = ui.checkbox("Conflicts only", conflicts)
  local rows = {}
  for _, layer in ipairs(obm.resources.list(conflicts)) do
    if matches(layer.key .. layer.owner, filter) then
      rows[#rows + 1] =
        { layer.key, layer.owner, layer.priority, layer.order, layer.active, layer.source or "", layer.value }
    end
  end
  if ui.collapsing_header("Resource growth") then
    ui.text_wrapped(
      "Capture a baseline, reproduce an action and close it. Check any resources still above baseline."
    )
    if ui.button("Capture baseline") then baseline = debug.retained() end
    if baseline then
      local _, growth = debug.retained(baseline)
      local changes = {}
      for _, item in ipairs(growth) do
        if matches(item.owner .. item.kind .. item.source, filter) then
          changes[#changes + 1] = { item.owner, item.kind, item.source, item.count, item.added }
        end
      end
      ui.table("growth", { "Mod", "Kind", "Source", "Live", "Added" }, changes)
    end
  end
  if ui.collapsing_header("Open cleanup scopes") then
    local scopes = {}
    for _, scope in ipairs(debug.scopes("*")) do
      if matches(scope.owner .. scope.label, filter) then
        scopes[#scopes + 1] = { scope.owner, scope.label, scope.id, scope.source }
      end
    end
    ui.table("scopes", { "Mod", "Scope", "ID", "Source" }, scopes)
  end
  ui.table("resources", { "Effect", "Owner", "Priority", "Order", "Active", "Source", "Arguments" }, rows)
  rows = {}
  for _, cb in ipairs(debug.listeners("*")) do
    if matches(cb.owner .. cb.event .. cb.source, filter) then
      rows[#rows + 1] = { cb.event, cb.owner, cb.priority, cb.source }
    end
  end
  ui.table("listeners", { "Event", "Owner", "Priority", "Source" }, rows)
  for _, task in ipairs(obm.task.list("*")) do
    if matches(task.owner .. task.wait, filter) then
      ui.text(task.owner .. " #" .. task.id .. " " .. (task.event or task.wait))
      ui.same_line()
      if ui.button((task.paused and "Resume" or "Pause") .. "##" .. task.id) then
        obm.task.pause(task.id, not task.paused, task.owner)
      end
      if task.stack then ui.text_wrapped(task.stack) end
    end
  end
end

function M.profiler(filter)
  sources = ui.checkbox("Separate callback source lines", sources)
  ui.text(string.format("Lua heap %.1f KiB", collectgarbage("count")))
  local samples, rows = debug.profiler(sources), {}
  table.sort(samples, function(a, b)
    return a.ms > b.ms
  end)
  for _, sample in ipairs(samples) do
    if matches(sample.owner .. sample.name, filter) then
      rows[#rows + 1] = {
        sample.owner,
        sample.name,
        sample.calls,
        string.format("%.3f", sample.ms),
        sample.allocated,
        sample.freed,
      }
    end
  end
  ui.table("timing", { "Mod", "Callback", "Calls", "Total ms", "Allocated", "Freed" }, rows)
end

return M
