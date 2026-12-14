-- Actor routines belong to this mission. A setup function can return a
-- function(actor, dt, state) to run while the actor is awake.
local updates = {}
local activeMission

local function stopRoutine(actor)
  updates[actor] = nil
  obm.ai.clear_patrol(actor)
  obm.ai.stop(actor)
end

local function patrol(points, mode, run)
  local index, step, retry = 1, 1, 0
  local waiting, facing, elapsed
  local function nextIndex()
    local next = index + step
    if mode == "return" and (next > #points or next < 1) then return index - step end
    return (next - 1) % #points + 1
  end
  return function(actor, dt, state)
    local point = points[index]
    if waiting then
      elapsed = elapsed + dt
      if point.turns then
        local phase = math.min(1, elapsed / waiting)
        obm.world.set_yaw(actor, facing + 55 * math.sin(phase * math.pi * point.turns))
      end
      if elapsed < waiting then return end
      local next = nextIndex()
      if mode == "return" then step = next - index end
      index = next
      waiting, retry = nil, 0
      return
    end

    local x, _, z = obm.world.get_pos(actor)
    if not x then return end
    local dx, dz = point.x - x, point.z - z
    if dx * dx + dz * dz <= (point.radius or 45)^2 then
      if state.moving then obm.ai.stop(actor) end
      waiting, elapsed = point.wait or 0, 0
      if point.turns then
        local nextPoint = points[nextIndex()]
        facing = math.deg(math.atan(nextPoint.x - x, nextPoint.z - z))
        waiting = point.turns * 1.25
      end
      return
    end
    retry = retry - dt
    if not state.moving and retry <= 0 then
      obm.ai.go_to(actor, point.x, point.y, point.z, run)
      retry = 2
    end
  end
end

obm.on("frame", function(dt)
  if not activeMission or activeMission.ended or dt <= 0 or obm.scene.menu_open() then return end
  for actor, update in pairs(updates) do
    local state = obm.ai.state(actor)
    if not state or state.state == "dead" then
      updates[actor] = nil
    elseif state.state == "awake" then
      update(actor, dt, state)
    end
  end
end)

obm.on("scene_unload", function() activeMission, updates = nil, {} end)

local function startActors(mission)
  activeMission, updates = mission, {}
  local function setup(name, role, init)
    local actor = obm.mission.actor(name)
    if not actor then obm.warn("Missing actor " .. name) return end
    obm.world.set_actor_role(actor, role)
    obm.ai.clear_patrol(actor)
    obm.ai.stop(actor)
    if init then updates[actor] = init(actor, mission) end
  end
  setup("Director", "target", function(actor, mission)
    return patrol({
      { x = 600, y = 0, z = 400, wait = 4.0 },
      { x = 400, y = 0, z = 400 },
      { x = 400, y = 0, z = -300 },
    }, "return", false)
  end)
  setup("Watch", "guard", function(actor, mission)
    return patrol({
      { x = 500, y = 0, z = -400, wait = 4.0 },
      { x = -400, y = 0, z = -400 },
      { x = -400, y = 0, z = 400 },
      { x = 500, y = 0, z = 400 },
    }, "return", false)
  end)
  setup("Porter", "civilian", function(actor, mission)
    return patrol({
      { x = -400, y = 0, z = 500, wait = 4.0 },
      { x = -400, y = 0, z = -300 },
      { x = -500, y = 0, z = -300 },
    }, "return", false)
  end)
end

obm.mission.define {
  targets = { "Director" },
  exit = { objects = { "Exit" }, message = "WorldExit" },
  on = {
    complete = { subtitle = "Night Audit complete." },
    failed = { subtitle = "Night Audit failed." },
    start = { run = startActors, text = "Hotel Oriole, midnight. Find Leon Vale." },
    enter_room = {
      { room = "Laundry", text = "The service entrance leads to Vale's suite." },
      { room = "Lounge", text = "Vale visits the lounge on his rounds." },
    },
    all_targets_killed = {
      text = "Return to the lobby doors.",
      sound = { file = "sounds/openblood_alarm.wav", at = "AlarmSpeaker", range = 1800 },
    },
  },
}
