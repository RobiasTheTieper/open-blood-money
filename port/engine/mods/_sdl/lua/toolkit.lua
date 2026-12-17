do
    function obm.imports.get(id)
        local names = api.imports.names(id)
        if not names then return nil, "provider unavailable" end
        local proxy = {}
        for _, name in ipairs(names) do
            proxy[name] = function(...)
                return api.imports.call(id, name, ...)
            end
        end
        return proxy
    end
    obm.commands = {}
    local function commands()
        local result = {}
        for _, mod in ipairs(api.mods.list()) do
            if mod.active and not mod.failed then
                for _, name in ipairs(api.imports.names(mod.id) or {}) do
                    local command = name:match("^command/(.+)$")
                    if command then result[command] = mod.id end
                end
            end
        end
        return result
    end
    function obm.commands.register(name, fn)
        assert(identifier(name):match("^[%w_%.%-]+$"), "invalid command")
        local provider = commands()[name]
        assert(not provider or provider == owner, "command already registered")
        api.exports.register("command/" .. name, fn)
    end
    function obm.commands.run(line)
        local name, tail = line:match("^%s*/?([^%s]+)%s*(.*)$")
        local provider = commands()[name]
        if not provider then return nil, "unknown command" end
        return api.imports.call(provider, "command/" .. name, tail)
    end
    function obm.commands.complete(prefix)
        local out = {}
        if prefix:sub(1, 1) == "/" then
            for name in pairs(commands()) do
                local text = "/" .. name
                if text:sub(1, #prefix) == prefix then out[#out + 1] = text end
            end
        else
            local path = prefix:match("^([%w_%.]*%.)") or ""
            local node = { obm = api }
            for part in path:gmatch("[%w_]+") do
                node = type(node) == "table" and node[part]
            end
            if type(node) == "table" then
                for k, v in pairs(node) do
                    if type(k) == "string" and (path .. k):sub(1, #prefix) == prefix then
                        out[#out + 1] = path
                            .. k
                            .. (type(v) == "function" and "(" or type(v) == "table" and "." or "")
                    end
                end
            end
        end
        table.sort(out)
        return out
    end
    local list = api.files.list
    function obm.files.list(dir, mod)
        local result = list(dir, mod)
        table.sort(result)
        return result
    end
    function obm.files.json(path, mod)
        local bytes, err = api.files.read(path, mod)
        if not bytes then return nil, err end
        return api.json.decode(bytes)
    end
    local assets = {}
    obm.assets = {}
    function obm.assets.preload(path, kind)
        kind = kind or (path:match("%.png$") and "image" or path:match("%.json$") and "json" or "bytes")
        local read = assert(
            ({ image = api.hud.load_image, json = api.files.json, bytes = api.files.read })[kind],
            "unknown asset type"
        )
        local key = kind .. ":" .. path
        if assets[key] == nil then
            local value, err = read(path)
            if value == nil then return nil, err or "asset unavailable" end
            assets[key] = value
        end
        return assets[key]
    end
    function obm.assets.unload(path)
        for _, kind in ipairs({ "image", "json", "bytes" }) do
            local key = kind .. ":" .. path
            if kind == "image" and assets[key] and not api.hud.unload_image(assets[key].id) then
                return false, "release images outside draw callbacks"
            end
            assets[key] = nil
        end
        return true
    end
end

do
    local locale = api.locale
    local translations, language = {}, nil
    local current = locale.language
    function obm.locale.language()
        return language or current()
    end
    function obm.locale.register(code, messages)
        local dict = translations[code] or {}
        for k, v in pairs(messages) do
            dict[k] = v
        end
        translations[code] = dict
    end
    function obm.locale.format(key, values)
        local dict = translations[locale.language()] or {}
        local text = dict[key] or (translations.en or {})[key] or locale.get(key) or key
        return (
            text:gsub("{([%w_]+)}", function(k)
                if values and values[k] ~= nil then return tostring(values[k]) end
            end)
        )
    end
    function obm.locale.select(code)
        local before = locale.language()
        language = code
        if locale.language() ~= before then
            api.events.emit("locale.changed", { language = locale.language(), previous = before, mod = owner })
        end
    end

    local Random = {}
    Random.__index = Random
    function obm.random(seed)
        assert(math.type(seed) == "integer", "expected an integer seed")
        return setmetatable({ state = seed }, Random)
    end
    function Random:next()
        -- SplitMix64. Lua integer arithmetic wraps, shifts are logical.
        self.state = self.state + 0x9e3779b97f4a7c15
        local z = self.state
        z = (z ~ (z >> 30)) * 0xbf58476d1ce4e5b9
        z = (z ~ (z >> 27)) * 0x94d049bb133111eb
        return ((z ~ (z >> 31)) >> 11) * 0x1p-53
    end
    function Random:integer(low, high)
        assert(math.type(low) == "integer" and math.type(high) == "integer" and high >= low, "invalid bounds")
        local width = high - low + 1
        assert(width > 0 and width <= 0x100000000, "range too large")
        local limit = 0x100000000 - 0x100000000 % width
        local n
        repeat
            n = math.floor(self:next() * 0x100000000)
        until n < limit
        return low + n % width
    end
    function Random:shuffle(list)
        for i = #list, 2, -1 do
            local j = self:integer(1, i)
            list[i], list[j] = list[j], list[i]
        end
        return list
    end
end
