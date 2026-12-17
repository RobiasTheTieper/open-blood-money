-- Convert a Lua declaration into JSON without depending on the in-game VM.
local function quote(s)
    return '"' .. s:gsub('[%z\1-\31\\"]', function(c)
        return ("\\u%04x"):format(c:byte())
    end) .. '"'
end
local function encode(value)
    if type(value) == "string" then return quote(value) end
    if type(value) == "boolean" then return tostring(value) end
    if type(value) == "number" then
        assert(math.abs(value) < math.huge, "expected finite value")
        return tostring(value)
    end
    assert(type(value) == "table", "unsupported setting value")
    local entries = {}
    if #value > 0 or not next(value) then
        for k in pairs(value) do
            assert(math.type(k) == "integer" and k > 0 and k <= #value, "expected dense list")
        end
        for i = 1, #value do
            entries[i] = encode(value[i])
        end
        return "[" .. table.concat(entries, ",") .. "]"
    end
    for key, v in pairs(value) do
        assert(type(key) == "string", "expected string key")
        entries[#entries + 1] = quote(key) .. ":" .. encode(v)
    end
    table.sort(entries)
    return "{" .. table.concat(entries, ",") .. "}"
end
local declarations = assert(loadfile(arg[1], "t", {}))()
print(encode(declarations))
