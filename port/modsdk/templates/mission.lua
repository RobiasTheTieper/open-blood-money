obm.on("mission_ready", function()
    local goal = assert(obm.objectives.create({ id = "arrival", title = "Enter the courtyard" }))
    obm.trigger.sphere({
        id = "courtyard",
        position = obm.vec3(0, 0, 0),
        radius = 250,
        once = true,
        on_enter = function()
            goal:advance()
            obm.timeline():call(obm.log.info, "Arrived"):wait(2):call(obm.log.info, "Ready"):play()
        end,
    })
end)
