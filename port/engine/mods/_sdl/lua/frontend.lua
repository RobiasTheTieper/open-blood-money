-- A mission's objectives and result, and what the game's own briefing,
-- debriefing and newspaper of a standalone level show in place of a mission's.
local missionOutline, missionResult
do
    local mission = api.mission
    -- The game's kinds of objective.
    local KINDS = { target = "T", retrieve = "R", escape = "E", dispose = "D", protect = "P", optional = "O" }
    local CHECKS = { no_bodies_found = "No bodies found", no_witnesses = "No witnesses", suit_only = "Suit only" }

    -- Names as the player should read them: "Night_Guard" is Night Guard.
    local function readable(name)
        return (tostring(name):gsub("_+", " "))
    end

    -- One value or a list of them, as a list.
    local function list(value)
        if type(value) == "table" and (value[1] ~= nil or next(value) == nil) then return value end
        return { value }
    end

    -- Every objective in order: its number, what to do and whether it is done.
    -- `about` holds what the mission says of it. A mission that has not started
    -- numbers them as it will.
    function missionOutline(m)
        local out, seen = {}, {}
        if not m then return out end
        local def, done = m.def, m.objectives_done or {}
        local said = def.objectives or {}
        local function add(n, text, kind, from)
            if not n or seen[n] then return end
            local own = said[n]
            if type(own) ~= "table" then own = { text = own } end
            local about = setmetatable({}, { __index = function(_, key)
                if own[key] ~= nil then return own[key] end
                return type(from) == "table" and from[key] or nil
            end })
            local entry = {
                number = n, text = own.text or text, done = done[n] == true, optional = kind == "optional" or nil,
                kind = own.type or kind, about = about,
            }
            seen[n], out[#out + 1] = entry, entry
        end
        local last = 0
        for i, given in ipairs(list(def.targets)) do
            local target = type(given) == "table" and given or { name = given }
            local n = target.objective or i
            last = math.max(last, n)
            add(n, target.text or "Eliminate " .. (target.who or readable(target.name or target.actor)), "target", target)
        end
        local way = type(def.exit) == "table" and def.exit or {}
        local exit = def.exit ~= false and (m.exit_objective or way.objective or last + 1)
        for n in pairs(said) do
            if n ~= exit then add(n, nil, "retrieve") end
        end
        if exit then
            add(exit, way.text or "Escape", "escape", way)
            for i, goal in ipairs(list(def.optional)) do
                add(goal.objective or exit + i, goal.text or CHECKS[goal.type], "optional", goal)
            end
        end
        table.sort(out, function(a, b) return a.number < b.number end)
        return out
    end

    local REASONS = { hitmandied = "Agent 47 died." }

    -- How the mission ended, for the pages that depend on it.
    function missionResult(m, opts, info)
        local complete, reason = not m or m.state == "complete", m and m.reason
        local stats = api.rating.live() or {}
        local targets = m and m.targets or {}
        local down = 0
        for _, target in ipairs(targets) do
            if target.dead then down = down + 1 end
        end
        if reason then
            local key = reason:match("([^/]+)$")
            reason = REASONS[key and key:lower() or ""] or not reason:find("/", 1, true) and reason or nil
        end
        return {
            complete = complete, reason = reason, title = opts.title or info.title, text = opts.text,
            rating = stats.rating or "N/A", time = mission.game_time(), stats = stats, targets = #targets, targets_killed = down,
            objectives = mission.objectives(m), mission = m,
        }
    end

    -- The game's own screens ---------------------------------------------------

    local BRIEFING = "OBM/MissionObjectives/"
    local NEWS = "NewsPaper/Statistics/MissionData/"

    local function text(key, value)
        front.text(key, value and tostring(value) or nil)
    end

    -- The pages of a briefing. One can be its text alone.
    local function pagesOf(briefing)
        if type(briefing) == "string" then briefing = { briefing } end
        if type(briefing) ~= "table" then return {} end
        local pages = {}
        for i, page in ipairs(briefing.pages or briefing) do
            pages[i] = type(page) == "string" and { text = page } or page
            assert(type(pages[i]) == "table", "expected a briefing page")
        end
        return pages
    end

    -- The page that has somebody's name for a title.
    local function pageOn(pages, name)
        name = " " .. name:lower():gsub("%W+", " ") .. " "
        for _, page in ipairs(pages) do
            local title = " " .. tostring(page.title or ""):lower():gsub("%W+", " ") .. " "
            if page.text and title:find(name, 1, true) then return page end
        end
    end

    -- What the menus and the briefing say: before the level loads, and once more
    -- when it has.
    local function say(m, info)
        local def = m.def
        local pages = pagesOf(def.briefing)
        local briefing = type(def.briefing) == "table" and def.briefing or {}
        text("AllLevels/Interface/LevelNames/OBM", briefing.title or info.title)
        text("OBM/Name", briefing.title or info.title)
        for n = 1, 6 do
            for _, field in ipairs({ "Type", "Objective", "ObjectiveDetail", "WhoOrWhat", "Height", "Weight", "Hair", "Age" }) do
                text(BRIEFING .. n .. "/" .. field, nil)
            end
            front.reward(n, 0)
            front.picture(n .. "Picture", nil)
        end
        for _, goal in ipairs(missionOutline(m)) do
            local n, about = goal.number, goal.about
            if n >= 1 and n <= 6 then
                local base = BRIEFING .. n .. "/"
                local target = goal.kind == "target"
                local who = about.who or target and readable(about.name or about.actor) or nil
                -- A level written for pages alone tells of its targets there.
                local page = target and who and not about.detail and pageOn(pages, who) or {}
                text(base .. "Type", KINDS[goal.kind] or error("unknown kind of objective: " .. tostring(goal.kind), 0))
                text(base .. "Objective", goal.text or "Objective " .. n)
                text(base .. "ObjectiveDetail", about.detail or page.text or (goal.text or "Objective " .. n) .. ".")
                text(base .. "WhoOrWhat", who)
                text(base .. "Height", about.height)
                text(base .. "Weight", about.weight)
                text(base .. "Hair", about.hair)
                text(base .. "Age", about.age)
                -- What the campaign pays for a target.
                front.reward(n, about.reward or target and 200000 or 0)
                local photo = about.photo or page.image
                if photo then front.picture(n .. "Picture", photo) end
            end
        end
        for n = 1, 8 do text(BRIEFING .. "Hints/Hint" .. n, briefing.intel and briefing.intel[n]) end
        -- Eleven parts at most: what is more goes on in the last one.
        local parts, voices = {}, {}
        for _, page in ipairs(pages) do
            if page.text then
                local said = page.text:gsub("%s*\r?\n%s*", " ")
                if #parts < 11 then
                    parts[#parts + 1] = said
                else
                    parts[11] = parts[11] .. " " .. said
                end
            end
            if page.voice then voices[#voices + 1] = page.voice end
        end
        if #parts == 0 and (info.briefing or "") ~= "" then parts[1] = info.briefing end
        for i = 1, 11 do text(("OBM/MissionBriefing/OBM_MB_%02dD"):format(i), parts[i]) end
        for i = 1, 32 do front.voice(i, voices[i]) end
    end

    -- The facts that the game's own story is written from, by the names a
    -- level's recipe has for them too.
    local FACTS = {
        city = "City", date = "Date", hospital = "Hospital", location = "LocationName", location_prefix = "LocationNamePrefix",
        police = "PoliceDepartment", police_article = "PoliceDepartmentArticle", time_of_murder = "TimeOfMurder",
        innocent = "InnocentType", innocents = "InnocentTypePlural", police_chief_comment = "PoliceChiefComment",
        policeman = "PoliceType", policemen = "PoliceTypePlural",
        target1_name = "Target1Name", target1_short = "Target1NameShort", target1_title = "Target1Title",
        target1_background = "Target1Background",
        target2_name = "Target2Name", target2_short = "Target2NameShort", target2_title = "Target2Title",
    }
    -- The other stories on the page: the game's own that have nothing to do with
    -- a mission, and how many parts they have.
    local COLUMNS = {
        Story = { "M11/FillerLongB", 5 }, FillerShortA = { "M0/FillerShortA", 7 },
        FillerLongA = { "M11/FillerLongA", 10 }, FillerLongB = { "M0/FillerLongB_Old", 6 },
    }

    -- Paragraphs in the newspaper's own markup.
    local function paragraphs(story)
        local out = {}
        for part in (story .. "\n\n"):gmatch("(.-)\r?\n%s*\r?\n") do
            local line = part:gsub("%s*\r?\n%s*", " ")
            if line:find("%S") then out[#out + 1] = "<tab>" .. line end
        end
        return table.concat(out, "<br>\n")
    end

    -- The front page's main story, laid out as the game's own is.
    local function story(paper)
        local out = {
            "<color c4000000>\n<width 580><justify center>\n",
            "{set Stealth = Noise}{set Aggression = Violence}\n",
            "<linespacing 15><kerning -10><font 2><caps all>\n",
            "{if SpecialRating equal 0}{locale}NewsPaper/Statistics/Rating/{Aggression}x{Stealth}{endlocale}",
            "{else}{locale}NewsPaper/Statistics/Rating/SpecialRating{SpecialRating}{endlocale}{endif}<br>\n",
            "</font></kerning></linespacing>\n",
            "<kerning -40><linespacing -20><font 1>", paper.headline or "", paper.subhead and "<linespacing -36><br></linespacing>" or "<br>", "</caps></kerning></linespacing>\n",
        }
        if paper.subhead then
            out[#out + 1] = "<linespacing -45><kerning -10><font 2>" .. paper.subhead .. "<br></font></kerning></linespacing>\n"
        end
        out[#out + 1] = "<linespacing -60><br>\n"
        -- The game shows the police's sketch of a man who is well known.
        local image = '<img src="%s" align="right" border="0,0,80,-32">'
        if paper.image then
            out[#out + 1] = image:format("TargetPic")
        else
            out[#out + 1] = "{if TotalNotoriety less 10}" .. image:format("TargetPic") .. "{endif}"
            for i = 1, 10 do
                out[#out + 1] = ("{if TotalNotoriety more %d%s}"):format(i * 10 - 1, i < 10 and " and TotalNotoriety less " .. i * 10 + 10 or "")
                    .. image:format("PoliceSketch_" .. i) .. "{endif}"
            end
        end
        out[#out + 1] = "</font></linespacing></justify></width>\n"
        out[#out + 1] = "<width 198><autocolumn 760><gutter 20><justify fill>\n<linespacing -9><kerning -4><tabsize 14>\n"
        if paper.city or paper.date then
            out[#out + 1] = "<br><font 4>" .. table.concat({ paper.city, paper.date }, ",<br>") .. "<br></font>\n"
        end
        out[#out + 1] = "<font 3>\n" .. paragraphs(paper.text or "")
        return table.concat(out)
    end

    -- A story in one of the page's other columns.
    local function column(name, article)
        local headline, byline, body = article and article.headline, article and article.byline
        if article then
            body = paragraphs(article.text or "")
        else
            local parts = {}
            local function part(n)
                return ("{locale}NewsPaper/Articles_%s/%03d{endlocale}"):format(COLUMNS[name][1], n)
            end
            for n = 3, COLUMNS[name][2] do parts[#parts + 1] = "<tab>" .. part(n) end
            headline, byline, body = part(1), part(2), table.concat(parts, "<br>\n")
        end
        local wide = name == "Story"
        return table.concat({
            "<color c4000000>\n<width ", wide and "580" or "248", "><font 2><caps word>", headline or "", "</caps><br></font></width>\n",
            wide and "<width 280><gutter 20><autocolumn 300>" or "<width 248>",
            "<justify fill><linespacing -9><kerning -4><tabsize 14>\n",
            byline and "<font 4>" .. byline .. "<br></font>\n" or "", "<font 3>\n", body,
        })
    end

    local function news(m, info, result)
        local def = m.def
        local results = def.results or {}
        local paper = results.newspaper
        if type(paper) == "function" then paper = paper(result) or false end
        front.newspaper(paper ~= false)
        paper = paper or {}
        assert(type(paper) == "table", "expected a newspaper")
        local facts, victims = {}, {}
        for _, goal in ipairs(missionOutline(m)) do
            if goal.kind == "target" then victims[#victims + 1] = goal.about end
        end
        for i = 1, math.min(2, #victims) do
            local victim = victims[i]
            local name = victim.who or readable(victim.name or victim.actor)
            facts["target" .. i .. "_name"], facts["target" .. i .. "_short"] = name, victim.short or name
            facts["target" .. i .. "_title"] = victim.title
        end
        local defaults = {
            city = info.title, date = "Yesterday", hospital = "the local hospital", location = info.title, location_prefix = "at",
            police = "local police", police_article = "the local police", time_of_murder = "yesterday", innocent = "bystander",
            innocents = "bystanders", policeman = "police officer", policemen = "police officers",
            police_chief_comment = "", target1_background = "", target1_name = "the victim", target1_short = "the victim", target1_title = "local resident",
            target2_name = "the second victim", target2_short = "the second victim", target2_title = "associate",
        }
        local said = {}
        for name, key in pairs(FACTS) do
            local value = paper.facts and paper.facts[name] or facts[name] or paper[name] or defaults[name]
            if name == "target1_background" then
                for i, part in ipairs({ "A", "B", "C", "D", "E", "F" }) do text(NEWS .. key .. "/0" .. part, list(value)[i] or "") end
            else
                text(NEWS .. key .. "/0", value)
                said[key] = value
            end
        end
        -- Some languages have more forms of these.
        for to, from in pairs({
            Target1NameShortArticle = "Target1NameShort", Target2NameShortArticle = "Target2NameShort",
            PoliceTypeGender = "PoliceType", PoliceTypeGenetiv = "PoliceType",
        }) do
            text(NEWS .. to .. "/0", said[from])
        end
        text(NEWS .. "NumberOfTargets/0", ("{set TargetsOnMission = %d}"):format(math.max(1, math.min(2, #victims))))
        text(NEWS .. "NumberOfTargets/0_xtra", ("{set ExtraTargets = %d}"):format(math.max(0, #victims - 2)))
        text("NewsPaper/Texts/NewsPaperTextStats", (paper.headline or paper.text) and story(paper) or nil)
        for name in pairs(COLUMNS) do
            text("NewsPaper/Texts/NewsPaperText" .. name, column(name, paper.articles and paper.articles[name]))
        end
        text("OBM/Paper/Name", paper.name or "The Daily Record")
        text("OBM/Paper/Date", paper.date or "")
        text("OBM/Paper/Price", paper.price or "")
        front.picture("Paper", paper.page)
        local photo = paper.image or victims[1] and victims[1].photo
        front.picture("TargetPic", photo)
        text(NEWS .. "Target1PictureText/13", paper.caption or photo and not paper.image and facts.target1_name or "")
    end

    -- The game's screens cannot call back when they close, and a mission that
    -- wants the drawn ones says so.
    local function uses(m)
        local briefing, results = m.def.briefing, m.def.results
        local drawn = type(briefing) == "table" and briefing.native == false
        local own = results == false or type(results) == "table" and (results.native == false or results.on_close)
        front.use(briefing ~= false and not drawn, not own)
    end

    if front then
        front.builder(api, function(m, stage)
            local info = api.level.info() or { title = "Mission" }
            if stage == "results" then
                if m.state ~= "complete" then return end
                local results = m.def.results or {}
                news(m, info, missionResult(m, results, info))
            else
                say(m, info)
                if stage == "briefing" then
                    uses(m)
                    front.picture("Backdrop", type(m.def.results) == "table" and m.def.results.image or nil)
                end
            end
        end)
    end
end
