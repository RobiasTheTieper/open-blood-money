-- Actor routines belong to this mission. A setup function can return a
-- function(actor, dt, state) to run while the actor is awake.
local updates = {}
local activeMission, previewMarker
local signals, playing = {}, {}
local gatherings, routineClock = {}, 0
-- For saves: the routines people start with, and how to read and set the place
-- in one made by patrol or routine below.
local startup, places, keptActors = {}, setmetatable({}, {__mode="k"}), nil

local function release(actor)
  if playing[actor] then
    obm.ai.release(actor)
    playing[actor] = nil
  end
end

local function stopRoutine(actor)
  updates[actor] = nil
  if obm.interactions then obm.interactions.cancel(actor) end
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
  local function update(actor, dt, state)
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
  places[update] = {
    kind="patrol", args={points=points, mode=mode, run=run},
    save=function() return {index=index, step=step} end,
    load=function(at) if points[at.index] then index, step = at.index, at.step end end,
  }
  return update
end

-- Count signals per listener so actors can rendezvous in either order.
local function routine(steps, repeatSteps, interrupt)
  local use
  local index, remaining, retry, seen = 1, nil, 0, {}
  local elapsed, group = 0, nil
  local function animate(actor, step)
    if not step.animation then return end
    local ok, err = obm.ai.play_anim(actor, step.animation, {lock=true, loop=true})
    if ok then playing[actor] = true else obm.warn(tostring(err)) end
  end
  local resuming
  local function update(actor, dt, state)
    if interrupt and interrupt~="continue" and (state.scared or state.searching or (state.awareness or 0)>=30) then
      if use then obm.interactions.cancel(actor) use = nil end
      release(actor)
      if interrupt~="pause" then
        if group then group.present[actor]=nil end
        if interrupt=="stop" then updates[actor]=nil return end
        index,remaining,retry,elapsed,group = 1,nil,0,0,nil
      end
      return
    end
    local step = steps[index]
    if remaining then
      if resuming then animate(actor, step) end
      resuming = nil
      remaining = remaining - dt
      if remaining > 0 then return end
      release(actor)
      index, remaining, retry = index+1, nil, 0
      elapsed, group = 0, nil
      if index > #steps then
        if not repeatSteps then updates[actor] = nil return end
        index = 1
      end
      return
    end
    elapsed = elapsed + dt
    if step.kind == "use_object" then
      if not use then
        local err
        use, err = obm.interactions.use(actor, step.object, {
          duration=step.seconds, timeout=step.timeout, run=step.run, interrupt=interrupt~="continue"
        })
        if not use then
          obm.warn(step.object .. ": " .. err)
          remaining = 0
        end
      elseif use.done then
        if use.reason and use.reason ~= "interrupted" then obm.warn(step.object .. ": " .. use.reason) end
        if use.reason ~= "interrupted" then remaining = 0 end
        use = nil
      end
      return
    elseif step.kind == "at_time" then
      if routineClock < step.seconds then return end
      remaining = 0
      return
    elseif step.kind == "meet" then
      if not group then
        group = gatherings[step.key] or {present={}}
        gatherings[step.key] = group
        group.present[actor] = true
      end
      if not group.done then
        local count = 0
        for ref in pairs(group.present) do
          local ai = obm.ai.state(ref)
          if ai and ai.state=="awake" and not ai.moving and not ai.scared and updates[ref] then count=count+1 end
        end
        if count < step.participants and elapsed < step.timeout then return end
        if count < step.participants then obm.warn("Meeting timed out: "..step.key) end
        group.done, gatherings[step.key] = true, nil
      end
    elseif step.kind == "visit" then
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
      local ai = target and obm.ai.state(target)
      local x,y,z = obm.world.get_pos(actor)
      if ai and ai.state=="awake" and not ai.moving and not ai.scared and not state.moving and not state.scared then
        local tx,ty,tz = obm.world.get_pos(target)
        if tx and x and math.abs(ty-y)<150 and (tx-x)^2+(tz-z)^2 <= (step.distance or 400)^2 then
          local yaw = math.deg(math.atan(tx-x, tz-z))
          obm.world.set_yaw(actor, yaw)
          obm.world.set_yaw(target, yaw+180)
          obm.ai.play_anim(actor,"/Talk_Listen/Talk_01",{upper_body=true})
          obm.ai.play_anim(target,"/Talk_Listen/Listen_01",{upper_body=true})
          local p = obm.player.get()
          if p and (p.x-x)^2+(p.y-y)^2+(p.z-z)^2 < 850^2 then
            obm.dialogue.say(step.speaker, step.line, "", step.seconds)
          end
          remaining = step.seconds
          return
        end
      end
      if elapsed >= (step.timeout or 45) then remaining=0 end
      return
    end
    animate(actor, step)
    remaining = step.seconds or 0
  end
  places[update] = {
    kind="routine", args={steps=steps, loop=repeatSteps, interrupt=interrupt},
    save=function() return {index=index, remaining=remaining, seen=seen} end,
    load=function(at)
      if not steps[at.index] then return end
      index, remaining, seen = at.index, at.remaining, at.seen
      resuming = remaining ~= nil and steps[index].kind ~= "say"
    end,
  }
  return update
end

-- A save keeps where everyone is in their routine, and the routines given out
-- since the start.
obm.save.keep("editor.actors", function()
  if not activeMission then return end
  local people = {}
  for _, person in ipairs(obm.world.actors()) do
    local update, first = updates[person.ref], startup[person.ref]
    local place = places[update]
    if not update then
      if first then people[#people+1] = {name=person.name, done=true} end
    elseif place then
      local row = {name=person.name, at=place.save()}
      if update ~= first then row.kind, row.args = place.kind, place.args end
      people[#people+1] = row
    end
  end
  return {signals=signals, clock=routineClock, people=people}
end, function(kept) keptActors = kept end)

local function resumeActors()
  local kept = keptActors
  keptActors = nil
  if not kept then return end
  signals, routineClock = kept.signals, kept.clock
  for _, row in ipairs(kept.people) do
    local actor, args = obm.mission.actor(row.name), row.args
    if actor then
      if row.done then updates[actor] = nil
      elseif row.kind == "patrol" then updates[actor] = patrol(args.points, args.mode, args.run)
      elseif row.kind == "routine" then updates[actor] = routine(args.steps, args.loop, args.interrupt) end
      local place = places[updates[actor]]
      if place and row.at then place.load(row.at) end
    end
  end
end

obm.on("frame", function(dt)
  if not activeMission or activeMission.ended or dt <= 0 or obm.scene.menu_open() then return end
  routineClock = routineClock + dt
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

obm.on("scene_unload", function()
  activeMission, updates, signals, playing = nil, {}, {}, {}
  gatherings, routineClock, startup = {}, 0, {}
end)
