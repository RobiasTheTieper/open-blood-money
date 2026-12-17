-- Authoring data is plain JSON. Bind callbacks only for the preview.
local Builder = {}
function Builder.compile(nodes)
  assert(#nodes > 0, "Add an encounter")
  local def = { start = "stage1", encounters = {} }
  for i, node in ipairs(nodes) do
    assert(#node.goals > 0, "Add an objective to " .. node.name)
    local scenario = { goals = {}, zones = {} }
    local row = { scenario = scenario, transitions = {} }
    def.encounters["stage" .. i] = row
    for j, goal in ipairs(node.goals) do
      local id = "workbench." .. j
      assert(goal.title ~= "" and goal.radius > 0, "Missing title or radius")
      assert(goal.destination == 0 or nodes[goal.destination], "Missing branch destination")
      scenario.goals[j] = { id = id, title = goal.title }
      if goal.destination ~= 0 then row.transitions[id] = "stage" .. goal.destination end
      scenario.zones[j] = {
        id = id,
        position = { x = goal.position.x, y = goal.position.y, z = goal.position.z },
        radius = goal.radius,
        once = true,
        on_enter = function()
          local objective = obm.objectives.get(id)
          if objective then objective:advance() end
        end,
      }
    end
    row.enter = function(_, scope, director)
      for _, objective in ipairs(scenario.goals) do
        local id = objective.id
        local goal = scope.scenario.goals[id]
        if row.transitions[id] then
          goal.on_complete = function()
            if director.active == scope then
              local ok, err = director:dispatch(id)
              if not ok then obm.warn(err) end
            end
          end
        end
      end
    end
  end
  return def
end
return Builder
