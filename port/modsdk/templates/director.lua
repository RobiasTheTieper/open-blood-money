-- Replace the relative destination with one from Workbench.
obm.on("mission_ready", function()
    local player = obm.world.player()
    if not player then return end
    local director
    local destination = obm.vec3(player.x + 200, player.y, player.z)
    director = assert(obm.mission.director({
        start = "arrival",
        encounters = {
            arrival = {
                transitions = { arrived = "finish" },
                scenario = {
                    goals = { { id = "visit", title = "Reach the marker" } },
                    zones = {
                        {
                            id = "marker",
                            position = destination,
                            radius = 75,
                            once = true,
                            on_enter = function()
                                assert(obm.objectives.get("visit")):advance()
                                assert(director:dispatch("arrived"))
                            end,
                        },
                    },
                },
                enter = function()
                    obm.on("hud_draw", function()
                        local x, y = obm.hud.world_to_screen(destination.x, destination.y, destination.z)
                        if x then obm.hud.circle(x, y, 10, 0x55ffbb, 1) end
                    end, { scope = "scene" })
                end,
            },
            finish = {
                enter = function(data)
                    data.arrived = true
                    obm.log.info("Destination reached")
                end,
            },
        },
    }))
end)
