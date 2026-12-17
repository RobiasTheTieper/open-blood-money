-- Held by the runtime. Scene changes and environment shutdown use the same path.
return function(closing)
    if journal then
        local entries = journal
        journal = nil
        if closing ~= "commit" then rollback(entries) end
    end
    if closing == "commit" then return end
    for i = #cleanup, 1, -1 do
        local ok, err = pcall(cleanup[i], closing)
        if not ok then logError(tostring(err)) end
    end
    epoch, tags, localCache, shared.frame = epoch + 1, {}, {}, nil
end
