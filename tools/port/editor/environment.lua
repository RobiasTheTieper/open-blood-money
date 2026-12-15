local sbRoom
local function sbEnvironment(atmo, player, force)
    local room = false
    if player then
        for _, v in ipairs(atmo.volumes or {}) do
            local a,b = v.lo,v.hi
            if player.x>=a[1] and player.x<=b[1] and player.y>=a[2] and player.y<=b[2]
                and player.z>=a[3] and player.z<=b[3] then room=v break end
        end
    end
    if not force and room==sbRoom then return end
    sbRoom = room
    local skies = {night={.38,.49,.73}, sunset={1,.72,.51}, overcast={.76,.81,.88}}
    local sky = atmo.ambientTint or skies[atmo.timeOfDay]
    if sky or atmo.volumes or atmo.preview then
        local c = room and room.tint or {1,1,1}
        sky = sky or {1,1,1}
        obm.lights.set_global(sky[1]*c[1],sky[2]*c[2],sky[3]*c[3])
    end
    if obm.atmosphere and obm.atmosphere.fog and (atmo.fog or atmo.volumes or atmo.preview) then
        local fog = atmo.fog
        if room then fog = room.fog end
        if fog then obm.atmosphere.fog(fog.distance*.1, fog.distance, fog.color)
        else obm.atmosphere.fog() end
    end
    if (atmo.weather and atmo.weather~="none") or atmo.preview then
        obm.fx.set_weather(room and room.sheltered and "none" or atmo.weather or "none", atmo.weatherIntensity or .6)
    end
    if atmo.volumes or atmo.haze or atmo.preview then
        local haze = room and room.haze or atmo.haze or 0
        obm.atmosphere.set{brightness=haze*.12, contrast=1-haze*.55, saturation=1-haze*.35}
    end
end
