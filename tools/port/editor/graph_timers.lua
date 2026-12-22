-- Event chains that wait. Only the chain is held up, and simulation time stops
-- in the pause menu. A chain's place is plain data in the mission's data, which
-- saves keep: a loaded chain runs again from the top and skips what it did.
local editorChains, chainMission = {}, nil
local chainThreads = setmetatable({}, {__mode="k"})
local Chain = {}
Chain.__index = Chain

-- True when the next step still has to run.
function Chain:step()
    self.at = self.at + 1
    return self.at > self.done
end

-- A test is made once, so the steps after it are the same the second time.
function Chain:test(value)
    self.asked = self.asked + 1
    if self.answers[self.asked] == nil then self.answers[self.asked] = value and true or false end
    return self.answers[self.asked]
end

function Chain:wait(seconds)
    if self:step() then coroutine.yield(seconds) end
end

-- Runs to the next wait. False at the end of the chain.
local function runChain(m, task)
    local thread = chainThreads[task]
    local ok, delay = coroutine.resume(thread, m, task)
    if not ok then obm.warn(tostring(delay)) end
    if coroutine.status(thread) == "dead" then return false end
    task.left = delay
    return true
end

local function addChain(m, task)
    setmetatable(task, Chain)
    chainThreads[task] = coroutine.create(editorChains[task.chain])
    if runChain(m, task) then
        m.data.tasks[#m.data.tasks+1] = task
        return true
    end
end

local function startChain(m, chain)
    addChain(m, {chain=chain, at=0, done=0, asked=0, answers={}})
end

local function resumeChains(m)
    local kept = m.data.tasks or {}
    chainMission, m.data.tasks = m, {}
    for _, task in ipairs(kept) do
        if editorChains[task.chain] then
            local left = task.left
            task.done, task.at, task.asked = task.at-1, 0, 0
            if addChain(m, task) then task.left = left end
        end
    end
end

obm.on("frame",function(dt)
    local m = chainMission
    if not m or dt <= 0 or obm.scene.menu_open() then return end
    local tasks = m.data.tasks
    for i=#tasks,1,-1 do
        local task = tasks[i]
        task.left = task.left-dt
        if m.ended or task.left <= 0 and not runChain(m,task) then table.remove(tasks,i) end
    end
end)
obm.on("scene_unload",function() chainMission=nil end)
