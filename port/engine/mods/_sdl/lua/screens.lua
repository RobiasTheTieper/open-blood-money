-- Full-screen pages for a mission: its briefing, the objectives, the results
-- and a newspaper. The game stands still while they are shown.
do
    local hud, input, mission = api.hud, api.input, api.mission
    local WHITE, SOFT, MUTED, RED, BLACK = 0xf2eee6, 0xcfc9bf, 0x9e9890, 0xc81822, 0x060607
    local PAPER, PRINT = 0xe6e1d3, 0x1d1b18
    local FADE = 0.35
    local screen
    -- Levels whose briefing has been read. Restart does not show it again.
    local briefed = {}

    -- Text ------------------------------------------------------------------

    local function wrap(text, size, width, font)
        local lines = {}
        for paragraph in (text .. "\n"):gmatch("(.-)\r?\n") do
            local line = ""
            for word in paragraph:gmatch("%S+") do
                local longer = line == "" and word or line .. " " .. word
                if line ~= "" and hud.text_size(size, longer, font) > width then
                    lines[#lines + 1], line = line, word
                else
                    line = longer
                end
            end
            lines[#lines + 1] = line
        end
        return lines
    end

    -- Measuring every word each frame would be wasteful: a page keeps its lines.
    local function lines(page, text, size, width, font)
        page.wrapped = page.wrapped or {}
        local kept = page.wrapped[text]
        if not kept or kept.size ~= size or kept.width ~= width then
            kept = { size = size, width = width, lines = wrap(text, size, width, font) }
            page.wrapped[text] = kept
        end
        return kept.lines
    end

    -- Draws wrapped text and returns where it ends. align: 0 left, 0.5 centred.
    local function write(page, x, y, width, size, rgb, alpha, text, font, align, spacing)
        spacing = spacing or 1.3
        for _, line in ipairs(lines(page, text, size, width, font)) do
            if line == "" then
                y = y + size * spacing * 0.6
            else
                local left = x
                if align then left = x + (width - hud.text_size(size, line, font)) * align end
                hud.text(left, y, size, rgb, alpha, line, font, false)
                y = y + size * spacing
            end
        end
        return y
    end

    local function clock(seconds)
        seconds = math.floor(seconds)
        if seconds >= 3600 then
            return ("%d:%02d:%02d"):format(seconds // 3600, seconds // 60 % 60, seconds % 60)
        end
        return ("%d:%02d"):format(seconds // 60, seconds % 60)
    end

    -- Files are found next to the mission file, then in the mod.
    local function found(path, open, ...)
        local dir = mission.dir()
        local file = dir ~= "" and open(dir .. "/" .. path, ...) or open(path, ...)
        if not file then api.log.warn("cannot open " .. path) end
        return file or nil
    end

    -- The picture fills the box and what is too much is cut off, seen from `focus`
    -- (0 the left or top edge, 1 the right or bottom).
    local function cover(image, x, y, w, h, alpha, focus, tint)
        local scale = math.max(w / image.w, h / image.h)
        local sw, sh = w / scale, h / scale
        hud.image_region(image.id, x, y, w, h, (image.w - sw) * focus, (image.h - sh) * focus, sw, sh, 0, alpha, tint)
    end

    -- A place: a marker's name, a ref, {x, y, z} or a table with x, y and z.
    local function spot(p)
        if type(p) == "string" then p = api.world.ref(p) end
        if type(p) == "table" and p[1] then return vec(p[1], p[2], p[3]) end
        return position(p)
    end

    -- A screen --------------------------------------------------------------

    local function stopVoice()
        if screen and screen.voice then
            screen.voice:stop()
            screen.voice = nil
        end
    end

    local function shut()
        local old = screen
        if not old then return end
        stopVoice()
        if old.music then old.music:stop(2) end
        screen = nil
        for _, sub in ipairs(old.subs) do
            sub:disconnect()
        end
        api.camera.clear_override()
        api.time.pause(false)
        api.resources.clear("hud.osd")
        mission.release(old.fade or 0)
        return old
    end

    local function close(action)
        local old = shut()
        if old and old.done then old.done(action) end
    end

    local function turn(to)
        local page = screen.pages[to]
        if not page then return end
        stopVoice()
        screen.index, screen.since = to, api.time.now()
        screen.viewed = screen.since
        if page.image and not page.picture then page.picture = found(page.image, hud.load_image) end
        if page.voice then screen.voice = found(page.voice, api.audio.start, { group = "voice" }) end
        local view = page.camera
        if not view then api.camera.clear_override() end
        screen.view = view
    end

    local function any(keys)
        for key in keys:gmatch("[^,]+") do
            if input.just_pressed(key) then return true end
        end
        return false
    end

    -- The choice under the pointer, if any.
    local function pointed()
        local x, y = input.pointer()
        if not x then return end
        for i, box in ipairs(screen.boxes) do
            if x >= box[1] and x <= box[3] and y >= box[2] and y <= box[4] then return i end
        end
    end

    local function confirm()
        local page = screen.pages[screen.index]
        if screen.index < #screen.pages then return turn(screen.index + 1) end
        local choice = page.choices and page.choices[screen.choice]
        screen.closing = { choice and choice.id }
    end

    local function update()
        local now = api.time.now()
        mission.stay(5)
        -- A frame after the press, so that the game, still paused, does not act on it too.
        if screen.closing then return close(screen.closing[1]) end
        -- The game's menu has the keys while it is open, and lets the game run
        -- on when it closes.
        if api.scene.menu_open() then
            screen.menu, screen.down = true, true
            return
        elseif screen.menu then
            screen.menu, screen.opened = nil, now
            if screen.paused then
                api.time.pause(false)
                api.time.pause(true)
            end
        end
        if not screen.paused then
            -- A scene that has just loaded puts everyone on their feet and
            -- fades in first, behind black.
            if now >= screen.settled then
                screen.paused, screen.viewed = true, now
                api.time.pause(true)
                mission.release(screen.settled > screen.opened and 0.8 or 0)
            else
                mission.hold()
            end
        end
        local page = screen.pages[screen.index]
        local view = screen.view
        if view then
            local t = view.seconds and math.min(1, (now - screen.viewed) / view.seconds) or 0
            t = t * t * (3 - 2 * t)
            local from, at = spot(view.from), spot(view.at)
            if view.to then from = from:lerp(spot(view.to), t) end
            if view.at_to then at = at:lerp(spot(view.at_to), t) end
            api.camera.set_override(from.x, from.y, from.z, at.x, at.y, at.z, view.fov or 1, { render_only = true })
        end
        -- A press that led here is not meant for the page.
        local down = input.pointer_down()
        local click = down and not screen.down
        screen.down = down
        if now - screen.opened < 0.4 then return end
        local choices = page.choices
        if choices then
            local step = 0
            if any("Right,D,Down,S") or input.pad_pressed("dpright") or input.pad_pressed("dpdown") then step = 1 end
            if any("Left,A,Up,W") or input.pad_pressed("dpleft") or input.pad_pressed("dpup") then step = -1 end
            if step ~= 0 then screen.choice = (screen.choice + step - 1) % #choices + 1 end
            local over = pointed()
            if over then screen.choice = over end
            if click and (input.pointer()) and not over then click = false end
        elseif screen.index > 1 and (any("Left,Backspace") or input.pad_pressed("dpleft") or input.pad_pressed("b")) then
            return turn(screen.index - 1)
        end
        -- Escape and Start open the game's menu.
        if screen.leave and (any("Tab") or input.pad_pressed("back")) then
            screen.closing = { screen.leave }
            return
        end
        if click or any("Return,Space,Keypad Enter") or input.pad_pressed("a") then return confirm() end
        if page.seconds and now - screen.since >= page.seconds and screen.index < #screen.pages then
            turn(screen.index + 1)
        end
    end

    -- A key or button and what it does; returns where the next one goes.
    local function prompt(x, y, size, key, button, text, alpha)
        local name = input.keyboard_prompts() and key or button
        local w = hud.text_size(size, name)
        hud.rect_outline(x, y - size * 0.16, w + size * 0.7, size * 1.4, MUTED, 0.7 * alpha)
        hud.text(x + size * 0.35, y, size, WHITE, alpha, name, true, false)
        x = x + w + size * 1.2
        hud.text(x, y, size, SOFT, alpha, text, true, false)
        return x + hud.text_size(size, text) + size * 1.6
    end

    local function footer(area, alpha)
        local page = screen.pages[screen.index]
        local size, x, y = area.h * 0.03, area.x, area.y + area.h * 0.95
        screen.boxes = {}
        if page.choices then
            for i, choice in ipairs(page.choices) do
                local w, h = hud.text_size(size * 1.15, choice.label)
                local chosen = i == screen.choice
                local pad = size * 0.8
                hud.rect(x, y - size * 0.4, w + pad * 2, h + size * 0.5, chosen and RED or BLACK, (chosen and 0.95 or 0.6) * alpha)
                hud.text(x + pad, y - size * 0.15, size * 1.15, chosen and WHITE or SOFT, alpha, choice.label, true, false)
                screen.boxes[i] = { x, y - size * 0.4, x + w + pad * 2, y + h + size * 0.1 }
                x = x + w + pad * 2 + size * 0.5
            end
            return
        end
        if hud.size().touch then
            hud.text(x, y, size, SOFT, alpha, "Tap to continue", true, false)
            return
        end
        x = prompt(x, y, size, "ENTER", "A", screen.index < #screen.pages and "Next" or screen.final or "Continue", alpha)
        if screen.index > 1 then x = prompt(x, y, size, "BACKSPACE", "B", "Back", alpha) end
        if screen.leave and screen.index < #screen.pages then prompt(x, y, size, "TAB", "BACK", "Skip", alpha) end
        if #screen.pages > 1 then
            local text = screen.index .. " / " .. #screen.pages
            hud.text(area.x + area.w - hud.text_size(size, text), y, size, MUTED, alpha, text, true, false)
        end
    end

    local function draw()
        local size = hud.size()
        local ix, iy = size.inset_x or 0, size.inset_y or 0
        local full = { x = -ix, y = -iy, w = size.w + ix * 2, h = size.h + iy * 2 }
        -- Room for text: a margin inside the safe area, no wider than 16 by 9.
        local h = size.h * 0.86
        local w = math.min(size.w * 0.9, h * 1.9)
        local area = { x = (size.w - w) / 2, y = size.h * 0.06, w = w, h = h }
        local page = screen.pages[screen.index]
        local age = api.time.now() - screen.since
        local alpha = math.min(1, math.max(0, age / FADE))
        page.draw(page, full, area, alpha)
        footer(area, math.min(1, math.max(0, (age - 0.2) / FADE)))
    end

    -- opts: done(id), leave (the id closing it early gives), final (what the last
    -- page's prompt says), settle (seconds the game runs on, covered, first).
    local function show(pages, opts)
        if screen then shut() end
        local now = api.time.now()
        screen = {
            pages = pages, index = 1, since = now, opened = now, choice = 1, boxes = {}, down = true,
            settled = now + (opts.settle or 0), done = opts.done, leave = opts.leave, final = opts.final, fade = opts.fade, subs = {},
        }
        hud.set_osd_visible(false)
        turn(1)
        -- Last, over what other mods draw.
        screen.subs = {
            api.on("frame", update, { scope = "scene" }),
            api.on("hud_draw", draw, { scope = "scene", priority = -1000 }),
        }
        update()
    end
    onReset(shut)

    -- Pages -------------------------------------------------------------------

    -- Behind the text: the page's picture, the level itself, or black.
    local function backdrop(page, full, alpha, dark)
        if page.picture then
            hud.rect(full.x, full.y, full.w, full.h, BLACK, 1)
            local drift = 1 + 0.03 * math.min(1, (api.time.now() - screen.since) / 12)
            local w, h = full.w * drift, full.h * drift
            cover(page.picture, full.x - (w - full.w) / 2, full.y - (h - full.h) / 2, w, h, alpha, page.focus or 0.5)
        elseif not page.camera then
            hud.rect(full.x, full.y, full.w, full.h, BLACK, dark or 1)
        end
        if page.picture or page.camera then
            hud.gradient_rect(full.x, full.y, full.w * 0.75, full.h, BLACK, 0.92, 0)
            hud.gradient_rect(full.x, full.y + full.h * 0.7, full.w, full.h * 0.3, BLACK, 0, 0.85, true)
        end
    end

    local function heading(page, area, alpha, label, title)
        local y, h = area.y, area.h
        if label and label ~= "" then
            hud.text(area.x, y, h * 0.03, RED, alpha, label:upper(), true, false)
            y = y + h * 0.05
        end
        y = write(page, area.x, y, page.title_width or area.w * 0.6, h * 0.075, WHITE, alpha, title:upper(), "heavy", nil, 1)
        hud.rect(area.x, y + h * 0.018, h * 0.12, math.max(2, h * 0.004), RED, alpha)
        return y + h * 0.055
    end

    -- Names as the player should read them: "Night_Guard" is Night Guard.
    local function readable(name)
        return (tostring(name):gsub("_+", " "))
    end

    -- Every objective in order: its number, what to do and whether it is done.
    local function objectives(m)
        local out, seen = {}, {}
        if not m then return out end
        local def, done = m.def, m.objectives_done or {}
        local texts = def.objectives or {}
        local function add(n, text, optional)
            if not n or seen[n] then return end
            local entry = { number = n, text = texts[n] or text, done = done[n] == true, optional = optional or nil }
            seen[n], out[#out + 1] = entry, entry
        end
        local entries = type(def.targets) == "table" and def.targets or { def.targets }
        for i, target in ipairs(m.targets or {}) do
            local entry = entries[i]
            local text = type(entry) == "table" and entry.text
            add(target.objective, text or "Eliminate " .. readable(target.name))
        end
        local exit = def.exit ~= false and (m.exit_objective or 1)
        for n, text in pairs(texts) do
            if n ~= exit then add(n, text) end
        end
        if exit then
            add(exit, type(def.exit) == "table" and def.exit.text or "Escape")
            for i, goal in ipairs(def.optional or {}) do
                local names = { no_bodies_found = "No bodies found", no_witnesses = "No witnesses", suit_only = "Suit only" }
                add(goal.objective or exit + i, goal.text or names[goal.type], true)
            end
        end
        table.sort(out, function(a, b) return a.number < b.number end)
        return out
    end

    local function drawObjectives(page, x, y, width, h, alpha, list)
        local size = h * 0.03
        for _, goal in ipairs(list) do
            if goal.text then
                local box = size * 0.62
                hud.rect_outline(x, y + size * 0.25, box, box, goal.done and WHITE or MUTED, alpha)
                if goal.done then
                    hud.line(x + box * 0.18, y + size * 0.25 + box * 0.5, x + box * 0.42, y + size * 0.25 + box * 0.76, WHITE, alpha, size * 0.09)
                    hud.line(x + box * 0.42, y + size * 0.25 + box * 0.76, x + box * 0.88, y + size * 0.25 + box * 0.14, WHITE, alpha, size * 0.09)
                end
                local text = goal.optional and goal.text .. "  (optional)" or goal.text
                y = write(page, x + size * 1.1, y, width - size * 1.1, size, goal.done and MUTED or WHITE, alpha, text, false) + size * 0.3
            end
        end
        return y
    end

    local function drawText(page, full, area, alpha)
        backdrop(page, full, alpha)
        local width = area.w * (page.width or 0.46)
        local y = heading(page, area, alpha, page.label, page.title)
        if page.text then y = write(page, area.x, y, width, area.h * 0.03, SOFT, alpha, page.text, false, nil, 1.4) + area.h * 0.03 end
        if page.objectives then
            hud.text(area.x, y, area.h * 0.028, RED, alpha, "OBJECTIVES", true, false)
            drawObjectives(page, area.x, y + area.h * 0.045, width, area.h, alpha, page.objectives)
        end
    end

    -- Sets a story in two columns: the first may start lower, under a picture.
    -- The largest type that fits, and columns that end level.
    local function columns(page, text, width, tops, bottom, h)
        local kept = page.columns
        if kept and kept.h == h then return kept end
        for step = 18, 9, -1 do
            local size = h * step * 0.002
            local all = wrap(text, size, width, false)
            local function place(limit)
                local out, column, y = {}, 1, tops[1]
                for _, line in ipairs(all) do
                    if line ~= "" and y + size * 1.3 > limit then
                        if column == 2 then return end
                        column, y = 2, tops[2]
                    end
                    -- A column does not begin with an empty line.
                    if line ~= "" then
                        out[#out + 1] = { column = column, y = y, text = line }
                        y = y + size * 1.34
                    elseif y > tops[column] then
                        y = y + size * 0.7
                    end
                end
                return out
            end
            local set = place(bottom)
            if set or step == 9 then
                local limit = tops[1] + size * 2
                while set and limit < bottom do
                    local level = place(limit)
                    if level then
                        set = level
                        break
                    end
                    limit = limit + size * 0.5
                end
                page.columns = { h = h, size = size, lines = set or {} }
                return page.columns
            end
        end
    end

    -- A page on the front of a newspaper.
    local function drawPaper(page, full, area, alpha)
        local paper = page.paper
        hud.rect(full.x, full.y, full.w, full.h, BLACK, 1)
        local h = area.h * 0.92
        local w = math.min(h * 0.92, area.w)
        local x, y = area.x + (area.w - w) / 2, area.y + (1 - alpha) * h * 0.03
        hud.rect(x, y, w, h, PAPER, alpha)
        local m = h * 0.045
        local left, inner = x + m, w - m * 2
        local top = y + m * 0.7
        top = write(page, left, top, inner, h * 0.085, PRINT, alpha, paper.name or "The Daily Record", "heavy", 0.5, 1)
        hud.rect(left, top + h * 0.012, inner, h * 0.003, PRINT, alpha)
        local small = h * 0.021
        local line = top + h * 0.022
        hud.text(left, line, small, PRINT, alpha, paper.date or "", true, false)
        local price = paper.price or ""
        hud.text(left + inner - hud.text_size(small, price), line, small, PRINT, alpha, price, true, false)
        hud.rect(left, line + small * 1.35, inner, h * 0.0015, PRINT, alpha)
        top = write(page, left, line + small * 2, inner, h * 0.072, PRINT, alpha, paper.headline or "", "heavy", 0.5, 1) + h * 0.015
        if paper.subhead then top = write(page, left, top, inner, h * 0.03, PRINT, alpha, paper.subhead, true, 0.5) + h * 0.012 end
        local gap = m * 0.7
        local column = (inner - gap) / 2
        local column_top = top
        if page.picture then
            local ph = math.min(column * page.picture.h / page.picture.w, h * 0.34)
            cover(page.picture, left, top, column, ph, alpha, 0.5)
            hud.rect_outline(left, top, column, ph, PRINT, 0.6 * alpha, 1)
            top = top + ph + small * 0.4
            if paper.caption then top = write(page, left, top, column, small * 0.95, PRINT, 0.75 * alpha, paper.caption, false) end
            top = top + small * 0.5
        end
        -- In the sheet's own height, which moves while it fades in.
        local story = columns(page, paper.text or "", column, { top - y, column_top - y }, h - m * 0.8, h)
        for _, line in ipairs(story.lines) do
            hud.text(line.column == 1 and left or left + column + gap, y + line.y, story.size, PRINT, 0.9 * alpha, line.text, false, false)
        end
    end

    local ROWS = {
        { "Accidents", "accident_kills" }, { "Shots fired", "shots_fired" }, { "Disguises used", "disguises_used" },
        { "Guards killed", "enemies_killed", true }, { "Police killed", "police_killed", true },
        { "Civilians killed", "innocents_killed", true }, { "Witnesses", "witnesses", true },
        { "Bodies found", "bodies_found", true }, { "Caught on camera", "caught_on_tape", true },
        { "Covers blown", "cover_blown", true }, { "Items left behind", "items_left", true },
    }

    local function drawResults(page, full, area, alpha)
        local r = page.result
        if page.picture then
            backdrop(page, full, alpha)
        else
            hud.rect(full.x, full.y, full.w, full.h, BLACK, 0.9 * alpha)
        end
        local y = heading(page, area, alpha, r.title, r.complete and "Mission accomplished" or "Mission failed")
        local left = area.w * 0.46
        if r.complete then
            hud.text(area.x, y, area.h * 0.028, RED, alpha, "RATING", true, false)
            y = write(page, area.x, y + area.h * 0.035, left, area.h * 0.055, WHITE, alpha, r.rating, "heavy", nil, 1) + area.h * 0.03
        elseif r.reason then
            y = write(page, area.x, y, left, area.h * 0.036, WHITE, alpha, r.reason, false) + area.h * 0.03
        end
        if r.text then y = write(page, area.x, y, left, area.h * 0.03, SOFT, alpha, r.text, false, nil, 1.4) + area.h * 0.03 end
        drawObjectives(page, area.x, y, left, area.h, alpha, r.objectives)

        local x, w, size = area.x + area.w * 0.58, area.w * 0.42, area.h * 0.03
        local line = area.y + area.h * 0.185
        local function row(label, value, bad)
            hud.text(x, line, size, SOFT, alpha, label, false, false)
            hud.text(x + w - hud.text_size(size, value), line, size, bad and RED or WHITE, alpha, value, true, false)
            hud.rect(x, line + size * 1.45, w, math.max(1, hud.size().pixel), MUTED, 0.25 * alpha)
            line = line + size * 1.8
        end
        row("Time", clock(r.time))
        if r.targets > 0 then row("Targets", r.targets_killed .. " / " .. r.targets, r.targets_killed < r.targets) end
        for _, entry in ipairs(ROWS) do
            local value = r.stats[entry[2]] or 0
            row(entry[1], tostring(value), entry[3] and value > 0)
        end
    end

    -- The public functions ---------------------------------------------------

    local function details()
        return api.level.info() or { title = "Mission", id = "" }
    end

    local function check(page, kind)
        assert(type(page) == "table", "expected a " .. kind)
        if page.camera then
            assert(spot(page.camera.from) and spot(page.camera.at), "a page's camera needs from and at")
        end
        return page
    end

    local function textPages(def, m)
        local info = details()
        if type(def) == "string" then def = { pages = { { text = def } } } end
        assert(type(def) == "table", "expected a briefing")
        local list = {}
        for i, page in ipairs(def.pages or def) do
            check(page, "briefing page")
            list[i] = {
                draw = drawText, label = page.label or def.place, title = page.title or def.title or info.title,
                text = page.text, image = page.image, camera = page.camera, voice = page.voice, seconds = page.seconds,
                focus = page.focus, width = page.width,
            }
        end
        assert(#list > 0, "a briefing needs at least one page")
        -- What to do goes on the last page, unless a page asks for it.
        list[#list].objectives = def.objectives ~= false and m and objectives(m) or nil
        return list
    end

    function obm.mission.objectives(m) return objectives(m) end

    function obm.mission.screen_open() return screen ~= nil end

    function obm.mission.close_screen()
        close()
    end

    function obm.mission.briefing(def, done, m, once)
        assert(done == nil or type(done) == "function", "expected a callback")
        local pages = textPages(def, m)
        local id = details().id
        if once and briefed[id] then return done and done() end
        briefed[id] = true
        local opening = mission.level_time() < 2
        show(pages, {
            settle = opening and 1.6 or 0, fade = opening and 0.6 or 0, final = opening and "Begin" or "Close", leave = "skip",
            done = function()
                if done then done() end
            end,
        })
        if type(def) == "table" and def.music then
            screen.music = found(def.music, api.audio.start, { group = "music", loop = true })
        end
    end

    -- The mission's objectives as they stand, on the game's Briefing button.
    function obm.mission.show_objectives(m)
        local info = details()
        show({ { draw = drawText, label = "Objectives", title = info.title, objectives = objectives(m) } }, { leave = "close", final = "Close" })
    end

    local REASONS = { hitmandied = "Agent 47 died." }

    function obm.mission.results(opts, m)
        opts = opts or {}
        assert(type(opts) == "table", "expected results options")
        local complete, reason = not m or m.state == "complete", m and m.reason
        local died = reason and reason:lower():find("/hitmandied", 1, true)
        local stats = api.rating.live() or {}
        local list = m and m.targets or {}
        local down = 0
        for _, target in ipairs(list) do
            if target.dead then down = down + 1 end
        end
        if reason then
            local key = reason:match("([^/]+)$")
            reason = REASONS[key and key:lower() or ""] or not reason:find("/", 1, true) and reason or nil
        end
        local result = {
            complete = complete, reason = reason, title = opts.title or details().title, text = opts.text,
            rating = stats.rating or "N/A", time = mission.game_time(), stats = stats, targets = #list, targets_killed = down,
            objectives = objectives(m), mission = m,
        }
        -- A rating is for a mission that was finished; the text may depend on it.
        if type(result.text) == "function" then result.text = result.text(result) end
        local pages = {}
        local paper = opts.newspaper
        if type(paper) == "function" then paper = paper(result) end
        if paper and complete then
            check(paper, "newspaper")
            pages[1] = { draw = drawPaper, paper = paper, image = paper.image }
        end
        local choices = {}
        if complete then
            choices[1] = { id = "leave", label = "Continue" }
            choices[2] = { id = "restart", label = "Play again" }
        else
            local save = api.save.last()
            if save then choices[1] = { id = "load", label = "Load last save", slot = save.slot } end
            choices[#choices + 1] = { id = "restart", label = "Restart" }
            choices[#choices + 1] = { id = "leave", label = "Quit" }
        end
        pages[#pages + 1] = { draw = drawResults, result = result, image = opts.image, choices = choices }

        local function finish(id)
            if not id then return end
            if opts.on_close and opts.on_close(id, result) == false then return end
            -- Black until what comes next has loaded.
            mission.hold({ timeout = 0.5 })
            if id == "restart" then
                mission.restart()
            elseif id == "load" then
                if not api.save.load(choices[1].slot) then show(pages, { done = finish }) end
            else
                api.gamemode.quit_to_launcher()
            end
        end
        -- 47's death has been a long scene of its own.
        local left = opts.delay or died and 0.5 or 2.5
        local waiting
        local function open()
            if waiting then waiting:disconnect() end
            show(pages, { done = finish })
        end
        if left <= 0 then return open() end
        mission.stay(5)
        waiting = api.on("frame", function()
            left = left - api.time.real_dt()
            mission.stay(5)
            if left <= 0 then open() end
        end, { scope = "scene" })
    end
end
