-- The hand-written part of the level. The doors, patrols and objectives come
-- from scene.py; the level table finds them by the names they have there.
local M = { visits = 0 }

function M.start(level)
  M.level = level

  level.define({
    briefing = {
      title = "Night Shift",
      place = "A yard behind the docks, 21:40",
      pages = {
        {
          text = "The manager keeps a second set of books, and somebody would like them to stay closed.\n\n"
            .. "One guard walks the yard. He carries a pistol and is in no hurry.",
          camera = { from = { 60, 240, -640 }, to = { 160, 200, -560 }, at = { 420, 90, 0 }, seconds = 9 },
        },
        {
          title = "The Office",
          text = "The door is the only way in. The window next to it is thin glass, and he likes to look out of it "
            .. "when he hears something.",
          camera = { from = { 560, 230, 60 }, to = { 520, 230, 120 }, at = { 420, 90, 440 }, seconds = 9 },
        },
      },
    },
    results = {
      newspaper = function(result)
        return {
          name = "The Harbor Post",
          date = "Wednesday",
          price = "50 cents",
          headline = result.stats.witnesses == 0 and "Manager found dead at his desk" or "Gunman sought after office killing",
          subhead = "Police find two sets of books",
          text = "The manager of a small freight company was found dead in his office last night. "
            .. "A night guard told this paper that he had heard nothing.\n\n"
            .. "Detectives took away several boxes of papers. The company's owners declined to comment, "
            .. "and by noon their telephone had been cut off.",
        }
      end,
    },
  })

  -- Saves keep the doors, routines and objectives. What this file counts, it
  -- has to keep itself.
  level.keep("visits", function() return M.visits end, function(visits) M.visits = visits end)

  -- Whoever opens the door is heard inside.
  level.on_use("Office_Door", function(_, _, action)
    if action ~= "open" or M.visits > 0 then return end
    M.visits = M.visits + 1
    obm.dialogue.say("Manager", "Is somebody there?", "", 3)
    level.routine("Manager", {
      { kind = "visit", x = 410, y = 0, z = 60, yaw = 180, radius = 60, seconds = 6 },
      { kind = "visit", x = 410, y = 0, z = 450, yaw = 0, radius = 60, seconds = 1 },
    })
  end)
end

return M
