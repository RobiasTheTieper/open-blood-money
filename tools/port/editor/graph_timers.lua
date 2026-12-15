-- Suspend only the event chain. Simulation time stops in the pause menu.
local editorTasks = {}
local function advanceTask(m, thread)
    if m.ended then return end
    local ok, delay = coroutine.resume(thread)
    if not ok then obm.warn(tostring(delay)) return end
    if coroutine.status(thread) ~= "dead" then
        editorTasks[#editorTasks+1] = {m=m, thread=thread, left=delay}
    end
end
obm.on("frame",function(dt)
    if dt <= 0 or obm.scene.menu_open() then return end
    for i=#editorTasks,1,-1 do
        local task = editorTasks[i]
        task.left = task.left-dt
        if task.left <= 0 or task.m.ended then
            table.remove(editorTasks,i)
            advanceTask(task.m,task.thread)
        end
    end
end)
obm.on("scene_unload",function() editorTasks={} end)
