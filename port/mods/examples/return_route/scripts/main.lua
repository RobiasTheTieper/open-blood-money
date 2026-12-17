-- A self-contained practice route. The two zones use different radii so
-- crossing a single boundary cannot accidentally finish both stages.
local function start(scene)
  local player = obm.world.player()
  if not player then return end
  local origin = obm.vec3(player.x, player.y, player.z)
  local started = obm.time.now()
  local route
  local practice = assert(obm.mission.scenario({
    goals = {
      { id = "out", title = "Move 10 metres away" },
      { id = "back", title = "Return to the marker", depends = { "out" } },
    },
    zones = {
      {
        id = "away",
        position = origin,
        radius = 1000,
        on_exit = function()
          route:dispatch("depart")
        end,
      },
      {
        id = "home",
        position = origin,
        radius = 120,
        on_enter = function()
          route:dispatch("arrive")
        end,
      },
    },
  }))
  local outward, home = practice.goals.out, practice.goals.back
  local times = assert(obm.storage.open("practice", { default = {} }))
  local result
  route = assert(obm.mission.director({
    start = "leaving",
    encounters = {
      leaving = { transitions = { depart = "returning" } },
      returning = {
        enter = function()
          outward:advance()
        end,
        transitions = { arrive = "finished" },
      },
      finished = {
        enter = function()
          home:advance()
          local elapsed = obm.time.now() - started
          result = string.format("Route complete   %.2f s", elapsed)
          local ok, reason = times:update(function(records)
            records[scene] = math.min(records[scene] or elapsed, elapsed)
            return records
          end)
          if not ok then obm.log.warn(reason) end
          obm.cutscene.sequence({
            {
              at = 0,
              run = function()
                obm.log.info(result)
              end,
            },
            {
              at = 4,
              run = function()
                result = nil
              end,
            },
          })
        end,
      },
    },
  }))
  obm.on("hud_draw", function()
    if home.complete and not result then return end
    local text = result or (outward.complete and home.title or outward.title)
    local size = obm.hud.size()
    local x = size.w / 2 - 135
    obm.hud.batch({
      { "rect", x, 22, 270, 36, 0x101a22, 0.85 },
      { "text", x + 12, 30, 17, 0xe7fff5, 1, text },
    })
    if route.id == "returning" then
      local sx, sy, visible = obm.hud.world_to_screen(origin:unpack())
      if visible then obm.hud.circle(sx, sy, 12, 0xaaffdd, 1, false, 2) end
    end
  end, { scope = "scene" })
end

obm.on("mission_ready", start)
