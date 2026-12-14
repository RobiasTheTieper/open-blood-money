-- Actor routines belong to this mission. A setup function can return a
-- function(actor, dt, state) to run while the actor is awake.
local updates = {}
local activeMission, previewMarker
local signals, playing = {}, {}

local function release(actor)
  if playing[actor] then
    obm.ai.release(actor)
    playing[actor] = nil
  end
end

local function stopRoutine(actor)
  updates[actor] = nil
  release(actor)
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

    local x, y, z = obm.world.get_pos(actor)
    if not x then return end
    local dx, dz = point.x - x, point.z - z
    if math.abs(point.y-y) < 80 and dx * dx + dz * dz <= (point.radius or 45)^2 then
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

-- Count signals per listener so actors can rendezvous in either order.
local function routine(steps, repeatSteps)
  local index, remaining, retry, seen = 1, nil, 0, {}
  return function(actor, dt, state)
    local step = steps[index]
    if remaining then
      remaining = remaining - dt
      if remaining > 0 then return end
      release(actor)
      index, remaining, retry = index+1, nil, 0
      if index > #steps then
        if not repeatSteps then updates[actor] = nil return end
        index = 1
      end
      return
    end
    if step.kind == "visit" then
      local x, y, z = obm.world.get_pos(actor)
      if not x then return end
      if math.abs(y-step.y) > 65 or (x-step.x)^2+(z-step.z)^2 > step.radius^2 then
        retry = retry-dt
        if not state.moving and retry <= 0 then
          obm.ai.go_to(actor, step.x, step.y, step.z, step.run)
          retry = 1.5
        end
        return
      end
      obm.ai.stop(actor)
      obm.world.set_yaw(actor, step.yaw)
    elseif step.kind == "signal" then
      signals[step.key] = (signals[step.key] or 0)+1
    elseif step.kind == "await" then
      local count = seen[step.key] or 0
      if (signals[step.key] or 0) <= count then return end
      seen[step.key] = count+1
    elseif step.kind == "say" then
      local target = obm.mission.actor(step.partner)
      if target then
        local x, _, z = obm.world.get_pos(actor)
        local tx, _, tz = obm.world.get_pos(target)
        if tx and x then obm.world.set_yaw(actor, math.deg(math.atan(tx-x, tz-z))) end
        obm.dialogue.say(step.speaker, step.line, "", step.seconds)
      end
    end
    if step.animation then
      local ok, err = obm.ai.play_anim(actor, step.animation, {lock=true, loop=true})
      if ok then playing[actor] = true else obm.warn(tostring(err)) end
    end
    remaining = step.seconds or 0
  end
end

obm.on("frame", function(dt)
  if not activeMission or activeMission.ended or dt <= 0 or obm.scene.menu_open() then return end
  local preview = previewMarker and obm.world.get_pos(previewMarker)
  for actor, update in pairs(updates) do
    local state = obm.ai.state(actor)
    if not state or state.state == "dead" then
      updates[actor] = nil
    elseif state.state == "awake" and state.routine_ready ~= false and actor ~= preview then
      update(actor, dt, state)
    end
  end
end)

obm.on("scene_unload", function() activeMission, updates, signals, playing = nil, {}, {}, {} end)
