do
    local write, delete = storage.write, storage.delete
    local changes = {}
    local function changed(key)
        changes[key] = {}
    end
    function obm.storage.write(key, value, compress)
        local ok, err = write(key, value, compress)
        if ok then changed(key) end
        return ok, err
    end
    function obm.storage.delete(key)
        local ok, err = delete(key)
        if ok then changed(key) end
        return ok, err
    end

    local Document = {}
    Document.__index = Document
    local function keyFor(doc)
        if doc.scope == "mod" then return doc.key end
        if doc.scope == "save" then return "save:" .. doc.key end
        local profile, campaign = api.save.scope()
        if not profile then return nil, "no profile" end
        local id = profile
        if doc.scope == "campaign" then
            if not campaign or campaign == "" then return nil, "no campaign" end
            id = profile .. "\0" .. campaign
        end
        local hash = 5381
        for i = 1, #id do
            hash = hash * 33 ~ id:byte(i)
        end
        return string.format("%s-%016x-%s", doc.scope, hash, doc.key)
    end
    local function read(doc, key, backup)
        if doc.scope ~= "save" then return storage.read(key, backup) end
        if backup then return nil, "use the save slot to restore" end
        local data = api.save.get_data()
        if data == nil then return nil, "missing" end
        if type(data) ~= "table" then return nil, "expected object save data" end
        if data[key] == nil then return nil, "missing" end
        return data[key]
    end
    function Document:read(backup)
        local key, err = keyFor(self)
        if not key then return nil, err end
        local value, reason = read(self, key, backup)
        if reason == "missing" and not backup then
            value = self.default
            if type(value) == "table" then value = copy(value) end
        end
        return value, reason
    end
    function Document:write(value)
        local key, err = keyFor(self)
        if not key then return false, err end
        if self.scope ~= "save" then return storage.write(key, value, self.compress) end
        local data = api.save.get_data()
        if data == nil then data = {} end
        if type(data) ~= "table" then return false, "expected object save data" end
        data[key] = value
        api.save.set_data(data)
        changed(key)
        return true
    end
    function Document:delete()
        if self.scope == "save" then return self:write(nil) end
        local key, err = keyFor(self)
        if not key then return false, err end
        return storage.delete(key)
    end
    function Document:update(transform)
        assert(type(transform) == "function", "expected an update function")
        local key, err = keyFor(self)
        if not key then return false, err end
        local value, status = self:read()
        if status and status ~= "missing" and status ~= "recovered" then return false, status end
        local before, marker, scene = type(value) == "table" and copy(value) or value, changes[key], epoch
        local ok, nextValue = pcall(transform, value)
        if not ok then return false, nextValue end
        if nextValue == nil then return false, "cancelled" end
        -- A transform can yield, load another slot, or update the same key recursively.
        local current, reason = self:read()
        if
            key ~= keyFor(self)
            or changes[key] ~= marker
            or scene ~= epoch
            or reason ~= status
            or not equal(before, current)
        then
            return false, "conflict"
        end
        local valid, saved, why = pcall(self.write, self, nextValue)
        if not valid then return false, saved end
        if not saved then return false, why or "write failed" end
        return true, nextValue
    end
    function Document:restore(backup)
        local value, reason = self:read(backup or 1)
        if reason then return false, reason end
        return self:write(value)
    end
    function obm.storage.open(key, opts)
        opts = opts or {}
        local scope = opts.scope or "mod"
        assert(
            scope == "mod" or scope == "profile" or scope == "campaign" or scope == "save",
            "unknown storage scope"
        )
        assert(type(key) == "string" and #key > 0, "expected a storage key")
        local doc =
            setmetatable({ key = key, scope = scope, compress = opts.compress, default = opts.default }, Document)
        if opts.normalize then
            local ok, err = doc:update(opts.normalize)
            if not ok then return nil, err end
        end
        return doc
    end
    function obm.storage.update(key, transform, default)
        return storage.open(key, { default = default }):update(transform)
    end
end
