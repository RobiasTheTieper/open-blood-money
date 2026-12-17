-- The host saves the widget state whenever this callback returns true.
obm.on("mission_ready", function()
    obm.ui.panel("settings", {
        title = "Scene information",
        width = 300,
        height = 140,
        initial = { positions = true },
    }, function(state)
        obm.ui.text(obm.scene.name() or "Waiting for a scene")
        local enabled = obm.ui.checkbox("Show coordinates", state.positions)
        local player = obm.world.player()
        if enabled and player then obm.ui.text(("%.1f  %.1f  %.1f"):format(player.x, player.y, player.z)) end
        local changed = enabled ~= state.positions
        state.positions = enabled
        return changed
    end)
    obm.ui.set_visible(true)
end)
