-- Open Blood Money Editor Stealth Sandbox Runtime (Disguises, CCTV, Containers, Climbables, Devices, Zones, Rules, Atmosphere)
local sbElapsed = 0
local sbActive = false
local sbUsedDisguises = {}
local sbDisabledDevices = {}
local sbCamState = {}
local sbContainerBodies = {}
local sbStowedBodies = {}
local sbStoring = false
local sbHidingIn = nil
local sbHidingPrev = nil
local sbRecordedEvidence = false
local sbActorsApplied = false
local sbRuleFailed = false
local sbActionId = nil
local sbActionKey = nil
local sbTrespassWarned = 0
local sbKept = nil
local sbKeepers = {}

local function sbClearAction()
    if sbActionId then
        obm.actions.unregister(sbActionId)
        sbActionId, sbActionKey = nil, nil
    end
end

local function sbApplyAtmosphere()
    local atmo = editorSandbox.atmosphere or {}
    sbEnvironment(atmo,nil,true)
    if atmo.shaderPreset and atmo.shaderPreset ~= "none" and obm.shader and obm.shader.set_preset then
        obm.shader.set_preset(atmo.shaderPreset)
    end
    if atmo.difficulty and obm.difficulty and obm.difficulty.set then
        obm.difficulty.set(atmo.difficulty)
    end
end

local function sbApplyActors(resumed)
    if sbActorsApplied then return end
    local list = editorSandbox.actorOverrides or {}
    if #list == 0 then sbActorsApplied = true return end
    local pending = 0
    for _, spec in ipairs(list) do
        local ref = obm.mission.actor(spec.name)
        if ref and ref ~= 0 then
            if spec.role and obm.world.set_actor_role then obm.world.set_actor_role(ref, spec.role) end
            if spec.enforcer ~= nil and obm.ai and obm.ai.set_enforcer then obm.ai.set_enforcer(ref, spec.enforcer) end
            -- A loaded save has the weapon and health they had.
            if not resumed and spec.weapon and spec.weapon ~= "" and obm.world.set_actor_weapon then obm.world.set_actor_weapon(ref, spec.weapon) end
            if not resumed and spec.health and obm.world.set_actor_hp then obm.world.set_actor_hp(ref, spec.health) end
        else
            pending = pending + 1
        end
    end
    if pending == 0 then sbActorsApplied = true end
end

local function sbReset()
    sbClearAction()
    sbElapsed = 0
    sbActive = true
    sbUsedDisguises = {}
    sbDisabledDevices = {}
    sbCamState = {}
    sbContainerBodies = {}
    sbStowedBodies = {}
    sbStoring = false
    sbHidingIn = nil
    sbHidingPrev = nil
    sbRecordedEvidence = false
    sbActorsApplied = false
    for _, ov in ipairs(editorSandbox.actorOverrides or {}) do ov.nextMove = nil end
    sbRuleFailed = false
    sbTrespassWarned = 0
    for _, cam in ipairs(editorSandbox.cameras or {}) do
        sbCamState[cam.id] = {phase = 0, seen = 0, tripped = false, disabled = false}
    end
    for _, c in ipairs(editorSandbox.containers or {}) do
        sbContainerBodies[c.id] = 0
    end
    sbApplyAtmosphere()
end

local function sbHasItem(template)
    if not template or template == "" then return true end
    for _, item in ipairs(obm.player.inventory()) do
        if item.template == template then return true end
    end
    return false
end

-- Where 47 stands to heave a body into each kind of container. A closet has no such move.
local sbThrowReach = {Crate = 95, Dumpster = 105, Freezer = 95}

-- 47 puts the body he drags into a container. Nobody finds it there.
local function sbStoreBody(c, player)
    local reach = sbThrowReach[c.style]
    if reach then
        local dx, dz = player.x - c.x, player.z - c.z
        local far = math.sqrt(dx * dx + dz * dz)
        if far > 1 then
            obm.world.set_pos(player.ref, c.x + dx / far * reach, player.y, c.z + dz / far * reach)
            obm.world.set_yaw(player.ref, math.deg(math.atan(-dx, -dz)))
        end
    end
    local body = obm.player.throw_body()
    if not body then return end
    sbStoring = true
    sbContainerBodies[c.id] = (sbContainerBodies[c.id] or 0) + 1
    local function stored()
        sbStoring = false
        obm.world.stow_body(body)
        sbStowedBodies[#sbStowedBodies + 1] = body
        obm.mission.say("Body hidden in " .. c.name, "info")
        obm.log("editor_event hide_body " .. c.id .. " " .. math.floor(sbElapsed * 1000))
    end
    if reach then
        obm.task.run(function()
            obm.task.wait(0.3)        -- the move starts in the next frame
            obm.task.wait_until(function() return not (obm.player.state() or {}).busy end, 8)
            stored()
        end)
    else
        stored()
    end
end

local function sbFindDoorRef(nameOrPath)
    if not nameOrPath or nameOrPath == "" then return nil end
    if obm.world.doors then
        for _, d in ipairs(obm.world.doors()) do
            if d.name == nameOrPath then return d.ref end
        end
    end
    return obm.world.ref and obm.world.ref(nameOrPath) or nil
end

local function sbUpdateCameras(dt, player)
    local cams = editorSandbox.cameras or {}
    if #cams == 0 then return end
    for _, cam in ipairs(cams) do
        local st = sbCamState[cam.id]
        if st and not st.disabled then
            if cam.recorderId and cam.recorderId ~= "" and sbDisabledDevices[cam.recorderId] then
                st.disabled = true
            else
                st.phase = st.phase + dt * (cam.sweepSpeed or 18) * 0.05
                local sweep = (cam.sweepAngle or 35) * math.sin(st.phase)
                local yawRad = math.rad((cam.yaw or 0) + sweep)
                local pitchRad = math.rad(cam.pitch or 25)
                local cosP = math.cos(pitchRad)
                local fx = math.cos(yawRad) * cosP
                local fy = -math.sin(pitchRad)
                local fz = math.sin(yawRad) * cosP
                local range = cam.range or 900
                if obm.draw3d and obm.draw3d.cone then
                    local col = st.seen > 0 and 0xff3b30 or 0x22c55e
                    obm.draw3d.cone(cam.x, cam.y, cam.z, fx, fy, fz, range * 0.65, math.rad((cam.fov or 55) * 0.5), col, 0.14, false)
                end
                local spotted = false
                if not sbHidingIn then
                    local dx = player.x - cam.x
                    local dy = (player.y + 135) - cam.y
                    local dz = player.z - cam.z
                    local dist = math.sqrt(dx * dx + dy * dy + dz * dz)
                    if dist > 15 and dist <= range then
                        local dot = (dx * fx + dy * fy + dz * fz) / dist
                        local cosHalf = math.cos(math.rad((cam.fov or 55) * 0.5))
                        if dot >= cosHalf then
                            local hit = obm.world.raycast and obm.world.raycast(cam.x, cam.y, cam.z, player.x, player.y + 135, player.z)
                            if not hit or not hit.hit or hit.dist >= dist - 45 or hit.is_actor then
                                spotted = true
                            end
                        end
                    end
                end
                if spotted then
                    st.seen = st.seen + dt
                    if st.seen >= (cam.alertDelay or 1.5) and not st.tripped then
                        st.tripped = true
                        sbRecordedEvidence = true
                        obm.log("editor_event cctv_spotted " .. cam.id .. " " .. math.floor(sbElapsed * 1000))
                        if cam.alertAction == "fail" then
                            obm.mission.say("Caught by " .. cam.name .. "!", "warning")
                            obm.mission.fail("Caught on surveillance camera")
                            sbActive = false
                            return
                        elseif cam.alertAction == "alarm" then
                            obm.mission.say(cam.name .. " spotted you! Security alerted.", "warning")
                            if obm.world.trigger_alarm then obm.world.trigger_alarm(true) end
                            if obm.world.distract then obm.world.distract(player.x, player.y, player.z, 1200) end
                        else
                            obm.mission.say("Recorded by " .. cam.name .. " — erase tape at VCR.", "warning")
                        end
                    end
                else
                    st.seen = math.max(0, st.seen - dt * 0.8)
                end
            end
        end
    end
end

local function sbUpdateZones(dt, player)
    local zones = editorSandbox.roomZones or {}
    if #zones == 0 then return end
    local native = editorSandbox.nativeInteractions and obm.world.set_trespassing
    local curZone = nil
    for _, z in ipairs(zones) do
        if player.x >= z.x0 and player.x <= z.x1 and player.z >= z.z0 and player.z <= z.z1 and player.y >= z.y0 and player.y <= z.y1 then
            curZone = z
            break
        end
    end
    if not curZone or sbHidingIn then
        if native then native(false) end
        return
    end
    local outfit = obm.player.outfit()
    local oname = outfit and outfit.name or "HitmanTemplate"
    local allowed = false
    for _, prefix in ipairs(curZone.allowed or {}) do
        if prefix ~= "" and (oname == prefix or (not curZone.exact and oname:sub(1, #prefix) == prefix)) then
            allowed = true
            break
        end
    end
    if native then native(not allowed) end
    if not allowed then
        if sbElapsed - sbTrespassWarned > 4.0 then
            sbTrespassWarned = sbElapsed
            obm.mission.say("Trespassing: " .. curZone.name .. " (" .. curZone.zone .. " zone)", "warning")
        end
        if native then return end
        for _, actor in ipairs(obm.world.actors()) do
            if actor.alive and (actor.role == "guard" or actor.role == "police") then
                local dx, dy, dz = actor.x - player.x, actor.y - player.y, actor.z - player.z
                if dx * dx + dy * dy + dz * dz < 850 * 850 then
                    local cur = obm.ai.get_suspicion and obm.ai.get_suspicion(actor.ref) or 0
                    if obm.ai.set_suspicion then obm.ai.set_suspicion(actor.ref, math.min(100, cur + dt * 45)) end
                end
            end
        end
    end
end

local function sbCheckRules()
    local rules = editorSandbox.rules or {}
    if sbRuleFailed then return end
    local broken = nil
    if rules.timeLimit and rules.timeLimit > 0 and sbElapsed > rules.timeLimit then
        broken = "Time limit expired"
    elseif obm.rating and obm.rating.live then
        local r = obm.rating.live()
        if r then
            if rules.suitOnly and r.disguises_used and r.disguises_used > 0 then
                broken = "Suit Only rule violated"
            elseif rules.noWitnesses and r.witnesses and r.witnesses > 0 then
                broken = "No Witnesses rule violated"
            elseif rules.noBodiesFound and r.bodies_found and r.bodies_found > 0 then
                broken = "No Bodies Found rule violated"
            elseif rules.noAlarms and r.alarms and r.alarms > 0 then
                broken = "No Alarms rule violated"
            end
        end
    end
    if broken then
        sbRuleFailed = true
        obm.mission.say(broken, "warning")
        if rules.failOnRuleBreak then
            sbActive = false
            obm.mission.fail(broken)
        end
    end
end

local function sbOfferNearest(player)
    local best, bestD2 = nil, 200 * 200

    local function consider(key, label, x, y, z, fn, radius, priority)
        local dx, dy, dz = player.x - x, player.y - y, player.z - z
        local d2 = dx * dx + dy * dy + dz * dz
        local lim = (radius or 165) * (radius or 165)
        priority = priority or 0
        if d2 <= lim and (not best or priority > best.priority or (priority == best.priority and d2 < bestD2)) then
            best = {key = key, priority = priority, label = label, x = x, y = y, z = z, fn = fn, radius = radius or 165}
            bestD2 = d2
        end
    end

    if (obm.player.state() or {}).hiding then
        -- The game offers the way out of its closet.
    elseif sbHidingIn then
        local c = sbHidingIn
        if math.abs(player.y-c.y)>15 or (player.x-c.x)^2+(player.z-c.z)^2 > 25^2 then
            obm.world.set_pos(player.ref, c.x, c.y+8, c.z)
        end
        consider("unhide." .. sbHidingIn.id, "Exit " .. sbHidingIn.name, player.x, player.y, player.z, function()
            if not used(sbHidingIn, player, "exit") then return end
            if sbHidingPrev then
                obm.world.set_pos(player.ref, sbHidingPrev.x, sbHidingPrev.y, sbHidingPrev.z)
            end
            sbHidingIn, sbHidingPrev = nil, nil
            obm.mission.say("Left hiding spot.", "info")
        end, 400)
    else
        offerInteractions(player, consider, sbElevatorFloor)
        -- 1. Disguise cloth bundles
        for _, d in ipairs(editorSandbox.disguises or {}) do
            if not editorSandbox.nativeInteractions and not (d.oneShot and sbUsedDisguises[d.id]) then
                if obm.draw3d and obm.draw3d.box then
                    obm.draw3d.box(d.x, d.y + 18, d.z, 26, 12, 20, 0x38bdf8, 0.35, false)
                end
                consider("disguise." .. d.id, d.prompt or ("Wear " .. d.outfitLabel), d.x, d.y, d.z, function()
                    if obm.player.set_disguise(d.outfit) then
                        sbUsedDisguises[d.id] = true
                        obm.mission.say("Disguised as " .. d.outfitLabel, "info")
                        obm.log("editor_event disguise " .. d.id .. " " .. math.floor(sbElapsed * 1000))
                    else
                        obm.mission.say("Disguise unavailable in this mission.", "warning")
                    end
                end, 165)
            end
        end

        -- 2. Body Containers & Hiding Spots
        local dragging = (obm.player.state() or {}).dragging
        for _, c in ipairs(editorSandbox.containers or {}) do
            local stored = sbContainerBodies[c.id] or 0
            -- Standalone worlds already contain the exported container mesh.
            if not editorSandbox.nativeInteractions and obm.draw3d and obm.draw3d.box then
                obm.draw3d.box(c.x, c.y + 55, c.z, 65, 55, 42, 0x14b8a6, 0.25, false)
            end
            if sbStoring then
                -- He is at it.
            elseif dragging and stored < (c.capacity or 2) then
                consider("hidebody." .. c.id, "Dump body in " .. c.name .. " (" .. stored .. "/" .. (c.capacity or 2) .. ")", c.x, c.y, c.z, function()
                    if not used(c, player, "store") then return end
                    sbStoreBody(c, player)
                end, 190)
            elseif c.allowPlayerHide and not dragging then
                consider("hide47." .. c.id, "Hide in " .. c.name, c.x, c.y, c.z, function()
                    if not used(c, player, "hide") then return end
                    -- The game's own closet, which also shows him the way out.
                    local door = c.door and obm.world.ref("Panel_" .. c.door .. "_1")
                    if door and door ~= 0 and obm.player.hide_in(door, c.x, c.y + 158, c.z, 180 - (c.yaw or 0)) then return end
                    sbHidingPrev = {x = player.x, y = player.y, z = player.z}
                    sbHidingIn = c
                    obm.world.set_pos(player.ref, c.x, c.y + 8, c.z)
                    obm.mission.say("Hiding inside " .. c.name, "info")
                end, 165)
            end
        end

        -- 3. Climbables (Ladders, Drainpipes, Balconies, Windows)
        for _, cl in ipairs(editorSandbox.climbables or {}) do
            local topY = cl.y + (cl.height or 340)
            local yawRad = math.rad(cl.yaw or 0)
            local offX, offZ = math.cos(yawRad) * 65, math.sin(yawRad) * 65
            if obm.draw3d and obm.draw3d.line then
                obm.draw3d.line(cl.x, cl.y, cl.z, cl.x, topY, cl.z, 0xf59e0b, 0.7, false)
            end
            consider("climbup." .. cl.id, "Climb up " .. cl.name, cl.x, cl.y, cl.z, function()
                obm.world.set_pos(player.ref, cl.x + offX, topY + 6, cl.z + offZ)
                obm.log("editor_event climb_up " .. cl.id .. " " .. math.floor(sbElapsed * 1000))
            end, 160)
            if cl.bidirectional then
                consider("climbdown." .. cl.id, "Climb down " .. cl.name, cl.x, topY, cl.z, function()
                    obm.world.set_pos(player.ref, cl.x - offX, cl.y + 6, cl.z - offZ)
                    obm.log("editor_event climb_down " .. cl.id .. " " .. math.floor(sbElapsed * 1000))
                end, 165)
            end
        end

        -- 4. Interactive Devices (FuseBox, VCR, KeycardReader, SabotageRig, AlarmPanel)
        for _, dev in ipairs(editorSandbox.devices or {}) do
            if not sbDisabledDevices[dev.id] then
                if obm.draw3d and obm.draw3d.box then
                    obm.draw3d.box(dev.x, dev.y + 110, dev.z, 22, 32, 16, 0xef4444, 0.35, false)
                end
                local label = "Use " .. dev.name
                if dev.deviceType == "FuseBox" then label = "Sabotage " .. dev.name .. " (Cut Power)"
                elseif dev.deviceType == "VCR" then label = "Erase CCTV Tape (" .. dev.name .. ")"
                elseif dev.deviceType == "KeycardReader" then label = "Swipe Keycard (" .. dev.name .. ")"
                elseif dev.deviceType == "SabotageRig" then label = "Sabotage " .. dev.name .. " (Rig Accident)"
                elseif dev.deviceType == "AlarmPanel" then label = "Disable " .. dev.name
                end
                consider("dev." .. dev.id, label, dev.x, dev.y, dev.z, function()
                    if dev.requiredItem and dev.requiredItem ~= "" and not sbHasItem(dev.requiredItem) then
                        obm.mission.say("Requires " .. (dev.requiredLabel ~= "" and dev.requiredLabel or dev.requiredItem), "warning")
                        return
                    end
                    sbDisabledDevices[dev.id] = true
                    obm.log("editor_event device " .. dev.id .. " " .. dev.deviceType .. " " .. math.floor(sbElapsed * 1000))
                    if dev.deviceType == "FuseBox" then
                        if obm.lights and obm.lights.set_blackout then obm.lights.set_blackout(true) end
                        if obm.world.distract then obm.world.distract(dev.x, dev.y, dev.z, dev.radius or 700) end
                        obm.mission.say(dev.name .. " sabotaged — power cut and linked cameras offline.", "info")
                    elseif dev.deviceType == "VCR" then
                        sbRecordedEvidence = false
                        if obm.world.cameras and obm.world.set_camera_disabled then
                            for _, c in ipairs(obm.world.cameras()) do obm.world.set_camera_disabled(c.ref, true) end
                        end
                        obm.mission.say("CCTV tape erased — security cameras disabled.", "info")
                    elseif dev.deviceType == "KeycardReader" then
                        local dref = sbFindDoorRef(dev.targetDoor)
                        if dref and obm.world.set_door then
                            obm.world.set_door(dref, "unlock")
                            obm.world.set_door(dref, "open")
                        end
                        obm.mission.say("Access granted — door unlocked.", "info")
                    elseif dev.deviceType == "SabotageRig" then
                        if obm.world.explode then
                            obm.world.explode(dev.x, dev.y + 40, dev.z, dev.radius or 320, dev.lethal and 500 or 0, 260)
                        end
                        obm.mission.say(dev.name .. " triggered!", "info")
                    elseif dev.deviceType == "AlarmPanel" then
                        if obm.world.trigger_alarm then obm.world.trigger_alarm(false) end
                        obm.mission.say("Security alarm disabled.", "info")
                    end
                    -- Trigger any Accident wired to this Device
                    for _, acc in ipairs(editorSandbox.accidents or {}) do
                        if acc.triggerDeviceId == dev.id and not sbTriggeredAccidents[acc.id] then
                            sbTriggerAccident(acc)
                        end
                    end
                end, 175)
            end
        end
    end

    -- Accidents (FallingRig, PoisonSpot, PushLedge, GasLeak, ElectricPuddle)
    for _, acc in ipairs(editorSandbox.accidents or {}) do
        if not sbTriggeredAccidents[acc.id] then
            local atype = acc.accidentType
            if atype == "FallingRig" and (not acc.triggerDeviceId or acc.triggerDeviceId == "") then
                consider("acc." .. acc.id, "Release " .. acc.name .. " (Drop Rig)", acc.x, acc.y, acc.z, function()
                    sbTriggerAccident(acc)
                end, 190)
            elseif atype == "PoisonSpot" and not sbArmedAccidents[acc.id] then
                consider("acc." .. acc.id, "Poison " .. acc.name, acc.x, acc.y, acc.z, function()
                    if acc.requiredItem and acc.requiredItem ~= "" and not sbHasItem(acc.requiredItem) then
                        obm.mission.say("Requires " .. (acc.requiredLabel ~= "" and acc.requiredLabel or acc.requiredItem), "warning")
                        return
                    end
                    sbArmedAccidents[acc.id] = true
                    obm.mission.say(acc.name .. " poisoned.", "info")
                end, 165)
            elseif atype == "PushLedge" then
                local victim = sbFindNpcNear(acc.x, acc.y, acc.z, acc.radius or 180)
                if victim then
                    consider("acc." .. acc.id, "Push " .. (victim.name or "NPC") .. " over " .. acc.name, acc.x, acc.y, acc.z, function()
                        sbAccidentEliminate(victim, acc.name .. " — Accident Kill")
                        sbTriggeredAccidents[acc.id] = true
                    end, 190)
                end
            elseif (atype == "GasLeak" or atype == "ElectricPuddle") and not sbArmedAccidents[acc.id] then
                local lbl = atype == "GasLeak" and ("Sabotage " .. acc.name .. " (Gas Leak)") or ("Expose Wiring (" .. acc.name .. ")")
                consider("acc." .. acc.id, lbl, acc.x, acc.y, acc.z, function()
                    sbArmedAccidents[acc.id] = true
                    obm.mission.say(acc.name .. " rigged as an accident trap.", "info")
                end, 175)
            end
        end
    end

    -- Elevators (floor cycling + roof hatch climb)
    for _, el in ipairs(editorSandbox.elevators or {}) do
        local floors = el.floors or {}
        if #floors >= 2 and not journeys[el.id] and not sbHidingIn then
            local curIdx = sbElevatorFloor[el.id] or 1
            local curY = floors[curIdx] or el.y
            local nextIdx = (curIdx % #floors) + 1
            local nextY = floors[nextIdx]
            local distXZ = math.sqrt((player.x - el.x)^2 + (player.z - el.z)^2)
            if distXZ < math.max(150, (el.width or 180) * 0.75) then
                if math.abs(player.y - curY) < 130 then
                    consider("el." .. el.id, string.format("Ride %s to Floor %d (%.1fm)", el.name, nextIdx, nextY / 100), el.x, curY, el.z, function()
                        if el.lockedItem and el.lockedItem ~= "" and not sbHasItem(el.lockedItem) then
                            obm.mission.say("Requires " .. (el.lockedLabel ~= "" and el.lockedLabel or el.lockedItem), "warning")
                            return
                        end
                        if used(el, player, "ride") then liftTravel(el, curIdx, nextIdx, player) end
                    end, 180)
                elseif el.hasRoofHatch and math.abs(player.y - (curY + 240)) < 120 then
                    consider("elhatch." .. el.id, "Drop into " .. el.name .. " Cab", el.x, curY + 240, el.z, function()
                        if used(el, player, "hatch") then obm.world.set_pos(player.ref, el.x, curY + 5, el.z) end
                    end, 180)
                else
                    -- Call elevator to player's closest floor
                    local nearestIdx, nearestDist = 1, 1e9
                    for idx, fy in ipairs(floors) do
                        local dy = math.abs(player.y - fy)
                        if dy < nearestDist then nearestIdx, nearestDist = idx, dy end
                    end
                    if nearestDist < 140 then
                        consider("elcall." .. el.id, "Call " .. el.name, el.x, floors[nearestIdx], el.z, function()
                            if used(el, player, "call") then liftTravel(el, curIdx, nearestIdx) end
                        end, 180)
                    end
                end
            end
        end
    end

    if best then
        local key = best.key .. ":" .. best.label
        if sbActionKey ~= key then
            sbClearAction()
            local actionId = "sb." .. best.key
            if obm.actions.register(actionId, {label = best.label, key = "E", x = best.x, y = best.y, z = best.z, radius = best.radius}, best.fn) then
                sbActionId, sbActionKey = actionId, key
            end
        end
    else
        sbClearAction()
    end
end

sbArmedAccidents = {}
sbTriggeredAccidents = {}
sbElevatorFloor = {}
local sbTelemetryTimer = 0

function sbFindNpcNear(x, y, z, radius, onlyName)
    local best, bestD = nil, radius
    for _, a in ipairs(obm.world.actors()) do
        if a.alive ~= false and (not onlyName or onlyName == "" or a.name == onlyName) then
            local dx, dy, dz = (a.x or 0) - x, (a.y or 0) - y, (a.z or 0) - z
            local d = math.sqrt(dx * dx + dz * dz)
            if d < bestD and math.abs(dy) < 160 then
                best, bestD = a, d
            end
        end
    end
    return best
end

function sbAccidentEliminate(actor, msg)
    if not actor or not actor.ref or actor.dead then return end
    obm.api.Zhm3Actor__Die(actor.ref)
    obm.mission.say(msg or "Accident Kill", "info")
    obm.log("editor_event accident_kill " .. tostring(actor.name or "") .. " " .. math.floor(sbElapsed * 1000))
end

function sbTriggerAccident(acc)
    sbTriggeredAccidents[acc.id] = true
    obm.log("editor_event accident " .. acc.id .. " " .. acc.accidentType .. " " .. math.floor(sbElapsed * 1000))
    if acc.accidentType == "FallingRig" then
        if obm.world.explode then
            obm.world.explode(acc.x, acc.y + 30, acc.z, acc.radius or 220, 0, 260)
        end
        for _, a in ipairs(obm.world.actors()) do
            if a.alive ~= false then
                local dx, dy, dz = (a.x or 0) - acc.x, (a.y or 0) - acc.y, (a.z or 0) - acc.z
                if math.sqrt(dx * dx + dz * dz) <= (acc.radius or 220) and math.abs(dy) < 180 then
                    sbAccidentEliminate(a, acc.name .. " — Accident Kill!")
                end
            end
        end
        obm.mission.say(acc.name .. " dropped!", "info")
    elseif acc.accidentType == "GasLeak" or acc.accidentType == "ElectricPuddle" then
        if obm.world.explode then
            obm.world.explode(acc.x, acc.y + 20, acc.z, acc.radius or 240, 450, 280)
        end
        local victim = sbFindNpcNear(acc.x, acc.y, acc.z, acc.radius or 240, acc.linkedTarget)
        if victim then sbAccidentEliminate(victim, acc.name .. " — Accident Kill!") end
    end
end

local function sbUpdateAccidents()
    for _, acc in ipairs(editorSandbox.accidents or {}) do
        if sbArmedAccidents[acc.id] and not sbTriggeredAccidents[acc.id] then
            local victim = sbFindNpcNear(acc.x, acc.y, acc.z, acc.radius or 160, acc.linkedTarget)
            if victim then
                if acc.accidentType == "PoisonSpot" then
                    sbAccidentEliminate(victim, (victim.name or "Target") .. " poisoned — Accident Kill!")
                    sbTriggeredAccidents[acc.id] = true
                elseif acc.accidentType == "GasLeak" or acc.accidentType == "ElectricPuddle" then
                    sbTriggerAccident(acc)
                end
            end
        end
    end
end

local function sbUpdateBehaviors()
    local byName
    for _, ov in ipairs(editorSandbox.actorOverrides or {}) do
        if ov.behavior == "escort" and ov.escortTarget and sbElapsed >= (ov.nextMove or 0) then
            ov.nextMove = sbElapsed + 0.5
            if not byName then
                byName = {}
                for _, a in ipairs(obm.world.actors()) do byName[a.name] = a end
            end
            local guard, vip = byName[ov.name], byName[ov.escortTarget]
            if guard and vip and guard.alive and vip.alive then
                local dx, dz = (vip.x or 0) - (guard.x or 0), (vip.z or 0) - (guard.z or 0)
                if math.sqrt(dx * dx + dz * dz) > 210 then
                    obm.ai.go_to(guard.ref, vip.x - 90, vip.y, vip.z - 90)
                end
            end
        end
    end
end

local function sbWriteTelemetry(dt, player)
    local path = editorSandbox.telemetryFile
    if not path or path == "" or not io or not io.open then return end
    sbTelemetryTimer = sbTelemetryTimer + dt
    if sbTelemetryTimer < 0.25 then return end
    sbTelemetryTimer = 0
    local f = io.open(path, "w")
    if f then
        f:write(string.format('{"x":%.1f,"y":%.1f,"z":%.1f,"yaw":%.1f,"t":%.2f}\n',
            player.x or 0, player.y or 0, player.z or 0, player.yaw or 0, sbElapsed))
        f:close()
    end
end

local function sbKeep()
    if not sbActive or sbElapsed == 0 then return end
    local kept = {
        elapsed = sbElapsed, evidence = sbRecordedEvidence, ruleFailed = sbRuleFailed, cameras = {},
        disguises = sbUsedDisguises, devices = sbDisabledDevices, bodies = sbContainerBodies, stowed = sbStowedBodies,
        hiding = sbHidingIn and sbHidingIn.id, hidingFrom = sbHidingPrev,
        armed = sbArmedAccidents, triggered = sbTriggeredAccidents, floors = sbElevatorFloor,
        interactions = keepInteractions(), scripts = {},
    }
    for id, st in pairs(sbCamState) do
        kept.cameras[id] = {phase = st.phase, seen = st.seen, tripped = st.tripped, disabled = st.disabled}
    end
    for key, script in pairs(sbKeepers) do kept.scripts[key] = script.save() end
    return kept
end

-- In the first frame, once the doors and people are in place.
local function sbResume(player)
    local kept = sbKept
    sbElapsed, sbRecordedEvidence, sbRuleFailed = kept.elapsed, kept.evidence, kept.ruleFailed
    sbUsedDisguises, sbDisabledDevices, sbContainerBodies = kept.disguises, kept.devices, kept.bodies
    sbStowedBodies = kept.stowed or {}
    for _, body in ipairs(sbStowedBodies) do obm.world.stow_body(body) end
    sbArmedAccidents, sbTriggeredAccidents, sbElevatorFloor = kept.armed, kept.triggered, kept.floors
    sbTrespassWarned = sbElapsed
    for id, st in pairs(kept.cameras) do
        if sbCamState[id] then sbCamState[id] = st end
    end
    for _, c in ipairs(editorSandbox.containers or {}) do
        if c.id == kept.hiding then sbHidingIn, sbHidingPrev = c, kept.hidingFrom end
    end
    for _, dev in ipairs(editorSandbox.devices or {}) do
        if sbDisabledDevices[dev.id] then
            if dev.deviceType == "FuseBox" then obm.lights.set_blackout(true)
            elseif dev.deviceType == "VCR" then
                for _, c in ipairs(obm.world.cameras()) do obm.world.set_camera_disabled(c.ref, true) end
            end
        end
    end
    restoreInteractions(kept.interactions, player, sbElevatorFloor)
    sbApplyActors(true)
end

obm.save.keep("editor.sandbox", sbKeep, function(kept) sbKept = kept end)

local function sbResetAll()
    sbArmedAccidents = {}
    sbTriggeredAccidents = {}
    sbElevatorFloor = {}
    for _, acc in ipairs(editorSandbox.accidents or {}) do
        if acc.armed then sbArmedAccidents[acc.id] = true end
    end
    sbReset()
end

sbResetAll()
obm.on("scene_loaded", sbResetAll)
obm.on("scene_unload", function() sbActive = false sbClearAction() end)
obm.on("mission_outcome", function() sbActive = false sbClearAction() end)
obm.on("frame", function(dt)
    if not sbActive or dt <= 0 or obm.scene.menu_open() then
        sbClearAction()
        return
    end
    local player = obm.player.get()
    if not player then sbClearAction() return end
    -- Scene loading can run before native events finish PostInit2.
    local kept = sbKept
    if sbElapsed == 0 then resetInteractions() end
    if kept then
        sbResume(player)
        sbKept = nil
        for key, script in pairs(sbKeepers) do
            if kept.scripts[key] ~= nil then script.load(kept.scripts[key]) end
        end
    elseif sbElapsed == 0 and editorSandbox.nativeInteractions then
        for _, d in ipairs(editorSandbox.disguises) do
            local ref, err = obm.world.place_disguise(d.outfit, d.x, d.y, d.z, d.yaw)
            d.bundle = ref
            if not ref then obm.log("Cannot place " .. d.name .. ": " .. tostring(err)) end
        end
    end
    sbElapsed = sbElapsed + dt
    sbApplyActors()
    sbUpdateCameras(dt, player)
    if not sbActive then return end
    sbUpdateZones(dt, player)
    if editorSandbox.atmosphere and editorSandbox.atmosphere.volumes then
        sbEnvironment(editorSandbox.atmosphere,player,false)
    end
    sbUpdateAccidents()
    sbUpdateBehaviors()
    sbCheckRules()
    if not sbActive then return end
    updateInteractions(dt, player, sbElevatorFloor)
    sbOfferNearest(player)
    sbWriteTelemetry(dt, player)
end)

