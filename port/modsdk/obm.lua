---@meta obm
-- The annotations are the API source. Run tools/port/lua_api.py after editing them
-- to regenerate the signatures, event registry and Markdown function index.

---An object reference (`ZGEOM` ref). `0` is no object.
---@alias obm.Ref integer

---A colour as `0xRRGGBB`, such as `0xc81822`.
---@alias obm.Rgb integer

---@alias obm.ItemClass
---| "fiber_wire"
---| "poison"
---| "sedative"
---| "explosive"
---| "detonator"
---| "pistol"
---| "smg"
---| "shotgun"
---| "rifle"
---| "sniper"
---| "melee"
---| "lockpick"
---| "key"
---| "ammo"
---| "equipment"
---| "coin"
---| "food"
---| "container"
---| "mission"
---| "other"
---| "none"

---@alias obm.ActorRole "target"|"optional_target"|"guard"|"police"|"vip"|"civilian"|"other"

---@alias obm.Species "human"|"dog"|"rat"|"corpse"|"wheelchair"|"other"

---@alias obm.SuspicionLevel "neutral"|"interesting"|"strange"|"suspicious"|"threatening"|"dangerous"

---@alias obm.MapIconKind "person"|"dead"|"target"|"point_of_interest"|"exit"|"stairs"|"stairs_up"|"stairs_down"|"ladder"|"elevator"|"sewer"|"power_switch"|"vehicle"|"helicopter"|"pickup"|"guard_quarters"|"ica"|"animal"|"dead_animal"

---@alias obm.MapIconRole "guard"|"police"|"civilian"|"vip"|"target"|"optional_target"|""

---@alias obm.DoorAction "open"|"close"|"lock"|"unlock"

---@alias obm.KillCause obm.ItemClass|"accident"|"unknown"

---@alias obm.HudElement "health"|"weapon"|"compass"|"crosshair"|"info"|"actions"|"rating"|"all"

---@alias obm.HudIcon "point_of_interest"|"exit"|"target"|"person"|"hitman"|"alert"|"trespass"|"health"

---@alias obm.ShaderPreset "thermal"|"nightvision"|"nvg"|"sincity"|"crt"|"sonar"|"comic"

---@alias obm.Weather "rain"|"snow"|"ash"|"none"

---@alias obm.PadAxis "leftx"|"lefty"|"rightx"|"righty"|"lefttrigger"|"righttrigger"

---@alias obm.TextKind "info"|"warning"|"subtitle"

---@alias obm.ScriptValue integer|number|string

---@class obm.Player
---@field ref obm.Ref
---@field x number
---@field y number
---@field z number
---@field fx number Ground direction 47 faces (unit vector, x part).
---@field fz number Ground direction 47 faces (unit vector, z part).
---@field alive boolean
---@field health number Hitpoints.
---@field health_frac number The health bar as drawn, 0 to 1.
---@field tension number The suspicion meter as drawn, 0 to 100.
---@field tension_level integer The highest interest level a watching actor holds, 0 to 5.
---@field suspicion_level obm.SuspicionLevel The name of `tension_level`.
---@field trespassing boolean In a restricted area.
---@field recorded boolean Security footage of the player still exists.
---@field weapon string The right-hand item's template name, or `""`.
---@field weapon_detectable boolean Whether the right-hand weapon is detectable in a search.
---@field weapon_disallowed boolean Whether guards who see the weapon in hand (the fibre wire included) would take 47 as armed: his outfit allows no weapons.
---@field firearm boolean Whether the drawn weapon can fire projectiles.
---@field ammo_mag integer Rounds in the drawn firearm's magazine.
---@field ammo_reserve integer Rounds carried for it besides.
---@field ammo_capacity integer A full magazine of the drawn firearm, or 0.
---@field suit_only boolean False once a disguise was used.
---@field outfit string The outfit 47 wears (`HitmanTemplate` for his suit).
---@field money integer
---@field difficulty integer The profile's difficulty level.
---@field room string The room 47 is in, or `""`.

---@class obm.Actor
---@field ref obm.Ref
---@field name string
---@field x number
---@field y number
---@field z number
---@field alive boolean
---@field dead boolean
---@field sedated boolean
---@field health number
---@field role obm.ActorRole
---@field species obm.Species
---@field room string The current room's name, or `""`.
---@field outfit string The outfit worn, `""` for ordinary clothes 47 cannot take.
---@field weapon string The gun's template, or `""`.
---@field weapon_class obm.ItemClass|""

---@class obm.MapIcon
---@field type_id integer Resolved CMapObject icon type, in map draw order.
---@field kind obm.MapIconKind
---@field role obm.MapIconRole
---@field ref obm.Ref The icon's object, or the person carrying an item the map marks.
---@field x number
---@field y number
---@field z number
---@field fx number
---@field fz number

---@class obm.InventoryItem
---@field remaining? integer
---@field ref obm.Ref
---@field name string
---@field template string
---@field type integer The game's item type number.
---@field class obm.ItemClass

---@class obm.ActorItem: obm.InventoryItem
---@field weapon boolean The person's own gun.

---@class obm.MusicState
---@field track string
---@field id integer
---@field mode "location"|"action"|"event"|"idle"
---@field playing boolean
---@field action boolean Whether the action music may start.

---@alias obm.MapIconKindName "guard"|"police"|"civilian"|"vip"|"target"|"optional_target"|"animal"|"dead_guard"|"dead_police"|"dead_civilian"|"dead_vip"|"dead_target"|"dead_optional_target"|"dead_animal"|"point_of_interest"|"exit"|"stairs"|"stairs_up"|"stairs_down"|"ladder"|"elevator"|"sewer"|"power_switch"|"vehicle"|"helicopter"|"pickup"|"guard_quarters"|"ica"

---@class obm.AnimOptions
---@field upper_body? boolean Only animations made for the upper body.
---@field loop? boolean
---@field mirror? boolean
---@field speed? number 1 is normal.
---@field from? number First frame.
---@field to? number Last frame.
---@field anchor? boolean Preserve floor height during a locked animation.
---@field lock? boolean Hold the person in place and pause their script until `obm.ai.release`.

---@class obm.PatrolOptions
---@field pathfind? boolean Walk to each point with the pathfinder.
---@field run? boolean With `pathfind`, run.

---@class obm.Item: obm.InventoryItem
---@field x number
---@field y number
---@field z number
---@field is_weapon boolean
---@field owned boolean
---@field state integer

---@class obm.ItemTemplate
---@field ref obm.Ref
---@field name string
---@field type integer
---@field class obm.ItemClass
---@field is_weapon boolean

---@class obm.Outfit
---@field ref obm.Ref
---@field name string
---@field group integer The disguise group; guards of one group recognise each other.
---@field quality integer The dress quality, 4 for 47's suit.
---@field suit boolean True for 47's suit.

---@class obm.NearbyGeom
---@field name string
---@field dist number
---@field x number
---@field y number
---@field z number

---@alias obm.Surface "default"|"fabric"|"stone"|"snow"|"wood"|"flesh"|"water"|"car"|"concrete"|"asphalt"|"soil"|"glass"|"grass"|"metal"|"plastic"|"plaster"|"cardboard"|"gravel"|"ceramic"

---@class obm.RaycastHit
---@field hit true
---@field x number
---@field y number
---@field z number
---@field nx number
---@field ny number
---@field nz number
---@field dist number
---@field ref obm.Ref 0 for a prop.
---@field name string `"prop:<id>"` for a prop.
---@field is_actor boolean
---@field surface? obm.Surface What the geometry is made of, nil for an actor or a prop.

---@class obm.Door
---@field ref obm.Ref
---@field name string
---@field x number
---@field y number
---@field z number
---@field locked boolean
---@field open boolean
---@field openness number Signed swing fraction between -1 and 1.

---@class obm.SecurityCamera
---@field ref obm.Ref
---@field name string
---@field x number
---@field y number
---@field z number
---@field online boolean
---@field range number How far it sees, in metres (100 units each).

---@class obm.Kill
---@field cause obm.KillCause
---@field weapon string The weapon's template name, or `""`.
---@field weapon_class obm.ItemClass|""
---@field accident boolean The game counts the death as an accident.
---@field by_47 boolean 47 caused it (his weapon, or an accident).
---@field headshot boolean
---@field disguise string The outfit 47 wore at that moment.
---@field disguise_suit boolean Whether that outfit was his own suit.

---@class obm.LevelInfo
---@field id string
---@field title string
---@field base_scene? string Campaign scene for a remix.
---@field world? string Standalone world asset.
---@field briefing string
---@field mod_id string
---@field mission string The level's mission file, or `""`.

---@class obm.RatingReason
---@field name string
---@field count integer

---@class obm.Rating
---@field rating string The current rating's name, or `"N/A"`.
---@field silent_assassin boolean
---@field suit_lost boolean
---@field targets_killed integer
---@field enemies_killed integer
---@field innocents_killed integer
---@field police_killed integer
---@field accident_kills integer
---@field fiberwire_kills integer
---@field witnesses integer
---@field bodies_found integer
---@field target_bodies_found integer
---@field sedated_bodies_found integer
---@field caught_on_tape integer
---@field cover_blown integer
---@field alarms integer
---@field disguises_used integer
---@field shots_fired integer
---@field notoriety integer
---@field enemies_wounded integer
---@field enemies_sedated integer
---@field police_wounded integer
---@field innocents_wounded integer
---@field targets_wounded integer
---@field frisk_failed integer
---@field items_left integer Custom weapons left on the level.
---@field suit_left boolean 47's own suit is not the one he wears.
---@field headshots integer
---@field bodies_hidden integer
---@field reasons obm.RatingReason[] What is costing the rating.

---Values are in the units of the game's `DifficultySettings.xml`.
---@class obm.DifficultyPatch
---@field hitman_hp? integer
---@field guard_hp? integer
---@field civilian_hp? integer
---@field target_hp? integer
---@field accuracy_modifier? number
---@field rof_multiplier? number
---@field aim_speed? number
---@field relaxed_vision_range? number
---@field alert_vision_range? number
---@field relaxed_fov? number
---@field alert_fov? number
---@field shot_hearing_range? number
---@field scream_hearing_range? number
---@field footsteps_behind_range? number
---@field run_suspicious_range? number
---@field see_through_disguise_distance? number
---@field see_through_disguise_speed? number
---@field stand_down_time? number
---@field lockpick_time_multiplier? number
---@field money_multiplier? number
---@field headshots_against_hitman? boolean

---@class obm.Difficulty
---@field level integer
---@field hitman_hp integer
---@field guard_hp integer
---@field civilian_hp integer
---@field target_hp integer
---@field accuracy_modifier number
---@field rof_multiplier number
---@field aim_speed number
---@field relaxed_vision_range number
---@field alert_vision_range number
---@field relaxed_fov number
---@field alert_fov number
---@field shot_hearing_range number
---@field scream_hearing_range number
---@field footsteps_behind_range number
---@field run_suspicious_range number
---@field see_through_disguise_distance number
---@field see_through_disguise_speed number
---@field stand_down_time number
---@field lockpick_time_multiplier number
---@field money_multiplier number
---@field headshots_against_hitman boolean

---@class obm.WeaponTemplate
---@field ref obm.Ref
---@field name string
---@field damage number
---@field impact number
---@field spread number
---@field shot_time number
---@field range number

---@class obm.WeaponPatch
---@field damage? number Damage multiplier.
---@field impact? number
---@field spread? number Precision in degrees.
---@field shot_time? number Seconds between shots.
---@field near_range? number
---@field range? number Far range.
---@field velocity? number Muzzle velocity.

---@class obm.PatrolPoint
---@field x number
---@field y number
---@field z number
---@field wait? number Seconds to wait here, default 1.5.

---@class obm.AiState
---@field locked boolean Whether a Lua animation holds this actor.
---@field routine_ready? boolean Available for standalone actors with a shared script.
---@field behaviour "dead"|"unconscious"|"sleeping"|"combat"|"investigating"|"alerted"|"moving"|"idle"
---@field state "dead"|"unconscious"|"sleeping"|"awake"
---@field awareness number The actor's tension, 0 to 100: 30 strange, 60 suspicious, 100 threatening.
---@field suspicion_level "neutral"|"strange"|"suspicious"|"threatening"
---@field sees_47 boolean
---@field searching boolean
---@field scared boolean
---@field weapon_drawn boolean
---@field target obm.Ref What the actor aims at, 0 for nothing.
---@field look_at obm.Ref What the actor's head tracks, 0 for nothing.
---@field moving boolean True while the actor follows a path.
---@field speed number
---@field script string The actor's scene script, `""` when unknown.
---@field dest_x? number Set while moving.
---@field dest_y? number
---@field dest_z? number

---@alias obm.NoticeReason
---| "holding_gun"
---| "holding_weapon"
---| "attacking"
---| "throwing"
---| "trespassing"
---| "climbing"
---| "picking_lock"
---| "keyhole"
---| "sneaking"
---| "running"
---| "hiding"
---| "changing_clothes"
---| "dragging_body"
---| "human_shield"
---| "near_body"
---| "frisk"
---| "frisk_box"
---| "access_denied"
---| "wrong_clothes"
---| "disguise"
---| "cover_blown"
---| "recognised"
---| "notoriety"
---| "seen"
---| "body"
---| "stripped_body"
---| "blood"
---| "gun_left"
---| "weapon_left"
---| "item_left"
---| "broken_camera"
---| "elevator_roof"
---| "gunshot"
---| "silenced_shot"
---| "empty_gun"
---| "bullet_impact"
---| "explosion"
---| "scream"
---| "strangling"
---| "throat_cut"
---| "moaning"
---| "footsteps"
---| "distraction"
---| "door"
---| "call_for_help"
---| "warned"
---| "radio_body"
---| "hurt"
---| "pushed"

---@class obm.Notice
---@field reason obm.NoticeReason What the person reacts to.
---@field sense "sight"|"hearing"|"touch"|"radio"
---@field level "interesting"|"strange"|"suspicious"|"threatening"|"dangerous" How serious the person takes it.
---@field distance number How far away it was.
---@field age number Seconds since then.
---@field x number Where it was.
---@field y number
---@field z number
---@field source? obm.Ref What was seen or heard: 47, a body, an item.

---@class obm.AiObservation
---@field mesh integer Mesh handle in the current scene.
---@field variant integer
---@field outfit string
---@field clothed boolean
---@field sitting boolean
---@field left_hand? obm.Ref
---@field right_hand? obm.Ref
---@field animations string[] Names of animations currently playing.

---@class obm.PathPoint
---@field link? boolean|string Set on a custom link destination.
---@field x number
---@field y number
---@field z number

---@class obm.RoomBounds
---@field x number Centre.
---@field y number
---@field z number
---@field hx number Half size.
---@field hy number
---@field hz number

---@class obm.Room
---@field ref obm.Ref
---@field name string
---@field outside boolean
---@field openings integer Doorways, windows and other openings to other rooms. The rooms of menus have none.
---@field bounds obm.RoomBounds

---@class obm.CameraPose
---@field x number
---@field y number
---@field z number
---@field fx number Forward unit vector.
---@field fy number
---@field fz number
---@field rx number The picture's right as a unit vector.
---@field ry number
---@field rz number

---@class obm.CameraOverrideOptions
---@field horizontal_fov? number Horizontal field of view in degrees, from 5 to 150.
---@field move_camera? boolean Move the game's own camera too, so rooms and visibility follow it.

---@class obm.SnapshotOptions
---@field max_w? integer Scale the copy down to at most this width.
---@field max_h? integer Scale the copy down to at most this height.
---@field levels? boolean Brighten a dark copy (up to 2.5 times) and set its black point.

---@class obm.HighlightOptions
---@field through_walls? boolean Draw the outline over geometry.
---@field outline_only? boolean No tint.
---@field fill? boolean Tint the visible parts with the colour over their own shading, inside a solid outline.

---@class obm.HighlightStyle
---@field dim? number 0..1, darkens everything that is not highlighted.
---@field saturation? number 0..1, the colour left in the scene (1 untouched, 0 grey); the highlights keep theirs.
---@field vignette? number 0..1
---@field pulse? number 0..1, the outline's brightness.
---@field occluder? obm.Ref A ref, usually 47, whose model hides the outlines behind it.
---@field fill? number 0..1, default 1: how strongly `fill` highlights show, tint and outline. Fade them with it rather than with a darker colour.

---@class obm.AtmosphereOptions
---@field r? number Tint, default 1.
---@field g? number
---@field b? number
---@field brightness? number Offset, default 0.
---@field contrast? number Default 1.
---@field saturation? number Default 1.
---@field bloom? number Extra bloom, default 0.
---@field noise? number Film grain, default 0.

---@class obm.ModelStats
---@field registered integer
---@field overridden integer

---@class obm.Prop
---@field owner string
---@field id string
---@field glb string
---@field x number
---@field y number
---@field z number
---@field rx number
---@field ry number
---@field rz number
---@field scale number
---@field solid boolean

---@class obm.ProjectileHit
---@field id string
---@field x number
---@field y number
---@field z number
---@field ref obm.Ref
---@field name string
---@field is_actor boolean

---@class obm.ProjectileOptions
---@field id? string Default `"proj"`.
---@field glb? string Model; a sphere without one.
---@field x? number
---@field y? number
---@field z? number
---@field vx? number
---@field vy? number
---@field vz? number
---@field gravity? number Default -680.
---@field bounce? number Default 0.35, clamped to 0..0.95.
---@field radius? number Default 14.
---@field life? number Seconds, default 5.
---@field color? obm.Rgb Default `0xffaa20`.
---@field on_hit? fun(hit: obm.ProjectileHit)

---@class obm.ActionOptions
---@field label? string Default: the action's id.
---@field x? number
---@field y? number
---@field z? number
---@field geom_ref? obm.Ref An object to follow instead of a fixed position.
---@field radius? number Default 220.
---@field facing? number How many degrees to the side of 47's front it may be, default 180. The campaign's own actions use 30 to 60.
---@field priority? integer The highest comes first in the list, default 0. Of equals the nearest does.
---@field enabled? boolean Default `true`.
---@field key? string Default `"E"`.
---@field binding? string A binding from the mod's manifest instead of `key`.
---@field hold? number Seconds the key is held, default 0. The game's action list has no held actions and ignores it.
---@field native? boolean In a standalone level, `false` keeps an action out of the game's action list.

---@class obm.BindingInfo
---@field id string
---@field label string
---@field keys string[] The player's current key names.
---@field pad? string The gamepad button's name.

---@class obm.HudSize
---@field inset_x number Distance from either side of the safe HUD to the picture edge, in HUD units.
---@field inset_y number Distance from the top or bottom of the safe HUD to the picture edge, in HUD units.
---@field touch boolean Touch overlay is active.
---@field left_handed boolean Touch layout is mirrored.
---@field w number
---@field h number
---@field scale number
---@field pixel number One screen pixel in HUD units (0.5 on a 2x display).

---@class obm.HudImage
---@field id integer
---@field w integer
---@field h integer

---@class obm.HudIconOptions
---@field alpha? number
---@field color? obm.Rgb For `person` and the glyphs `alert`, `trespass`, `health`.
---@field angle? number For `person` and `hitman`, degrees clockwise from up.
---@field hollow? boolean For `person`.

---@class obm.Cheats
---@field god_mode boolean
---@field invisible boolean
---@field infinite_ammo boolean
---@field infinite_clip boolean
---@field time_multiplier number

---@class obm.CheatsPatch
---@field god_mode? boolean
---@field invisible? boolean
---@field infinite_ammo? boolean
---@field infinite_clip? boolean
---@field time_multiplier? number Clamped to 0.2..10.

---@class obm.GhostFrame
---@field t? number Seconds from the start; frames without `t` are 0.1 s apart.
---@field x number
---@field y number
---@field z number

---@class obm.GhostOptions
---@field label? string Default: the ghost's id.
---@field color? obm.Rgb Default `0x38d0ff`.
---@field loop? boolean Default true.
---@field armed? boolean Draws the figure holding a gun.

---@class obm.Contract
---@field id string
---@field title string
---@field author string
---@field scene string
---@field briefing string
---@field kill_method string
---@field disguise string
---@field suit_only boolean
---@field targets string[] Up to 4 names.

---@class obm.ContractDraft
---@field id? string Made from the title when missing.
---@field title? string Default `"Custom Contract"`.
---@field author? string Default `"Agent 47"`.
---@field scene? string Default: the last scene.
---@field briefing? string
---@field kill_method? string Default `"Any Method"`.
---@field disguise? string Default `"Any Disguise"`.
---@field suit_only? boolean
---@field targets? string[] Up to 4 names.

---@class obm.SceneScript
---@field ref obm.Ref
---@field script string
---@field geom string The object's name.

---@class obm.ScriptMessage
---@field target obm.Ref
---@field script string
---@field msg string `""` for a script message, whose id is in `msg_id`.
---@field msg_id integer

---@class obm.ScriptCall
---@field api string
---@field script string
---@field object obm.Ref
---@field args obm.ScriptValue[] Numbers for float parameters, strings for string parameters, unsigned 32-bit integers for integer and REF parameters, addresses for the rest.

---@class obm.HookApiOptions
---@field script? string Only calls from scripts with this name.

---@class obm.ScriptSelf
---@field ref obm.Ref
---@field script string
---@field imports (obm.ScriptValue|nil)[] The script's scene properties in order.
local ScriptSelf = {}

---Pauses the replaced script for that much game time.
---@param seconds number
function ScriptSelf:wait(seconds) end

---@class obm.ScriptReplacement
---@field run? fun(self: obm.ScriptSelf) Runs as a coroutine resumed at every script update.
---@field on_message? table<string, fun(self: obm.ScriptSelf, msg: string)>

---@class obm.MissionSound
---@field file? string A WAV, relative to the mission's folder, then to the mod.
---@field at? string|obm.Ref An object to play it at.
---@field pos? number[] `{ x, y, z }` to play it at.
---@field range? number Default 2500.
---@field volume? number
---@field loop? boolean
---@field scene? integer A sound index of the scene's `.SND`, played by the engine.

---@class obm.MissionSend
---@field to string|obm.Ref
---@field msg string

---@class obm.MissionContext
---@field name? string
---@field index? integer
---@field killed? integer
---@field total? integer
---@field remaining? integer
---@field ref? obm.Ref
---@field room? string
---@field time? number
---@field bodies? integer
---@field source? string
---@field exit? string The exit 47 used, as `exit.objects` names it.
---@field reason? string

---@alias obm.MissionHandler obm.MissionAction|obm.MissionAction[]|fun(mission: obm.Mission, ctx: obm.MissionContext)

---@class obm.MissionAction
---@field text? string An OSD info line; `{name}`-style fields are filled from the context.
---@field warning? string An OSD warning line.
---@field subtitle? string
---@field seconds? number How long the subtitle shows, default 4.
---@field sound? string|obm.MissionSound
---@field objective? integer An objective to complete.
---@field send? obm.MissionSend|obm.MissionSend[]
---@field run? fun(mission: obm.Mission, ctx: obm.MissionContext)
---@field fail? boolean|string Fail the mission, with this locale key if a string.
---@field complete? boolean Complete the mission.

---@class obm.MissionRoomEvent: obm.MissionAction
---@field room string
---@field once? boolean Default true; false repeats every time 47 enters.

---@class obm.MissionTimeEvent: obm.MissionAction
---@field at number Seconds after the start.

---@class obm.MissionEvents
---@field start? obm.MissionHandler
---@field resume? obm.MissionHandler In place of `start` when a save is loaded. Without it, `start` runs again.
---@field target_killed? obm.MissionHandler
---@field all_targets_killed? obm.MissionHandler
---@field actor_killed? obm.MissionHandler
---@field protected_killed? obm.MissionHandler
---@field enter_room? obm.MissionRoomEvent[]
---@field time? obm.MissionTimeEvent[]
---@field body_found? obm.MissionHandler
---@field exit? obm.MissionHandler
---@field complete? obm.MissionHandler
---@field failed? obm.MissionHandler

---What the game's briefing and newspaper say of an objective in a standalone level.
---@class obm.ObjectivePage
---@field who? string The name over its page. Default: the target's name.
---@field detail? string The text of its page. Default: the text of the briefing page that has the name in its title, or the objective.
---@field photo? string A PNG, next to the mission file or in the mod. The briefing prints it 3:2 on a widescreen, or the middle of it.
---@field age? string|integer
---@field height? string
---@field weight? string
---@field hair? string
---@field reward? integer Dollars. Default 200000 for a target, as in the campaign, and otherwise 0.
---@field short? string What the newspaper goes on calling a target, such as the surname.
---@field title? string What a target is to the newspaper, such as "hotel director".

---@class obm.MissionObjectiveDef: obm.ObjectivePage
---@field text? string The objective as the player reads it.
---@field type? "target"|"retrieve"|"escape"|"dispose"|"protect"|"optional" The kind of page. Default: what the mission makes of it, or "retrieve".

---@class obm.MissionTargetDef: obm.ObjectivePage
---@field name? string The name `obm.world.actors()` reports.
---@field actor? string|obm.Ref A different name or a scene path.
---@field objective? integer Default: its position in the list.
---@field text? string The objective as the player reads it. Default "Eliminate" and the name.
---@field on_killed? obm.MissionHandler

---@class obm.MissionExitDef: obm.ObjectivePage
---@field objects? string|string[] The exits, names or paths.
---@field message? string|string[] What the exits' actions send, default "WorldExit" and "M01_ExitPlane".
---@field cutsequence? string The escape sequence to start.
---@field cutsequence_message? string Default `"CutSequence_StartScene2"`.
---@field objective? integer Default: the highest target objective + 1.
---@field text? string The objective as the player reads it. Default "Escape".
---@field show? "always"|"never" By default the last kill shows the exits. "never" leaves visibility to the script.
---@field at? string An object; 47 coming within `radius` of it uses the exit.
---@field radius? number Default 150.

---@class obm.MissionOptionalDef: obm.ObjectivePage
---@field type? "no_bodies_found"|"no_witnesses"|"suit_only"
---@field check? fun(mission: obm.Mission): boolean
---@field objective? integer Default: the exit objective + its position.
---@field text? string The objective as the player reads it.

---@class obm.MissionFailDef
---@field protect? string[] Actors whose death fails the mission.
---@field time_limit? number Seconds.
---@field reason? string A locale key.

---A place in the level: a marker's name, an object, `{x, y, z}` or a table with `x`, `y` and `z`.
---@alias obm.Place string|number[]|obm.Position

---A view of the level behind a page's text. It moves when `to` or `at_to` is given with `seconds`.
---@class obm.PageCamera
---@field from obm.Place
---@field at obm.Place What it looks at.
---@field to? obm.Place
---@field at_to? obm.Place
---@field seconds? number
---@field fov? number A factor on the field of view, default 1.

---The game's briefing uses `text`, `title`, `image` and `voice`. The rest is for pages of your own.
---@class obm.BriefingPage
---@field text? string Blank lines separate paragraphs.
---@field title? string Default: the briefing's title.
---@field label? string The small line over the title. Default: the briefing's place.
---@field image? string A PNG that fills the screen, next to the mission file or in the mod.
---@field focus? number Which part of a picture too wide or too high stays: 0 left or top, 1 right or bottom, default 0.5.
---@field camera? obm.PageCamera The level itself behind the text, in place of a picture.
---@field voice? string A WAV that plays with the page.
---@field seconds? number Goes on to the next page by itself after this long.
---@field width? number The text's part of the screen's width, default 0.46.

---@class obm.Briefing
---@field pages? (string|obm.BriefingPage)[]
---@field native? boolean False shows the pages over the level, in place of the game's own briefing.
---@field intel? string[] Up to 8 texts that the player can buy during the mission, from the game's Briefing button.
---@field title? string Default: the level's title.
---@field place? string Where and when, such as "Boston, 14 November".
---@field objectives? boolean False leaves the list of objectives out of the last page.
---@field music? string A WAV that repeats under the pages and fades out after them.

---@class obm.NewspaperArticle
---@field headline? string
---@field byline? string
---@field text? string Blank lines separate paragraphs.

---@class obm.Newspaper
---@field name? string Default "The Daily Record".
---@field headline? string Without a headline and a text, the game writes its own story from the rating, the statistics and `facts`.
---@field subhead? string
---@field text? string Blank lines separate paragraphs.
---@field date? string
---@field price? string
---@field city? string Default: the level's title.
---@field location? string The place in the game's story. Default: the level's title.
---@field image? string A PNG, next to the mission file or in the mod. Default: the first target's `photo`.
---@field caption? string
---@field facts? table<string,string|string[]> For the game's story: `hospital`, `police`, `innocents` and more.
---@field articles? table<"Story"|"FillerShortA"|"FillerLongA"|"FillerLongB",obm.NewspaperArticle> The page's other stories. Default: the game's own.
---@field page? string A PNG of the whole empty page, 1280 by 1850, with a name of its own.

---@class obm.MissionResult
---@field complete boolean
---@field reason? string Why the mission failed.
---@field rating string
---@field time number Seconds.
---@field stats obm.Rating
---@field targets integer
---@field targets_killed integer
---@field objectives obm.MissionObjective[]
---@field mission? obm.Mission

---@class obm.MissionObjective
---@field number integer
---@field text? string
---@field done boolean
---@field optional? boolean

---@class obm.MissionResults
---@field native? boolean False shows a results page over the level, in place of the game's own debriefing, newspaper and failure menu. So does `on_close`.
---@field delay? number Seconds the game runs on first, default 2.5, or 0.5 after 47's death.
---@field title? string Default: the level's title.
---@field text? string|fun(result:obm.MissionResult):string? A few words under the rating.
---@field image? string A PNG behind the results. Default: the level's picture, or on a page of your own the last moment of the mission.
---@field newspaper? false|obm.Newspaper|fun(result:obm.MissionResult):obm.Newspaper|false|nil Shown when the mission was completed. The game's own has a default, and false leaves it out.
---@field on_close? fun(choice:"leave"|"restart"|"load", result:obm.MissionResult):boolean? Return false to do something else than what the player chose. A standalone mission then ends after `obm.mission.stay`'s time.

---@class obm.MissionDef
---@field targets? (string|obm.Ref|obm.MissionTargetDef)[] Up to 8 distinct targets.
---@field objectives? table<integer,string|obm.MissionObjectiveDef> What the objectives say, by their numbers. Needed for those that are neither a target nor the exit.
---@field briefing? string|obm.Briefing|(string|obm.BriefingPage)[]|false Shown before `on.start` runs, once in each launch, and again when the player asks for it. False starts the level without one.
---@field results? obm.MissionResults|false How a standalone mission ends. False leaves the results out.
---@field exit? obm.MissionExitDef|false False completes the mission when the last target dies.
---@field optional? obm.MissionOptionalDef[]
---@field fail? obm.MissionFailDef
---@field on? obm.MissionEvents
---@field level? string Only act while this custom level is played.
---@field scene? string Only act in this scene (base name).

---@class obm.MissionTarget
---@field index integer
---@field name string
---@field ref? obm.Ref
---@field objective integer
---@field dead boolean

---@class obm.Mission
---@field def obm.MissionDef
---@field started boolean
---@field state "idle"|"active"|"exiting"|"escaped"|"complete"|"failed"
---@field targets obm.MissionTarget[]
---@field exits obm.Ref[]
---@field exit_objective integer
---@field time number
---@field escaped boolean
---@field ended boolean
---@field briefing boolean The briefing is shown and the mission has not started.
---@field reason? string The outcome's reason, once the mission has ended.
---@field data table A table of your own that saves keep: strings, numbers, booleans and tables of them. Empty when the mission starts.
local Mission = {}

---@param number integer
function Mission:complete_objective(number) end

function Mission:complete() end

---@param reason? string
function Mission:fail(reason) end

function Mission:show_exits() end

---@return integer
function Mission:remaining() end

---@return boolean
function Mission:active() end

function Mission:start() end

---@param dt number
function Mission:frame(dt) end

---@param msg string
function Mission:send_exits(msg) end

---@return boolean
function Mission:check_targets() end

---@param who obm.Actor|obm.Ref
function Mission:killed(who) end

---@param source? string
function Mission:exit_used(source) end

---@alias obm.Event
---| "*"
---| "init"
---| "mod_loaded"
---| "mod_failed"
---| "mod_reloaded"
---| "shutdown"
---| "hot_reload"
---| "scene_loaded"
---| "scene_unload"
---| "inventory_ready"
---| "mission_ready"
---| "mission_restarting"
---| "mission_leaving"
---| "frame"
---| "hud_draw"
---| "ui_draw"
---| "actor_killed"
---| "weapon_fired"
---| "mission_outcome"
---| "mission_ended"
---| "property_changed"
---| "cheat_menu"
---| "briefing_menu"
---| "movie_start"
---| "player_damaged"
---| "actor_damaged"
---| "body_found"
---| "noticed"
---| "alert_changed"
---| "disguise_changed"
---| "item_picked_up"
---| "item_dropped"
---| "door_changed"
---| "objective_changed"
---| "pause_menu"
---| "game_saving"
---| "game_saved"
---| "game_loaded"
---| "room_changed"
---| "trespass_changed"
---| "recorded_changed"
---| "spotted"
---| "lost_sight"
---| "actor_knocked_out"
---| "entity_removed"
---| "animation_ended"
---| "collision"
---| "audio_complete"
---| "actor_woke"
---| "frisk_started"
---| "frisk_ended"
---| "player_killed"
---| "action_performed"
---| "menu_changed"
---| "cutscene_start"
---| "cutscene_end"
---| "movie_end"
---| "actor_fired"
---| "explosion"

---What a damage intercept is told the damage is.
---@alias obm.DamageKind
---| "unknown"
---| "bullet"
---| "unarmed"
---| "chloroform"
---| "strangle"
---| "edged"
---| "cut_throat"
---| "explosion"
---| "melee"
---| "blunt"
---| "large_blunt"
---| "pushed"
---| "fall"
---| "poison"
---| "anaesthetic"
---| "laxative"
---| "aphrodisiac"

---Who a kill counts against: 47, an accident, or someone else.
---@alias obm.KillCredit "player"|"accident"|"other"

---@alias obm.Intercept "damage"|"player_damage"|"suspicion"|"pickup"|"disguise"|"kill"

---What 47 did through the action menu or the action key.
---@alias obm.ActionName
---| "cancel"
---| "door"
---| "strangle"
---| "push"
---| "keyhole"
---| "pickup"
---| "change_clothes"
---| "human_shield"
---| "release"
---| "drag_body"
---| "drop_body"
---| "hide"
---| "grab"
---| "place"
---| "retrieve"
---| "climb_window"
---| "other"

---@class obm.Subscription
local Subscription = {}

---Unsubscribe immediately. Repeated calls return false.
---@return boolean
function Subscription:disconnect() end

---@class obm.ListenerOptions
---@field priority? integer Higher values run first. The default is zero.
---@field scope? "scene"|"mod" Scene registrations expire after scene_unload.

---@class obm.BuildInfo
---@field version string
---@field platform string
---@field lua string

---@class obm.ModInfo
---@field id string
---@field name string
---@field active boolean
---@field failed boolean
---@field last_error? string

---@class obm.Resources
---@field listeners integer
---@field message_hooks integer
---@field api_hooks integer
---@field tasks integer
---@field actions integer
---@field ghosts integer
---@field props integer
---@field projectiles integer
---@field lights integer
---@field heap_bytes integer
---@field dropped_events integer
---@field limits table<string, integer>
---@field failed? boolean
---@field errors? integer
---@field last_error? string

---@class obm.Vec3
---@field x number
---@field y number
---@field z number
---@operator add(obm.Vec3): obm.Vec3
---@operator sub(obm.Vec3): obm.Vec3
---@operator unm: obm.Vec3
---@operator mul(number): obm.Vec3
---@operator div(number): obm.Vec3
local Vec = {}

---@return number x
---@return number y
---@return number z
function Vec:unpack() end

---@return number
function Vec:length() end

---@return obm.Vec3
function Vec:normalized() end

---@param b obm.Vec3
---@return number
function Vec:dot(b) end

---@param b obm.Vec3
---@return obm.Vec3
function Vec:cross(b) end

---@param b obm.Vec3
---@return number
function Vec:distance(b) end

---@param b obm.Vec3
---@return number
function Vec:distance_squared(b) end

---@param b obm.Vec3
---@param t number
---@return obm.Vec3
function Vec:lerp(b, t) end

---@param degrees number
---@return obm.Vec3
function Vec:rotate_y(degrees) end

---@param origin obm.Vec3
---@param yaw number
---@return obm.Vec3
function Vec:to_world(origin, yaw) end

---@param origin obm.Vec3
---@param yaw number
---@return obm.Vec3
function Vec:to_local(origin, yaw) end

---@alias obm.Position obm.Ref|obm.Vec3|{x:number,y:number,z:number}
---@alias obm.QueryResult obm.Actor|obm.Door|obm.SecurityCamera|obm.Item

---@class obm.Query
---@field out? obm.QueryResult[] Reuse this array, clearing its previous rows.
---@field type? "actor"|"door"|"camera"|"item"
---@field origin? obm.Position Defaults to the player when a distance is required.
---@field radius? number
---@field sort? "distance"|"ref"
---@field limit? integer
---@field name? string
---@field tag? string
---@field fresh? boolean Refresh this frame's snapshot.
---@field filter? fun(row: obm.QueryResult): boolean

---@class obm
obm = {}

-- @bind s_metadata Version
---Game build version.
---@return string
function obm.version() end


-- @bind s_metadata Platform
---Host platform name.
---@return string
function obm.platform() end

-- @bind s_metadata BuildInfo
---Game build, Lua runtime and platform.
---@return obm.BuildInfo
function obm.build_info() end

---Check a dotted API path with or without the obm prefix.
---@param path string
---@return boolean
function obm.has_feature(path) end

-- @example obm.vec3(3,4,0):length()
---Create a three-dimensional vector.
---@param x number
---@param y number
---@param z number
---@return obm.Vec3
function obm.vec3(x, y, z) end

-- @bind s_aObmFunctions LuaObmLog
---Log one or more values with the current mod's ID.
---@class obm.log
---@overload fun(...: any)
obm.log = {}

-- @example obm.log.info("Hello from Lua")
---Write a tagged info message.
---@param ... any
function obm.log.info(...) end

---Write a tagged warn message.
---@param ... any
function obm.log.warn(...) end

---Write a tagged error message.
---@param ... any
function obm.log.error(...) end

---Write a tagged debug message.
---@param ... any
function obm.log.debug(...) end

-- @bind s_aObmFunctions LuaObmWarn
---Writes `[mod:<id>] text` to the SDL log as a warning.
---@param text string
function obm.warn(text) end

-- @bind s_aObmFunctions LuaObmOn
---Register a listener. Equal priorities preserve registration order.
---@overload fun(event: "*", fn: fun(event: obm.Event, ...: any), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "init", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mod_loaded", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mod_failed", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mod_reloaded", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "shutdown", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "hot_reload", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "scene_loaded", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "scene_unload", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "inventory_ready", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_ready", fn: fun(scene: string, people_on_map: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_restarting", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_leaving", fn: fun(reason: "restart"|"transition"|"quit", scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "frame", fn: fun(dt: number), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "hud_draw", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "ui_draw", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_killed", fn: fun(actor: obm.Actor|obm.Ref, kill: obm.Kill?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "weapon_fired", fn: fun(weapon: obm.Ref), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_outcome", fn: fun(outcome: "complete"|"fail", reason: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_ended", fn: fun(outcome: "complete"|"fail", reason: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "property_changed", fn: fun(ref: obm.Ref, property: string, owner: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "cheat_menu", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "briefing_menu", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "movie_start", fn: fun(movie: string, is_intro: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "player_damaged", fn: fun(damage: number, source: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_damaged", fn: fun(actor: obm.Actor|obm.Ref, damage: number, source: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "body_found", fn: fun(body: obm.Actor|obm.Ref, finder: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "noticed", fn: fun(actor: obm.Actor|obm.Ref, what: obm.Notice), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "alert_changed", fn: fun(level: obm.SuspicionLevel, previous: obm.SuspicionLevel), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "disguise_changed", fn: fun(outfit: obm.Outfit), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "item_picked_up", fn: fun(item: obm.InventoryItem), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "item_dropped", fn: fun(item: obm.InventoryItem), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "door_changed", fn: fun(door: obm.Door, action: obm.DoorAction), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "objective_changed", fn: fun(index: integer, state: "open"|"completed"|"hidden"), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "pause_menu", fn: fun(open: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "game_saving", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "game_saved", fn: fun(slot: integer|"quick"), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "game_loaded", fn: fun(slot: integer|"quick"), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "room_changed", fn: fun(room: obm.Room, previous: obm.Room?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "trespass_changed", fn: fun(trespassing: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "recorded_changed", fn: fun(recorded: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "spotted", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "lost_sight", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_knocked_out", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "entity_removed", fn: fun(ref: integer), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "animation_ended", fn: fun(sequence: integer, interrupted: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "collision", fn: fun(ref: integer, other: integer, x: number, y: number, z: number), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "audio_complete", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_woke", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "frisk_started", fn: fun(actor: obm.Actor|obm.Ref), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "frisk_ended", fn: fun(actor: obm.Actor|obm.Ref, found: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "player_killed", fn: fun(source: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "action_performed", fn: fun(action: obm.ActionName, object: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "menu_changed", fn: fun(menu: obm.MenuWindow?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "cutscene_start", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "cutscene_end", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "movie_end", fn: fun(movie: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_fired", fn: fun(actor: obm.Actor, weapon: obm.Ref), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "explosion", fn: fun(x: number, y: number, z: number, radius: number, object: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@param event obm.Event
---@param fn function
---@param opts? obm.ListenerOptions
---@return obm.Subscription
function obm.on(event, fn, opts) end

-- @bind s_aObmFunctions LuaObmOnce
---Disconnect before the first invocation, even when the listener raises an error.
---@overload fun(event: "*", fn: fun(event: obm.Event, ...: any), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "init", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mod_loaded", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mod_failed", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mod_reloaded", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "shutdown", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "hot_reload", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "scene_loaded", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "scene_unload", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "inventory_ready", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_ready", fn: fun(scene: string, people_on_map: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_restarting", fn: fun(scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_leaving", fn: fun(reason: "restart"|"transition"|"quit", scene: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "frame", fn: fun(dt: number), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "hud_draw", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "ui_draw", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_killed", fn: fun(actor: obm.Actor|obm.Ref, kill: obm.Kill?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "weapon_fired", fn: fun(weapon: obm.Ref), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_outcome", fn: fun(outcome: "complete"|"fail", reason: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "mission_ended", fn: fun(outcome: "complete"|"fail", reason: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "property_changed", fn: fun(ref: obm.Ref, property: string, owner: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "cheat_menu", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "briefing_menu", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "movie_start", fn: fun(movie: string, is_intro: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "player_damaged", fn: fun(damage: number, source: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_damaged", fn: fun(actor: obm.Actor|obm.Ref, damage: number, source: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "body_found", fn: fun(body: obm.Actor|obm.Ref, finder: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "noticed", fn: fun(actor: obm.Actor|obm.Ref, what: obm.Notice), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "alert_changed", fn: fun(level: obm.SuspicionLevel, previous: obm.SuspicionLevel), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "disguise_changed", fn: fun(outfit: obm.Outfit), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "item_picked_up", fn: fun(item: obm.InventoryItem), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "item_dropped", fn: fun(item: obm.InventoryItem), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "door_changed", fn: fun(door: obm.Door, action: obm.DoorAction), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "objective_changed", fn: fun(index: integer, state: "open"|"completed"|"hidden"), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "pause_menu", fn: fun(open: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "game_saving", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "game_saved", fn: fun(slot: integer|"quick"), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "game_loaded", fn: fun(slot: integer|"quick"), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "room_changed", fn: fun(room: obm.Room, previous: obm.Room?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "trespass_changed", fn: fun(trespassing: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "recorded_changed", fn: fun(recorded: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "spotted", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "lost_sight", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_knocked_out", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "entity_removed", fn: fun(ref: integer), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "animation_ended", fn: fun(sequence: integer, interrupted: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "collision", fn: fun(ref: integer, other: integer, x: number, y: number, z: number), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "audio_complete", fn: fun(id: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_woke", fn: fun(actor: obm.Actor), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "frisk_started", fn: fun(actor: obm.Actor|obm.Ref), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "frisk_ended", fn: fun(actor: obm.Actor|obm.Ref, found: boolean), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "player_killed", fn: fun(source: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "action_performed", fn: fun(action: obm.ActionName, object: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "menu_changed", fn: fun(menu: obm.MenuWindow?), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "cutscene_start", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "cutscene_end", fn: fun(), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "movie_end", fn: fun(movie: string), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "actor_fired", fn: fun(actor: obm.Actor, weapon: obm.Ref), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(event: "explosion", fn: fun(x: number, y: number, z: number, radius: number, object: obm.Ref?), opts?: obm.ListenerOptions): obm.Subscription
---@param event obm.Event
---@param fn function
---@param opts? obm.ListenerOptions
---@return obm.Subscription
function obm.once(event, fn, opts) end

-- @bind s_aObmFunctions LuaObmOff
---Removes a listener this mod registered with that event and function; true when one was found.
---@param event obm.Event
---@param fn function
---@return boolean
function obm.off(event, fn) end

-- @bind s_aObmFunctions LuaObmIntercept
---Interceptors run after scene load in priority order, then registration order.
---Each sees the answer of the previous interceptor.
---`damage` and `player_damage`: a number replaces the damage, false cancels it.
---`suspicion`: a number replaces how much of 47's disguise (0 to 1) the actor sees through this tick, false makes it 0.
---`pickup` and `disguise`: false stops 47. `kill`: a credit changes who the kill counts against.
---@overload fun(name: "damage", fn: (fun(actor: obm.Actor, damage: number, source: obm.Ref?, kind: obm.DamageKind): number|false|nil), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(name: "player_damage", fn: (fun(damage: number, source: obm.Ref?, kind: obm.DamageKind): number|false|nil), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(name: "suspicion", fn: (fun(actor: obm.Actor, amount: number): number|false|nil), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(name: "pickup", fn: (fun(item: obm.Ref?, name: string): false|nil), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(name: "disguise", fn: (fun(outfit: string, from: obm.Actor|obm.Ref|nil): false|nil), opts?: obm.ListenerOptions): obm.Subscription
---@overload fun(name: "kill", fn: (fun(actor: obm.Actor, credit: obm.KillCredit): obm.KillCredit|nil), opts?: obm.ListenerOptions): obm.Subscription
---@param name obm.Intercept
---@param fn function
---@param opts? obm.ListenerOptions
---@return obm.Subscription
function obm.intercept(name, fn, opts) end

-- @bind s_aObmFunctions LuaObmUnintercept
---Removes an interceptor this mod registered with that name and function; true when one was found.
---@param name obm.Intercept
---@param fn function
---@return boolean
function obm.unintercept(name, fn) end

-- @bind s_aObmFunctions LuaHotReload
---Reloads all mods at the start of the next frame.
function obm.reload() end

---Loads `scripts/<name>.lua`, then `<name>.lua`, from the calling mod's package; dots are folders.
---@param name string
---@return any
function require(name) end

---@class obm.math
obm.math = {}

-- @example obm.math.lerp(10,20,0.5)
---Linear interpolation.
---@param a number
---@param b number
---@param t number
---@return number
function obm.math.lerp(a, b, t) end

---Cubic easing over the unit interval.
---@param t number
---@return number
function obm.math.smoothstep(t) end

---Shortest signed turn in degrees.
---@param a number
---@param b number
---@return number
function obm.math.angle_delta(a, b) end

---@class obm.mods
obm.mods = {}

-- @bind mods Current
---ID of the calling mod.
---@return string
function obm.mods.current() end

-- @example obm.mods.list()
-- @bind mods List
---Installed packages with activation and initialization status.
---@return obm.ModInfo[]
function obm.mods.list() end

-- @bind mods IsActive
---Whether the package is active and has not failed to load.
---@param id string
---@return boolean
function obm.mods.is_active(id) end


-- @bind mods Provide
---Advertise an integration feature until unload.
---@param name string
function obm.mods.provide(name) end

-- @bind mods HasFeature
---Check an advertised mod feature.
---@param id string
---@param name string
---@return boolean
function obm.mods.has_feature(id, name) end

-- @bind mods Reload
---Queue an individual Lua environment reload at the next frame boundary.
---@param id? string
---@return boolean ok
---@return string? reason
function obm.mods.reload(id) end

---@class obm.events
obm.events = {}

-- @bind topics OnTopic
---Subscribe to a namespaced custom topic.
---@param topic string
---@param fn fun(payload: any, sender: string)
---@param opts? obm.ListenerOptions
---@return obm.Subscription
function obm.events.on(topic, fn, opts) end

-- @example obm.events.emit("demo.ready",{ready=true})
-- @bind topics EmitTopic
---Deliver a private copy of plain data to each subscriber. Returns the number called.
---@param topic string
---@param payload? any
---@return integer
function obm.events.emit(topic, payload) end

---@class obm.scene
obm.scene = {}

-- @example obm.scene.name()
-- @bind s_aObmSceneFunctions LuaSceneName
---The scene's base name, such as `"M05_Main"`, or `""`.
---@return string
function obm.scene.name() end

-- @bind s_aObmSceneFunctions LuaSceneIsGameplay
---True when a scene is loaded and its name contains `_main` and not `hideout`.
---@return boolean
function obm.scene.is_gameplay() end

-- @bind s_aObmSceneFunctions LuaSceneLoad
---Starts loading a scene, such as `"M05/M05_Main"`; a path of 260 bytes or more raises an error.
---@param path string
function obm.scene.load(path) end

-- @bind s_aObmSceneLoadingFunctions LuaSceneLoading
---True while a scene is being unloaded or loaded, with the base name of the scene being loaded.
---@return boolean loading
---@return string? scene
function obm.scene.loading() end

-- @bind s_aObmSceneGameFunctions LuaSceneMenuOpen
---True while one of the game's menus is open.
---@return boolean
function obm.scene.menu_open() end

---@class obm.gamemode
obm.gamemode = {}

-- @example obm.gamemode.active()
-- @bind s_aObmGamemodeFunctions LuaGamemodeActive
---The active gamemode's id, or nil for the campaign.
---@return string?
function obm.gamemode.active() end

-- @bind s_aObmGamemodeFunctions LuaGamemodeQuitToLauncher
---Ends the game as the pause menu's Quit to launcher does, at the end of
---the frame. A game started from a main-menu gamemode's page goes back to
---that page.
function obm.gamemode.quit_to_launcher() end

---@class obm.level
obm.level = {}

-- @example obm.level.active()
-- @bind s_aObmLevelFunctions LuaLevelActive
---The id of the custom level being played, or nil.
---@return string?
function obm.level.active() end

-- @bind s_aObmLevelFunctions LuaLevelInfo
---The custom level being played, or nil.
---@return obm.LevelInfo?
function obm.level.info() end

-- @bind s_aObmLevelFunctions LuaLevelLoadJson
---A JSON file from the mods as a Lua value, or nil.
---@param path string
---@return any
function obm.level.load_json(path) end

---@class obm.config
obm.config = {}

-- @example obm.config.get("show_timer",true)
-- @bind s_aObmConfigFunctions LuaConfigGet
---The setting's current value (boolean, integer, number or string), or `default` when the mod declares no such setting.
---@param key string
---@param default? any
---@return any
function obm.config.get(key, default) end

-- @bind s_aObmConfigFunctions LuaConfigSet
---Saves a setting of the declared type. On failure the previous value is retained.
---@param key string
---@param value boolean|number|string
---@return boolean stored
function obm.config.set(key, value) end

---@class obm.storage
obm.storage = {}

-- @bind s_aObmStorageFunctions LuaStorageSize
---Primary JSON file size in bytes.
---@param key string
---@return integer? bytes
---@return string? reason
function obm.storage.size(key) end

---Whether the value or its backup is readable.
---@param key string
---@return boolean
function obm.storage.exists(key) end

---Writes are synchronous and there is no deferred Lua buffer.
---@return boolean
function obm.storage.flush() end

---Transform a value and save the result. Returning nil cancels.
---@param key string
---@param transform fun(value: any): any
---@param default? any
---@return boolean ok
---@return any value_or_reason
function obm.storage.update(key, transform, default) end

---@alias obm.StorageReadStatus "recovered"|"invalid"|"missing"

-- @bind s_aObmStorageFunctions LuaStorageRead
---The value stored under `key`, or nil.
---@param key string
---@param backup? integer 0 for primary only, 1 to 3 for previous writes.
---@return any
---@return obm.StorageReadStatus? status Only returned when the primary save could not be read.
function obm.storage.read(key, backup) end

-- @bind s_aObmStorageFunctions LuaStorageWrite
---Writes `value` as JSON to `mod_saves/<id>/<key>.json`; raises an error above 1 MB, above 131,072 values or
---with a table of more than 1,024 string keys.
---@param key string 1 to 63 letters, digits, `_`, `-`, `.`, no `..`.
---@param value any
---@param compress? boolean
---@return boolean written
function obm.storage.write(key, value, compress) end

-- @bind s_aObmStorageFunctions LuaStorageDelete
---Deletes what is stored under `key`; true when there was something to delete.
---@param key string
---@return boolean deleted
function obm.storage.delete(key) end

-- @example obm.storage.keys()
-- @bind s_aObmStorageFunctions LuaStorageKeys
---The keys this mod has stored values under, sorted.
---@return string[]
function obm.storage.keys() end

---@class obm.WorldObjectBounds
---@field min number[]
---@field max number[]

---@class obm.WorldObject
---@field identity integer Unique during the scene, even after ref reuse.
---@field ref obm.Ref
---@field name string
---@field class? string
---@field parent obm.Ref
---@field path string
---@field x number
---@field y number
---@field z number
---@field matrix number[]
---@field local_pos number[]
---@field local_matrix number[]
---@field bounds obm.WorldObjectBounds
---@field radius number
---@field hidden boolean
---@field active boolean
---@field dynamic boolean
---@field static boolean
---@field collision integer
---@field has_object boolean
---@field group boolean

---@class obm.ObjectProperty
---@field name string
---@field class string
---@field type string
---@field value any
---@field writable boolean

---@class obm.world
obm.world = {}

---Check for a live object.
---@param ref obm.Ref
---@return boolean
function obm.world.exists(ref) end

---Euclidean distance in world units.
---@param a obm.Position
---@param b obm.Position
---@return number? distance
---@return string? reason
function obm.world.distance(a, b) end

---Filter and sort the current frame snapshot.
---@param opts? obm.Query
---@return obm.QueryResult[]
function obm.world.query(opts) end

---Nearest matching entry.
---@param opts? obm.Query
---@return obm.QueryResult?
function obm.world.nearest(opts) end

---Assign a scene-local tag or pass false to remove it.
---@param ref obm.Ref
---@param tag string
---@param enabled? boolean
---@return boolean ok
---@return string? reason
function obm.world.tag(ref, tag, enabled) end

---Live references for one tag in ascending order.
---@param tag string
---@return obm.Ref[]
function obm.world.find_by_tag(tag) end

---Watch an object property until disconnected, removed or unloaded.
---@param ref obm.Ref
---@param property string
---@param fn fun(value: any, old: any, ref: obm.Ref)
---@return obm.Subscription?
---@return string? reason
function obm.world.watch(ref, property, fn) end

-- @example obm.world.player()
-- @bind s_aObmWorldFunctions LuaWorldPlayer
---47, or nil without a player.
---@return obm.Player?
function obm.world.player() end

-- @bind s_aObmWorldFunctions LuaWorldActors
---Every actor except 47.
---@param options? {role?:obm.ActorRole,name?:string,alive?:boolean,limit?:integer} Filter before allocating rows.
---@return obm.Actor[]
function obm.world.actors(options) end

-- @bind s_aObmWorldFunctions LuaWorldMapIcons
---The pause map's live icons, as the map shows them on the current difficulty.
---`{ navigation = true }` adds the stairs, ladders, lifts and other navigation symbols.
---`{ animals = true }` adds animal and dead_animal markers.
---@param options? obm.MapOptions
---@return obm.MapIcon[]
function obm.world.map_icons(options) end

-- @bind s_aObmWorldFunctions LuaWorldMapLabels
---The pause map's room and area names with their world positions; `current` for the labels on 47's map (his floor).
---@return {text:string, x:number, y:number, z:number, current:boolean}[]
function obm.world.map_labels() end

-- @bind s_aObmWorldFunctions LuaWorldTraversalGuides
---Active window and drainpipe guides in world coordinates: the centre, the face 47 climbs (four corners; a window's opening) and the pipe's or window's own models, empty where the level draws the window as part of a wall.
---@return {kind:string, x:number, y:number, z:number, corners:{x:number, y:number, z:number}[], models:obm.Ref[]}[]
function obm.world.traversal_guides() end

-- @bind s_aObmWorldFunctions LuaWorldInteractables
---The objects with an action 47 could use within `max_dist` of him (doors, switches, elevator panels, bomb and item spots, items to pick up); people, 47 and carried items left out.
---@param max_dist? number Default 1000.
---@return {ref:obm.Ref, x:number, y:number, z:number, dist:number, pickup:boolean}[]
function obm.world.interactables(max_dist) end

-- @bind s_aObmWorldFunctions LuaWorldActor
---@param ref obm.Ref
---@return obm.Actor?
function obm.world.actor(ref) end

-- @bind s_aObmWorldFunctions LuaWorldStowBody
---Hides a dead or sedated person for good, as the game's body containers do: nobody finds the body, 47 cannot drag it, and a dead civilian or guard counts as a hidden body.
---@param ref obm.Ref
---@return boolean
function obm.world.stow_body(ref) end

-- @bind s_aObmWorldFunctions LuaWorldSetActorRole
---Changes an actor's role (`enemy` means `guard`); the map icon and target table follow.
---@param ref obm.Ref
---@param role obm.ActorRole|"enemy"
---@return boolean
function obm.world.set_actor_role(ref, role) end

-- @bind s_aObmWorldFunctions LuaWorldSetActorHp
---Sets an actor's hitpoints.
---@param ref obm.Ref
---@param hp number
---@return boolean
function obm.world.set_actor_hp(ref, hp) end

-- @bind s_aObmWorldFunctions LuaWorldItems
---Every item outside containers.
---@return obm.Item[]
function obm.world.items() end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldItemTemplates
---Every item template the scene loads.
---@return obm.ItemTemplate[]
function obm.world.item_templates() end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldSpawnItem
---Places a new item as if placed in the level; nil when the scene has no such template.
---@param template string
---@param x number
---@param y number
---@param z number
---@param yaw? number Degrees, default 0.
---@return obm.Ref?
function obm.world.spawn_item(template, x, y, z, yaw) end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldOutfits
---Every outfit the scene defines, 47's suit included.
---@return obm.Outfit[]
function obm.world.outfits() end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldSetActorWeapon
---Gives the person a gun of that template.
---@param ref obm.Ref
---@param template string
---@return boolean
function obm.world.set_actor_weapon(ref, template) end

-- @bind s_aObmWorldFunctions LuaWorldSwapItems
---Swaps the positions of two items no one carries.
---@param ref_a obm.Ref
---@param ref_b obm.Ref
---@return boolean
function obm.world.swap_items(ref_a, ref_b) end

-- @bind s_aObmWorldFunctions LuaWorldRef
---The object with exactly that name, or at that scene path (`"ROOT\Level\Exit"`); nil when there is none.
---@param name_or_path string
---@return obm.Ref?
function obm.world.ref(name_or_path) end

-- @bind s_aObmWorldFunctions LuaWorldFindGeom
---The first object whose name contains `pattern`; 0 when it has no game object, nil when none matches.
---@param pattern string
---@return obm.Ref?
function obm.world.find_geom(pattern) end

-- @bind s_aObmWorldFunctions LuaWorldLightLinks
---The lights attached to a mesh or the geometry affected by a scene light.
---@param ref obm.Ref
---@return {ref: obm.Ref, name: string}[]?
function obm.world.light_links(ref) end

-- @bind s_aObmWorldFunctions LuaWorldNearbyGeoms
---Up to 64 named objects with a mesh within `max_dist` of 47.
---@param max_dist? number Default 1500.
---@return obm.NearbyGeom[]
function obm.world.nearby_geoms(max_dist) end

-- @bind s_aObmWorldFunctions LuaWorldGetPos
---The object's world position. An unknown ref returns nothing.
---@param ref obm.Ref
---@param center? boolean Use the centre of its bounds.
---@return number? x
---@return number y
---@return number z
function obm.world.get_pos(ref, center) end

-- @bind s_aObmWorldFunctions LuaWorldSetPos
---Moves an object; actors and 47 keep their path-following state.
---@param ref obm.Ref
---@param x number
---@param y number
---@param z number
---@param yaw? number Turn the object in degrees as with `set_yaw`.
---@return boolean
function obm.world.set_pos(ref, x, y, z, yaw) end

-- @bind s_aObmWorldActorFunctions LuaWorldSetYaw
---Turn an actor or scene object. Zero faces +Z and 90 faces +X.
---@param ref obm.Ref
---@param degrees number
---@return boolean
function obm.world.set_yaw(ref, degrees) end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldSetActorOutfit
---Changes a person's model only: to an outfit (which brings 47's head) or to another person's look.
---@param ref obm.Ref
---@param outfit obm.Ref|string An outfit's ref or name, or another person's ref.
---@return boolean ok
---@return string? error
function obm.world.set_actor_outfit(ref, outfit) end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldGiveActorItem
---Puts an item of a template the scene loads in the person's inventory.
---@param ref obm.Ref
---@param template string
---@return obm.Ref?
function obm.world.give_actor_item(ref, template) end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldTakeActorItem
---The item leaves the person and lies at their feet.
---@param ref obm.Ref
---@param item obm.Ref
---@return boolean
function obm.world.take_actor_item(ref, item) end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldActorItems
---The person's gun (while they own it) and inventory; nil for anything but a person.
---@param ref obm.Ref
---@return obm.ActorItem[]?
function obm.world.actor_items(ref) end

-- @bind s_aObmWorldFunctions LuaWorldExplode
---An explosion; returns the number of actors hit.
---@param x number
---@param y number
---@param z number
---@param radius? number Default 450.
---@param damage? number Default 120.
---@param force? number Default 35.
---@return integer
function obm.world.explode(x, y, z, radius, damage, force) end

-- @bind s_aObmWorldFunctions LuaWorldDistract
---Sends `Investigate` to living actors within `radius`; returns how many.
---@param x number
---@param y number
---@param z number
---@param radius? number Default 800.
---@return integer
function obm.world.distract(x, y, z, radius) end

-- @bind s_aObmWorldFunctions LuaWorldRaycast
---The nearest hit against sight collision, actors and props, or nil.
---@param x1 number
---@param y1 number
---@param z1 number
---@param x2 number
---@param y2 number
---@param z2 number
---@return obm.RaycastHit?
function obm.world.raycast(x1, y1, z1, x2, y2, z2) end

-- @bind doors LuaWorldDoors
---@return obm.Door[]
function obm.world.doors() end

-- @bind doors LuaWorldDoor
---@param ref obm.Ref
---@return obm.Door?
function obm.world.door(ref) end

-- @bind doors LuaWorldBindSlidingDoor
---Bind an exported sliding panel to the game's door action.
---@param ref obm.Ref
---@param locked boolean
---@param opened boolean
---@return boolean
function obm.world.bind_sliding_door(ref, locked, opened) end

-- @bind doors LuaWorldBindHingedDoor
---Bind an exported hinged door. Scripted doors supply their own action.
---@param ref obm.Ref
---@param locked boolean
---@param opened boolean
---@param scripted? boolean
---@param side? integer 1 or -1: always swing to that sign of `openness`. 0 or nothing: away from whoever opens it.
---@return boolean
function obm.world.bind_hinged_door(ref, locked, opened, scripted, side) end

-- @bind doors LuaWorldSetTrespassing
---Apply the current room's outfit restrictions in a standalone world.
---@param active boolean
---@return boolean
function obm.world.set_trespassing(active) end

-- @bind s_aObmWorldEquipmentFunctions LuaWorldPlaceDisguise
---Place a clothing bundle after the player has loaded.
---@param ref_or_name obm.Ref|string
---@param x number
---@param y number
---@param z number
---@param yaw? number
---@return obm.Ref? bundle
---@return string? reason
function obm.world.place_disguise(ref_or_name, x, y, z, yaw) end

-- @bind doors LuaWorldSetDoor
---@param ref obm.Ref
---@param action obm.DoorAction
---@param operator? obm.Ref Actor reference for the opening direction. Defaults to the player.
---@return boolean
function obm.world.set_door(ref, action, operator) end

-- @bind doors LuaWorldCameras
---Security cameras.
---@return obm.SecurityCamera[]
function obm.world.cameras() end

-- @bind doors LuaWorldSetCameraDisabled
---@param ref obm.Ref
---@param disabled boolean
---@return boolean
function obm.world.set_camera_disabled(ref, disabled) end

-- @bind doors LuaWorldTriggerAlarm
---Sends `FireAlarmOn` or `FireAlarmOff` to objects named `*alarm*` or `*siren*`; returns how many.
---@param on boolean
---@return integer
function obm.world.trigger_alarm(on) end

-- @bind s_aObmObjectFunctions LuaWorldObject
---The object's identity, transform, bounds and flags, or nil for an unknown ref.
---@param ref obm.Ref
---@return obm.WorldObject?
function obm.world.object(ref) end

-- @bind s_aObmObjectFunctions LuaWorldRoot
---The ref of the scene's root group, or nil without a scene.
---@return obm.Ref?
function obm.world.root() end

-- @bind s_aObmObjectFunctions LuaWorldChildren
---The refs directly inside a group (the root for 0); nil for an unknown ref.
---@param ref? obm.Ref
---@return obm.Ref[]?
function obm.world.children(ref) end

-- @bind s_aObmObjectFunctions LuaWorldScenePath
---The object's path from the root, the form `obm.world.ref` accepts.
---@param ref obm.Ref
---@return string?
function obm.world.scene_path(ref) end

-- @bind s_aObmObjectFunctions LuaWorldProps
---The game object's stored properties, most derived class first; nil for an unknown ref or level geometry.
---@param ref obm.Ref
---@return obm.ObjectProperty[]?
function obm.world.props(ref) end

-- @bind s_aObmObjectFunctions LuaWorldGetProp
---A property's value by name, or nil and a message.
---@param ref obm.Ref
---@param name string
---@return any value
---@return string? error
function obm.world.get_prop(ref, name) end

-- @bind s_aObmObjectFunctions LuaWorldSetProp
---Sets a property; true, or false and a message.
---@param ref obm.Ref
---@param name string
---@param value any
---@return boolean
---@return string? error
function obm.world.set_prop(ref, name, value) end

-- @bind s_aNavWorldFunctions LuaWorldPath
---Walkable route between two points from the game's pathfinder, or nil when there is none.
---@param x1 number
---@param y1 number
---@param z1 number
---@param x2 number
---@param y2 number
---@param z2 number
---@param options? obm.RouteOptions
---@return obm.PathPoint[]? points
---@return number cost
function obm.world.path(x1, y1, z1, x2, y2, z2, options) end

-- @bind s_aNavWorldFunctions LuaWorldRooms
---Every room in the scene, backdrops left out.
---@return obm.Room[]
function obm.world.rooms() end

-- @bind s_aNavWorldFunctions LuaWorldRoomAt
---The room that holds a point, or nil. Standalone zones supply the name and bounds and share a physical room ref.
---@param x number
---@param y number
---@param z number
---@return obm.Room?
function obm.world.room_at(x, y, z) end

-- @bind s_aNavWorldFunctions LuaWorldGroundHeight
---Height of the first floor below `y_from`, or nil; the second value is the floor object.
---@param x number
---@param z number
---@param y_from? number Default 100000.
---@return number? y
---@return obm.Ref ref
function obm.world.ground_height(x, z, y_from) end

-- @bind s_aNavWorldFunctions LuaWorldActorsNear
---Actors except 47 within `radius`, nearest first.
---@param x number
---@param y number
---@param z number
---@param radius number
---@return obm.Ref[]
function obm.world.actors_near(x, y, z, radius) end

---@class obm.player
obm.player = {}

-- @example obm.player.get()
-- @bind s_aObmPlayerFunctions LuaWorldPlayer
---The same as `obm.world.player()`.
---@return obm.Player?
function obm.player.get() end

-- @bind s_aObmPlayerFunctions LuaPlayerFrontActor
---Actor returned by the game's interaction check.
---@return obm.Ref?
function obm.player.front_actor() end

-- @bind s_aObmPlayerFunctions LuaPlayerGetHealth
---47's hitpoints, or 0 without a player.
---@return number
function obm.player.get_health() end

-- @bind s_aObmPlayerFunctions LuaPlayerSetHealth
---@param hp number
---@return boolean
function obm.player.set_health(hp) end

-- @bind s_aObmPlayerFunctions LuaPlayerHeal
---Heals like the game's medkits.
---@param amount? number Default 100.
---@return boolean
function obm.player.heal(amount) end

-- @bind s_aObmPlayerFunctions LuaPlayerGiveMoney
---Adds money; returns the new balance (0 without a profile).
---@param delta integer
---@return integer
function obm.player.give_money(delta) end

-- @bind s_aObmPlayerFunctions LuaPlayerGiveItem
---Queues an item by exact template name; it is added a moment later if the scene loads that template.
---@param template string
---@return boolean queued
function obm.player.give_item(template) end

-- @bind s_aObmPlayerEquipmentFunctions LuaPlayerGrantItem
---Adds an item to the inventory immediately using a template loaded in the current scene.
---@param template string
---@param remaining? integer Syringe doses from 0 to 2, shared by all copies of the same type.
---@return obm.Ref? item
---@return "no_inventory"|"unavailable"|"refused"|"unsupported"|nil error
function obm.player.grant_item(template, remaining) end

-- @bind s_aObmPlayerEquipmentFunctions LuaPlayerInventory
---The items 47 carries.
---@return obm.InventoryItem[]
function obm.player.inventory() end

-- @bind s_aObmPlayerEquipmentFunctions LuaPlayerRemoveItem
---@param ref obm.Ref
---@return boolean
function obm.player.remove_item(ref) end

-- @bind s_aObmPlayerEquipmentFunctions LuaPlayerSetAmmo
---Sets the drawn firearm's magazine (at most full) and, given, the rounds carried for it.
---@param magazine integer
---@param reserve? integer
---@return boolean
function obm.player.set_ammo(magazine, reserve) end

-- @bind s_aObmPlayerEquipmentFunctions LuaPlayerOutfit
---The outfit 47 wears, or nil.
---@return obm.Outfit?
function obm.player.outfit() end

-- @bind s_aObmPlayerFunctions LuaPlayerGetForward
---47's facing as a unit vector, or nil without a player: test `fx`.
---@return number? fx
---@return number fy
---@return number fz
function obm.player.get_forward() end

-- @bind s_aObmPlayerEquipmentFunctions LuaPlayerSetDisguise
---Dresses 47 at once: an outfit's ref or name, or a person's ref for the outfit they wear.
---@param ref_or_name obm.Ref|string
---@return boolean
function obm.player.set_disguise(ref_or_name) end

-- @bind s_aObmPlayerGameFunctions LuaPlayerGiveDefaultWeapons
---Gives 47 the mission's default weapons.
---@return boolean
function obm.player.give_default_weapons() end

-- @bind s_aObmPlayerGameFunctions LuaPlayerAimTarget
---The living person under the crosshair while 47 aims, or nil.
---@return obm.Ref?
function obm.player.aim_target() end

---@class obm.WeaponState
---@field magazine integer Rounds in the magazine.
---@field capacity integer Rounds in a full magazine.
---@field spare boolean 47 carries rounds for it, or ammunition is infinite.
---@field reloading boolean He is reloading.
---@field auto_reload boolean An empty magazine reloads by itself (false with Manual reload only).

-- @bind s_aObmPlayerGameFunctions LuaPlayerWeaponState
---The firearm in 47's right hand, or nil without one.
---@return obm.WeaponState?
function obm.player.weapon_state() end

-- @bind s_aObmPlayerGameFunctions LuaPlayerAmmoWarning
---Reprisal's ammunition warning for the weapon in 47's right hand: `"RELOADING"`, `"RELOAD"`, `"NO AMMO"` or
---`"LOW AMMO"`, and whether it pulses; nil without one.
---@return string?
---@return boolean? pulsing
function obm.player.ammo_warning() end

---@class obm.LastStand
---@field elapsed number Seconds of game time since it began.
---@field duration number Seconds of game time it lasts.
---@field needed integer Head shots that end it.
---@field kills integer Head shots made.
---@field skip_shown boolean The skip prompt shows (716 ms after the start).
---@field skip_key string `"START"` with controller prompts, `"ESC"` with keyboard prompts.

-- @bind s_aObmPlayerGameFunctions LuaPlayerLastStand
---The Reprisal weapons mod's **Scaled last stand** while it runs, or nil.
---@return obm.LastStand?
function obm.player.last_stand() end

-- @bind s_aObmPlayerGameFunctions LuaPlayerInteractionTargets
---Objects in the current action and pickup lists, preferred action first.
---@return obm.Ref[]
function obm.player.interaction_targets() end

---@class obm.PlayerAction
---@field index integer
---@field kind "action"|"pickup"
---@field action string
---@field text string
---@field ref obm.Ref 0 when the entry acts on no object.

---@class obm.PlayerState
---@field stance "standing"|"crouching"
---@field moving boolean
---@field walking boolean
---@field running boolean
---@field crouching boolean
---@field turning boolean
---@field dragging boolean
---@field hiding boolean 47 is in a closet.
---@field aiming boolean
---@field firing boolean
---@field on_ladder boolean
---@field climbing boolean
---@field on_guide boolean
---@field busy boolean A climb, ledge, window, ladder or other linked action.
---@field cutscene boolean
---@field controls boolean False while the game holds 47's controls.
---@field dead boolean
---@field movement string The game's current movement, such as `"base"`, `"ladder"` or `"cut_sequence"`.
---@field vx number Units per second of game time.
---@field vy number
---@field vz number
---@field speed number Horizontal speed.
---@field right_hand obm.InventoryItem?
---@field left_hand obm.InventoryItem?
---@field command "walk"|"face"|""
---@field aim_command boolean
---@field last_result string How the last command ended, such as `"arrived"` or `"stuck"`.
---@field request string `"pending"`, `"done"`, `"refused"`, `"expired"` or `""`.
---@field waypoint integer? During a walk.
---@field waypoints integer? During a walk.
---@field pathfinding boolean? During a walk: false when 47 heads straight for the point.

-- @bind s_aControlFunctions LuaPlayerWalkTo
---Walks 47 to the point along the pathfinder's route, running if `run`; true and the number of waypoints, or false and a message.
---@param x number
---@param y number
---@param z number
---@param run? boolean
---@return boolean ok
---@return integer|string waypoints_or_error
function obm.player.walk_to(x, y, z, run) end

-- @bind s_aControlFunctions LuaPlayerStop
---Ends walk_to, face and aim_at.
function obm.player.stop() end

-- @bind s_aControlFunctions LuaPlayerIsWalking
---@return boolean
function obm.player.is_walking() end

-- @bind s_aControlFunctions LuaPlayerFace
---Turns 47 on the spot toward an object or a point.
---@overload fun(x: number, y: number, z: number): boolean, string?
---@param ref obm.Ref
---@return boolean ok
---@return string? error
function obm.player.face(ref) end

-- @bind s_aControlFunctions LuaPlayerAimAt
---Points the third-person camera, and the crosshair, at an object or a point.
---@overload fun(x: number, y: number, z: number): boolean, string?
---@param ref obm.Ref
---@return boolean ok
---@return string? error
function obm.player.aim_at(ref) end

-- @bind s_aControlFunctions LuaPlayerActions
---The action and pickup list entries now, cancel left out.
---@return obm.PlayerAction[]
function obm.player.actions() end

-- @bind s_aControlFunctions LuaPlayerDoAction
---Queues entry `index` of `obm.player.actions()`.
---@param index integer
---@return boolean ok
---@return string? error
function obm.player.do_action(index) end

-- @bind s_aControlFunctions LuaPlayerUse
---Queues the first action or pickup entry for the object.
---@param ref obm.Ref
---@return boolean ok
---@return string? error
function obm.player.use(ref) end

-- @bind s_aControlFunctions LuaPlayerEquip
---Queues taking an item from 47's inventory into his hand.
---@param ref obm.Ref
---@return boolean ok
---@return string? error
function obm.player.equip(ref) end

-- @bind s_aControlFunctions LuaPlayerHolster
---Queues putting away what 47 holds.
---@return boolean ok
---@return string? error
function obm.player.holster() end

-- @bind s_aControlFunctions LuaPlayerCrouch
---Holds the crouch control down, or lets it go.
---@param on boolean
---@return boolean ok
---@return string? error
function obm.player.crouch(on) end

-- @bind s_aControlFunctions LuaPlayerFire
---Presses the fire control for one game frame.
---@return boolean ok
---@return string? error
function obm.player.fire() end

-- @bind s_aControlFunctions LuaPlayerPush
---Makes 47 push somebody within reach, as his attack without a weapon does.
---@param ref obm.Ref
---@return boolean ok
---@return string? error
function obm.player.push(ref) end

-- @bind s_aControlFunctions LuaPlayerPlayAnim
---Plays one of 47's own animations, such as `/Hero_Generic/PushButtonLeft`, `/Hero_Generic/Pull_Lever` or `/Hero_Generic/Unlock_Door`, or an animation of a mod by its path, `animations/knock.anm`. He stands still until it ends.
---@param name string
---@param seconds? number How much of it to play from its start; all of it by default.
---@return boolean ok
---@return number|string seconds_or_error
function obm.player.play_anim(name, seconds) end

-- @bind s_aControlFunctions LuaPlayerThrowBody
---Makes 47 heave the body he drags forwards, as he does at a dumpster. `obm.player.state().dragging` is false once he has let go.
---@return obm.Ref|false ref The body.
---@return string? error
function obm.player.throw_body() end

-- @bind s_aControlFunctions LuaPlayerHideIn
---Hides 47 at a place as in one of the game's closets: he sees out through the slats, nobody sees him, and the game offers him the way out, in front of the place.
---@param ref obm.Ref An object of the level that stands for the closet's door. It is moved there and hidden meanwhile.
---@param x number The eye.
---@param y number
---@param z number
---@param yaw? number Where he looks. Default 0.
---@return boolean ok
---@return string? error
function obm.player.hide_in(ref, x, y, z, yaw) end

-- @bind s_aControlFunctions LuaPlayerState
---47's movement and the control commands' progress, or nil without 47.
---@return obm.PlayerState?
function obm.player.state() end

---@class obm.mission
obm.mission = {}

---Assign an existing actor to one of the six native target slots.
---@param ref obm.Ref
---@param slot integer
---@return boolean ok
---@return string? reason
function obm.mission.set_target(ref, slot) end

-- @bind missionFunctions validate
---Check a definition without starting it. Optionally resolve targets in the current scene.
---@param def obm.MissionDef
---@param resolve? boolean
---@return boolean ok
---@return string? reason
function obm.mission.validate(def, resolve) end

-- @bind s_aObmMissionFunctions LuaMissionSetCustomRules
---While on, the stock mission completion and failure are suppressed; reset at every scene unload.
---@param on boolean
function obm.mission.set_custom_rules(on) end

-- @bind s_aObmMissionFunctions LuaMissionComplete
---Completes the mission, even with custom rules on.
function obm.mission.complete() end

-- @bind s_aObmMissionGameFunctions LuaMissionCompleteAll
---Completes every open objective and then the mission.
---@return boolean
function obm.mission.complete_all() end

---@class obm.MissionHoldOptions
---@field timeout? number Seconds in a gameplay scene before the hold lets go by itself; default 15, at most 120.

-- @bind s_aObmMissionGameFunctions LuaMissionHold
---Holds the mission: black covers the gameplay scene under the mods' HUD and 47's controls are locked, while the game runs on. Outlasts scene loads; ends with `release`, when the mods stop, or at the timeout.
---@param opts? obm.MissionHoldOptions
function obm.mission.hold(opts) end

-- @bind s_aObmMissionGameFunctions LuaMissionRelease
---Ends a hold: 47's controls come back and the black fades out.
---@param fade? number Seconds, default 0.35; 0 at once.
function obm.mission.release(fade) end

-- @bind s_aObmMissionGameFunctions LuaMissionHeld
---True while a hold is on.
---@return boolean
function obm.mission.held() end

-- @bind s_aObmMissionFunctions LuaMissionStay
---A standalone mission returns to the launcher 3 seconds after its end. This puts that off to `seconds` from now, at most 60, so call it again while you show something. Does nothing while the mission runs.
---@param seconds? number Default 3.
function obm.mission.stay(seconds) end

-- @bind s_aObmMissionGameFunctions LuaMissionRestart
---Loads the current scene again, as the pause menu's Restart does; true when queued.
---@return boolean
function obm.mission.restart() end

-- @bind s_aObmMissionFunctions LuaMissionFail
---Fails the mission, even with custom rules on.
---@param reason? string Default `"Mission Failed"`.
function obm.mission.fail(reason) end

-- @example obm.mission.level_time()
-- @bind s_aObmMissionFunctions LuaMissionLevelTime
---Seconds since `scene_loaded`.
---@return number
function obm.mission.level_time() end

-- @bind s_aObmMissionFunctions LuaMissionGameTime
---The mission's game clock as the end-of-mission screen shows it, in seconds; it stops while the game is paused.
---@return number
function obm.mission.game_time() end

-- @bind s_aObmMissionFunctions LuaMissionSetObjectiveText
---@param index integer 1 to 6.
---@param text string
function obm.mission.set_objective_text(index, text) end

-- @bind s_aObmMissionFunctions LuaMissionCompleteObjective
---@param index integer 1 to 6.
---@param tick? boolean Default true.
function obm.mission.complete_objective(index, tick) end

-- @bind s_aObmMissionObjectiveFunctions LuaMissionAddObjective
---Adds an objective until the scene unloads; its number, or nil when the mission has 6.
---@param text string
---@param target? boolean Counts among the mission's targets. Default false.
---@return integer?
function obm.mission.add_objective(text, target) end

-- @bind s_aObmMissionFunctions LuaMissionShowInfo
---@param text string
---@param exclusive? boolean Default false.
function obm.mission.show_info(text, exclusive) end

-- @bind s_aObmMissionFunctions LuaMissionShowWarning
---@param text string
---@param exclusive? boolean Default false.
function obm.mission.show_warning(text, exclusive) end

-- @bind missionFunctions define
---A mission from a table of targets, exits, objectives and events.
---@param def obm.MissionDef
---@return obm.Mission
function obm.mission.define(def) end

-- @bind missionFunctions missionActor
---The ref of an actor by the name `obm.world.actors()` gives it, or nil.
---@param name string|obm.Ref
---@return obm.Ref?
function obm.mission.actor(name) end

-- @bind missionFunctions missionObject
---The ref of an object by name or scene path, or nil.
---@param name string|obm.Ref
---@return obm.Ref?
function obm.mission.object(name) end

-- @bind s_aObmMissionOutcomeFunctions LuaMissionOutcome
---The mission's result once it has been completed or failed, until the screens that follow it are gone.
---@return obm.MissionOutcome?
function obm.mission.outcome() end

-- @bind missionFunctions missionDir
---The folder of the running level's mission file, or `""`.
---@return string
function obm.mission.dir() end

-- @bind missionFunctions missionPlay
---Plays a WAV (relative to the mission's folder, then the mod) or a scene sound.
---@param sound string|obm.MissionSound
---@return boolean|integer|nil
function obm.mission.play(sound) end

-- @bind missionFunctions missionSay
---Shows text on the OSD or as a subtitle.
---@param text any
---@param kind? obm.TextKind Default `"info"`.
---@param seconds? number For a subtitle, default 4.
function obm.mission.say(text, kind, seconds) end

---@class obm.rating
obm.rating = {}

-- @example obm.rating.live()
-- @bind s_aObmRatingFunctions LuaRatingLive
---The live rating, or nil outside a mission.
---@return obm.Rating?
function obm.rating.live() end

-- @bind s_aObmRatingFunctions LuaRatingDisplay
---The built-in rating mod's settings.
---@return boolean show
---@return boolean details
function obm.rating.display() end

---@class obm.difficulty
obm.difficulty = {}

-- @example obm.difficulty.get()
-- @bind s_aObmDifficultyFunctions LuaDifficultyGet
---The difficulty settings in effect, or nil without a profile.
---@return obm.Difficulty?
function obm.difficulty.get() end

-- @bind s_aObmDifficultyFunctions LuaDifficultySet
---Overrides the fields present in `patch`; each mod owns its patch.
---@param patch obm.DifficultyPatch
function obm.difficulty.set(patch) end

-- @bind s_aObmDifficultyFunctions LuaDifficultyReset
---Removes the caller's override.
function obm.difficulty.reset() end

---@class obm.weapons
obm.weapons = {}

-- @example obm.weapons.list()
-- @bind s_aObmWeaponsFunctions LuaWeaponsList
---The weapon templates in the scene.
---@return obm.WeaponTemplate[]
function obm.weapons.list() end

-- @bind s_aObmWeaponsFunctions LuaWeaponsSetStats
---Patches a template: a template ref, a weapon item ref, or part of a template name.
---@param ref_or_name obm.Ref|string
---@param patch obm.WeaponPatch
---@return boolean
function obm.weapons.set_stats(ref_or_name, patch) end

---@class obm.InteractionSpec
---@field approach string|{x: number, y: number, z: number}
---@field yaw? number
---@field radius? number
---@field duration? number
---@field exclusive? boolean
---@field enabled? boolean
---@field align? boolean
---@field enter? string
---@field idle? string
---@field exit? string

---@class obm.InteractionOptions
---@field wait? boolean
---@field duration? number
---@field timeout? number
---@field run? boolean
---@field interrupt? boolean

---@class obm.InteractionTicket
---@field id string
---@field phase "queued"|"approach"|"enter"|"idle"|"exit"|"leaving"|"done"|"cancelled"
---@field done boolean
---@field reason? string

---@class obm.InteractionStatus
---@field enabled boolean
---@field users integer
---@field waiting integer
---@field exclusive boolean
---@field available boolean

---@class obm.interactions
obm.interactions = {}

-- @bind interactionFunctions define
---@param id string
---@param spec obm.InteractionSpec
function obm.interactions.define(id, spec) end

-- @bind interactionFunctions use
---@param actor obm.Ref
---@param id string
---@param opts? obm.InteractionOptions
---@return obm.InteractionTicket? ticket
---@return string? error
function obm.interactions.use(actor, id, opts) end

-- @bind interactionFunctions current
---@param actor obm.Ref
---@return obm.InteractionTicket?
function obm.interactions.current(actor) end

-- @bind interactionFunctions cancelActor
---@param actor obm.Ref
---@return boolean
function obm.interactions.cancel(actor) end

-- @example obm.interactions.status("demo")
-- @bind interactionFunctions status
---@param id string
---@return obm.InteractionStatus?
function obm.interactions.status(id) end

-- @bind interactionFunctions setEnabled
---@param id string
---@param enabled boolean
---@return boolean
function obm.interactions.set_enabled(id, enabled) end

---@class obm.ai
obm.ai = {}

-- @bind s_aObmAiFunctions LuaAiTeleport
---The same as `obm.world.set_pos`.
---@param ref obm.Ref
---@param x number
---@param y number
---@param z number
---@return boolean
function obm.ai.teleport(ref, x, y, z) end

-- @bind s_aObmAiFunctions LuaAiSetPatrol
---Moves the actor straight between 2 to 12 points and loops; with `opts.pathfind`, walks there with the pathfinder.
---@param ref obm.Ref
---@param points obm.PatrolPoint[]
---@param speed? number Default 140; not used with `pathfind`.
---@param opts? obm.PatrolOptions
---@return boolean
function obm.ai.set_patrol(ref, points, speed, opts) end

-- @bind s_aObmAiFunctions LuaAiClearPatrol
---@param ref obm.Ref
function obm.ai.clear_patrol(ref) end

-- @bind s_aObmAiActorFunctions LuaAiPlayAnim
---Plays one of the person's animations (`obm.ai.anims`), or an animation of a mod by its path, `animations/knock.anm`.
---@param ref obm.Ref
---@param name string `animations/office.anm#knock` for one of several in a file.
---@param opts? obm.AnimOptions
---@return boolean ok
---@return string? error
---@return integer? sequence Available when the engine starts the clip immediately.
function obm.ai.play_anim(ref, name, opts) end

---@class obm.AnimInfo
---@field duration number Seconds at normal speed.
---@field upper_body boolean

-- @bind s_aObmAiActorFunctions LuaAiAnimInfo
---@param ref obm.Ref
---@param name string
---@return obm.AnimInfo?
function obm.ai.anim_info(ref, name) end

-- @bind s_aObmAiActorFunctions LuaAiRelease
---Release the animation lock, optionally stopping a specific clip.
---@param ref obm.Ref
---@param name? string
---@param sequence? integer Only stop the matching sequence.
---@param unlock? boolean Release movement with that sequence. Omit name and sequence to unlock only.
---@return boolean
function obm.ai.release(ref, name, sequence, unlock) end

-- @bind s_aObmAiActorFunctions LuaAiAnims
---The animation names the person can play, those of mods first; nil for anything but a person.
---@param ref obm.Ref
---@param filter? string Only names containing it, ignoring case.
---@return string[]?
function obm.ai.anims(ref, filter) end

-- @bind s_aObmAiEquipmentFunctions LuaAiDropWeapon
---What the person holds falls and their holstered gun drops at their feet.
---@param ref obm.Ref
---@return boolean
function obm.ai.drop_weapon(ref) end

-- @bind s_aObmAiFunctions LuaAiSetEnforcer
---Marks an actor as an enforcer, with the port's suspicion meter above its head.
---@param ref obm.Ref
---@param on boolean
function obm.ai.set_enforcer(ref, on) end

-- @bind s_aObmAiFunctions LuaAiIsEnforcer
---@param ref obm.Ref
---@return boolean
function obm.ai.is_enforcer(ref) end

-- @bind s_aObmAiFunctions LuaAiMakeAlly
---Marks an actor as an ally that follows 47.
---@param ref obm.Ref
---@param on boolean
function obm.ai.make_ally(ref, on) end

-- @bind s_aObmAiFunctions LuaAiIsAlly
---@param ref obm.Ref
---@return boolean
function obm.ai.is_ally(ref) end

-- @bind s_aObmAiFunctions LuaAiSetSuspicion
---Sets the enforcer meter, clamped to 0..1.
---@param ref obm.Ref
---@param value number
function obm.ai.set_suspicion(ref, value) end

-- @bind s_aObmAiFunctions LuaAiGetSuspicion
---The enforcer meter, 0 for an untagged actor.
---@param ref obm.Ref
---@return number
function obm.ai.get_suspicion(ref) end

-- @bind s_aObmAiFunctions LuaAiSetInvulnerable
---Makes the actor take no damage while on (not the fibre wire, the syringe or a cut throat, which kill outright);
---cleared when the scene unloads. True if `ref` names an actor and, turning it on, there was room (64 actors).
---@param ref obm.Ref
---@param on boolean
---@return boolean
function obm.ai.set_invulnerable(ref, on) end

-- @bind s_aObmAiFunctions LuaAiIsInvulnerable
---Whether obm.ai.set_invulnerable turned the actor's invulnerability on.
---@param ref obm.Ref
---@return boolean
function obm.ai.is_invulnerable(ref) end

-- @bind s_aObmAiFunctions LuaAiGetForward
---The object's facing, or nil for an unknown ref: test `fx`.
---@param ref obm.Ref
---@return number? fx
---@return number fy
---@return number fz
function obm.ai.get_forward(ref) end

-- @bind s_aNavAiFunctions LuaAiState
---The actor's AI state, or nil for anything that is not an actor.
---@param ref obm.Ref
---@return obm.AiState?
function obm.ai.state(ref) end

-- @bind s_aObmAiActorFunctions LuaAiObserve
---Returns the person's appearance and activity, or nil if the reference is not a person.
---Animation updates may be skipped for distant people.
---@param ref obm.Ref
---@return obm.AiObservation?
function obm.ai.observe(ref) end

-- @bind s_aNavAiFunctions LuaAiCanSee
---Whether the actor sees the target by the game's own vision check; nil for unknown refs.
---@param ref obm.Ref
---@param target_ref obm.Ref
---@return boolean?
function obm.ai.can_see(ref, target_ref) end

-- @bind s_aNavAiFunctions LuaAiNoticed
---The last thing the person reacted to and the game's reason for it, or nil when nothing has caught their attention.
---@param ref obm.Ref
---@return obm.Notice?
function obm.ai.noticed(ref) end

-- @bind s_aNavAiFunctions LuaAiGoTo
---Sends an awake actor to a point along the pathfinder; true when it got a path.
---@param ref obm.Ref
---@param x number
---@param y number
---@param z number
---@param run? boolean Default false.
---@return boolean
function obm.ai.go_to(ref, x, y, z, run) end

-- @bind s_aNavAiFunctions LuaAiStop
---Cancels the actor's current path; false when it had none.
---@param ref obm.Ref
---@return boolean
function obm.ai.stop(ref) end

-- @bind s_aNavAiFunctions LuaAiAlert
---Sends the actor the perception the game sends when it notices 47 at this level.
---@param ref obm.Ref
---@param level "strange"|"suspicious"|"threatening"|"dangerous"
---@return boolean
function obm.ai.alert(ref, level) end

-- @bind s_aNavAiFunctions LuaAiKnockOut
---Knocks an awake actor unconscious the way a sedative does.
---@param ref obm.Ref
---@return boolean
function obm.ai.knock_out(ref) end

---@class obm.dialogue
obm.dialogue = {}

-- @bind s_aObmDialogueFunctions LuaDialogueSay
---Shows `text` as the game's own subtitle while its Subtitles option is on, and plays `wav_path` if given.
---@param speaker string Who says it. The game's subtitles do not name the speaker.
---@param text string
---@param wav_path? string Default `""`.
---@param duration? number Seconds, default 4.5.
function obm.dialogue.say(speaker, text, wav_path, duration) end

---@class obm.time
obm.time = {}

-- @bind s_aObmTimeFunctions LuaTimeSetScale
---Sets this mod's game time scale, clamped to 0.02..4; the game runs at every mod's product.
---@param scale number
---@param follow_pitch? boolean Default true.
function obm.time.set_scale(scale, follow_pitch) end

-- @bind s_aObmTimeGameFunctions LuaTimeSetScaleCap
---Sets this mod's ceiling on the game time scale, clamped to 0.02..1: the game runs at the lower of it and the scales' product. The audio pitch does not follow it.
---@param scale? number Default 1, which takes it back.
function obm.time.set_scale_cap(scale) end

---@class obm.TimeSettings
---@field scale number
---@field follow_pitch boolean
---@field cap number
---@field look_scale number
---@field paused boolean

-- @bind s_aObmTimeFunctions LuaTimeLocalSettings
---The current mod's contribution to time, pause and look sensitivity.
---@return obm.TimeSettings
function obm.time.local_settings() end

-- @example obm.time.get_scale()
-- @bind s_aObmTimeFunctions LuaTimeGetScale
---The scale in effect, every mod's together.
---@return number
function obm.time.get_scale() end

-- @bind s_aObmTimeGameFunctions LuaTimePause
---Pauses the game and its sound without the pause menu, or releases this pause.
---@param on boolean
function obm.time.pause(on) end

-- @bind s_aObmTimeGameFunctions LuaTimeIsPaused
---@return boolean
function obm.time.is_paused() end

-- @bind s_aObmTimeGameFunctions LuaTimeRealDt
---Real seconds since the last frame, at most 0.25.
---@return number
function obm.time.real_dt() end

-- @bind s_aObmTimeGameFunctions LuaTimeNow
---Real seconds since the port started.
---@return number
function obm.time.now() end

-- @bind s_aObmTimeGameFunctions LuaTimeFrameLimit
---The frame limiter's rate in frames a second: the launcher's Frame rate limit, or the display's refresh rate for Match display.
---@return number
function obm.time.frame_limit() end

---@class obm.physics
obm.physics = {}

-- @bind s_aObmPhysicsFunctions LuaPhysicsRagdoll
---Kills an actor, credited to 47, and throws it along `(fx, fy, fz)`.
---@param ref obm.Ref
---@param fx? number Default 0.
---@param fy? number Default 1.
---@param fz? number Default 0.
---@param force? number Default 25.
---@return boolean
function obm.physics.ragdoll(ref, fx, fy, fz, force) end

---@class obm.camera
obm.camera = {}

-- @bind s_aObmCameraFunctions LuaCameraSetFov
---Scales the field of view, clamped to 0.5..1.75.
---@param scale number
function obm.camera.set_fov(scale) end

-- @bind s_aObmCameraFunctions LuaCameraShake
---@param intensity number
---@param duration? number Default 0.35.
function obm.camera.shake(intensity, duration) end

-- @example obm.camera.get_pose()
-- @bind s_aObmCameraFunctions LuaCameraGetPose
---The camera of the last frame drawn, or nil before the first.
---@return obm.CameraPose?
function obm.camera.get_pose() end

-- @bind s_aObmCameraFunctions LuaCameraSetOverride
---Puts the camera at `(px, py, pz)` looking at `(tx, ty, tz)` until cleared.
---@param px number
---@param py number
---@param pz number
---@param tx number
---@param ty number
---@param tz number
---@param fov_scale? number Default 1.
---@param opts? obm.CameraOverrideOptions
function obm.camera.set_override(px, py, pz, tx, ty, tz, fov_scale, opts) end

-- @bind s_aObmCameraFunctions LuaCameraClearOverride
---Gives the camera back to the game.
function obm.camera.clear_override() end

---@class obm.lights
obm.lights = {}

-- @bind s_aObmLightsFunctions LuaLightsSetGlobal
---Multiplies the world lighting by `(r, g, b)`.
---@param r number
---@param g number
---@param b number
function obm.lights.set_global(r, g, b) end

-- @example obm.lights.set_blackout(false)
-- @bind s_aObmLightsFunctions LuaLightsSetBlackout
---@param on boolean
function obm.lights.set_blackout(on) end

-- @bind s_aObmLightsFunctions LuaLightsSetFlashlight
---A glow at the centre of the screen, drawn only during a blackout.
---@param on boolean
---@param intensity? number Default 0.85.
function obm.lights.set_flashlight(on, intensity) end

-- @bind s_aObmLightsFunctions LuaLightsAddPoint
---Places or updates a point light.
---@param id string
---@param x number
---@param y number
---@param z number
---@param r? number Default 1.0.
---@param g? number Default 0.92.
---@param b? number Default 0.75.
---@param radius? number Default 650, at least 20.
---@param intensity? number Default 2.2.
---@param surface? boolean Light each pixel of static geometry and hide the source marker.
---@return boolean
function obm.lights.add_point(id, x, y, z, r, g, b, radius, intensity, surface) end

-- @bind s_aObmLightsFunctions LuaLightsAddSpot
---Places or updates a spot light along `(dx, dy, dz)`.
---@param id string
---@param x number
---@param y number
---@param z number
---@param dx number
---@param dy number
---@param dz number
---@param r? number Default 1.0.
---@param g? number Default 0.95.
---@param b? number Default 0.85.
---@param radius? number Default 1100, at least 40.
---@param angle? number Half-angle in degrees, default 32, clamped to 5..85.
---@param intensity? number Default 3.0.
---@param surface? boolean Light each pixel of static geometry and hide the source marker.
---@return boolean
function obm.lights.add_spot(id, x, y, z, dx, dy, dz, r, g, b, radius, angle, intensity, surface) end

-- @bind s_aObmLightsFunctions LuaLightsRemove
---@param id string
function obm.lights.remove(id) end

-- @bind s_aObmLightsFunctions LuaLightsClear
---Clear this mod's resources by default. Pass another owner ID or "*" for all mods.
---@param owner? string
function obm.lights.clear(owner) end

-- @bind s_aObmLightsFunctions LuaLightsReset
---Ends the tint, blackout and flashlight; dynamic lights stay.
function obm.lights.reset() end

---@class obm.fx
obm.fx = {}

-- @example obm.fx.highlight(0)
-- @bind s_aObmFxGameFunctions LuaFxHighlight
---Outlines and tints a character this frame; call it from `frame` every frame.
---@param ref obm.Ref
---@param rgb? obm.Rgb Default `0xffffff`.
---@param opts? obm.HighlightOptions
---@return boolean
function obm.fx.highlight(ref, rgb, opts) end

-- @bind s_aObmFxGameFunctions LuaFxSetHighlightStyle
---The highlight style for this frame.
---@param opts obm.HighlightStyle
function obm.fx.set_highlight_style(opts) end

-- @bind s_aObmFxGameFunctions LuaFxHighlightOverlay
---Highlights a character or object this frame as Reprisal does: `fill` blended over its visible parts inside a 2-pixel (at 1080 lines) `outline`. Up to 8 colour pairs a frame.
---@param ref obm.Ref
---@param fill number[] `{ r, g, b, a }`, 0..1.
---@param outline number[] `{ r, g, b, a }`, 0..1.
---@param subobjects? integer[] Sub-object numbers (0 to 31): only those meshes of the object's own prim, none of its children's. Default: the whole object.
---@return boolean
function obm.fx.highlight_overlay(ref, fill, outline, subobjects) end

-- @bind s_aObmFxFunctions LuaFxSetWeather
---Screen-space particles; any other kind stops them.
---@param kind obm.Weather|string
---@param intensity? number Default 1.0, clamped to 0..2.
function obm.fx.set_weather(kind, intensity) end

---@class obm.atmosphere
obm.atmosphere = {}

-- @example obm.atmosphere.set({})
-- @bind s_aObmAtmosphereFunctions LuaAtmosphereSet
---A colour grade; each field is kept from the last call.
---@param opts obm.AtmosphereOptions
function obm.atmosphere.set(opts) end

-- @bind s_aObmAtmosphereFunctions LuaWorldFog
---Distance fog for standalone levels. Pass no arguments to restore scene fog.
---@param start? number Start distance in centimetres
---@param end_distance? number End distance in centimetres
---@param color? integer RGB colour
function obm.atmosphere.fog(start, end_distance, color) end

-- @bind s_aObmAtmosphereFunctions LuaAtmosphereReset
---Ends the grade and restores scene fog.
function obm.atmosphere.reset() end

---@class obm.shader
obm.shader = {}

-- @example obm.shader.set_preset("crt")
-- @bind s_aObmShaderFunctions LuaShaderSetPreset
---A built-in post-process shader; any other name ends the shader.
---@param name obm.ShaderPreset|string
---@param params? number[] Up to 4 numbers.
function obm.shader.set_preset(name, params) end

-- @bind s_aObmShaderFunctions LuaShaderLoadCustom
---A fragment shader from the mods: SPIR-V on Vulkan, MSL on Metal (entry point `PSMain`); none on Direct3D 12.
---@param spv_path? string
---@param msl_path? string
---@param params? number[] Up to 4 numbers.
function obm.shader.load_custom(spv_path, msl_path, params) end

-- @bind s_aObmShaderFunctions LuaShaderClear
---Ends the preset or custom shader.
function obm.shader.clear() end

---@class obm.audio
obm.audio = {}

-- @example obm.audio.playing("ambient")
-- @bind s_aObmAudioFunctions LuaAudioPlaying
---@param emitter string
---@return boolean
function obm.audio.playing(emitter) end

-- @bind s_aObmAudioFunctions LuaAudioPlay
---@param wav_path string
---@param volume? number Default 0.85.
---@param loop? boolean Default false.
---@param emitter? string Scene-local voice name, up to 63 bytes.
---@return boolean started
---@return string? emitter
function obm.audio.play(wav_path, volume, loop, emitter) end

-- @bind s_aObmAudioFunctions LuaAudioPlay3D
---Panned and attenuated against the listener; silent beyond `range`.
---@param wav_path string
---@param x number
---@param y number
---@param z number
---@param range? number Default 1200.
---@param volume? number Default 1.0.
---@param loop? boolean Default false.
---@param emitter? string Scene-local voice name, up to 63 bytes.
---@return boolean started
---@return string? emitter
function obm.audio.play_3d(wav_path, x, y, z, range, volume, loop, emitter) end

-- @bind s_aObmAudioFunctions LuaAudioEmitterGain
---@param emitter string
---@param volume number
---@param fade_seconds? number
---@return boolean
function obm.audio.emitter_gain(emitter, volume, fade_seconds) end

-- @bind s_aObmAudioFunctions LuaAudioStopEmitter
---@param emitter string
---@param fade_seconds? number
---@return boolean
function obm.audio.stop_emitter(emitter, fade_seconds) end

-- @bind s_aObmAudioAttachFunctions LuaAudioAttach
---The named voice follows the object each frame; ref 0 detaches it.
---@param emitter string
---@param ref obm.Ref
---@return boolean
function obm.audio.attach(emitter, ref) end

-- @bind s_aObmAudioAttachFunctions LuaAudioDetach
---@param emitter string
---@return boolean
function obm.audio.detach(emitter) end

---@class obm.music
obm.music = {}

-- @example obm.music.state()
-- @bind s_aObmMusicFunctions LuaMusicState
---@return obm.MusicState?
function obm.music.state() end

-- @bind s_aObmMusicFunctions LuaMusicPlay
---Plays a track as the level's event music.
---@param track string|integer A name such as "Exploration", or 0 to 62.
---@return boolean ok
---@return string? error
function obm.music.play(track) end

-- @bind s_aObmMusicFunctions LuaMusicStop
---@param fade? number Seconds, default 2.
---@return boolean
function obm.music.stop(fade) end

-- @bind s_aObmMusicFunctions LuaMusicPreventAction
---While on, the action music does not start.
---@param on boolean
---@return boolean
function obm.music.prevent_action(on) end

---@class obm.map
obm.map = {}

-- @bind s_aObmMapFunctions LuaMapAddIcon
---@param id string
---@param ref obm.Ref
---@param kind obm.MapIconKindName
---@param override? boolean Replace the object's existing icon until this entry is removed.
---@return boolean ok
---@return string? error
function obm.map.add_icon(id, ref, kind, override) end

-- @bind s_aObmMapFunctions LuaMapAddLabel
---@param id string
---@param ref_or_xyz obm.Ref|{x:number, y:number, z:number}|number[]
---@param text string
---@param color? integer 0xRRGGBB, default white.
---@return boolean ok
---@return string? error
function obm.map.add_label(id, ref_or_xyz, text, color) end

-- @example obm.map.remove("demo")
-- @bind s_aObmMapFunctions LuaMapRemove
---@param id string
---@return boolean
function obm.map.remove(id) end

-- @bind s_aObmMapFunctions LuaMapClear
function obm.map.clear() end

-- @bind s_aObmAudioFunctions LuaAudioSetPitch
---Pitch of game and mod audio, clamped to 0.25..2.5; it stops following the time scale.
---@param scale? number Default 1.
function obm.audio.set_pitch(scale) end

-- @bind s_aObmAudioFunctions LuaAudioSetMusicLayer
---Starts a looping layer, or with `wav_path` `""` fades an existing layer to `volume`.
---@param name string
---@param wav_path? string Default `""`.
---@param volume? number Default 1.0.
---@param fade? number Seconds, default 1.5.
---@return boolean
function obm.audio.set_music_layer(name, wav_path, volume, fade) end

-- @bind s_aObmAudioFunctions LuaAudioStopAll
---Stops all mod voices and layers and resets the pitch.
function obm.audio.stop_all() end

-- @bind s_aObmAudioGameFunctions LuaAudioDuckMusic
---Scales the level's music and the music its emitters play (a club's, a radio's) until called again; music that starts later plays at full volume, so call it every frame while lowered.
---@param music? number 0..1, default 1.
---@param emitters? number 0..1, default `music`.
---@return boolean
function obm.audio.duck_music(music, emitters) end

-- @bind s_aObmAudioGameFunctions LuaAudioSetHighGain
---Lowers the highs of the game's sounds to `gain` (1 is unchanged), as an OpenAL
---low-pass filter's high-frequency gain, easing there over 0.05 s. It lasts until
---called again.
---@param gain number
function obm.audio.set_high_gain(gain) end

---@class obm.models
obm.models = {}

-- @bind s_aObmModelsFunctions LuaModelsReplace
---Draws the meshes of the object `ref`, or of every object whose name contains `pattern`, with a `.glb`; returns how many.
---@param ref_or_pattern obm.Ref|string
---@param glb_path string
---@return integer
function obm.models.replace(ref_or_pattern, glb_path) end

-- @bind s_aObmModelsFunctions LuaModelsClear
---Clear this mod's resources by default. Pass another owner ID or "*" for all mods.
---@param owner? string
function obm.models.clear(owner) end

-- @example obm.models.stats()
-- @bind s_aObmModelsFunctions LuaModelsStats
---@return obm.ModelStats
function obm.models.stats() end

---@class obm.props
obm.props = {}

-- @bind s_aObmPropsFunctions LuaPropsClear
---Clear this mod's resources by default. Pass another owner ID or "*" for all mods.
---@param owner? string
function obm.props.clear(owner) end

-- @bind s_aObmPropsFunctions LuaPropsSpawn
---Places a prop, or updates an existing `id`; rotations in degrees.
---@param id string
---@param glb_path string
---@param x number
---@param y number
---@param z number
---@param rx? number Default 0.
---@param ry? number Default 0.
---@param rz? number Default 0.
---@param scale? number Default 1.
---@param solid? boolean Default true.
---@return boolean
function obm.props.spawn(id, glb_path, x, y, z, rx, ry, rz, scale, solid) end

-- @bind s_aObmPropsFunctions LuaPropsSetTransform
---Moves an existing prop; omitted values take the defaults, not the old ones.
---@param id string
---@param x number
---@param y number
---@param z number
---@param rx? number Default 0.
---@param ry? number Default 0.
---@param rz? number Default 0.
---@param scale? number Default 1.
---@param solid? boolean Default true.
---@return boolean
function obm.props.set_transform(id, x, y, z, rx, ry, rz, scale, solid) end

-- @bind s_aObmPropsFunctions LuaPropsRemove
---@param id string
---@return boolean removed
function obm.props.remove(id) end

-- @example obm.props.list()
-- @bind s_aObmPropsFunctions LuaPropsList
---Every prop in the scene: all mods' props, and projectiles drawn with a model.
---@return obm.Prop[]
function obm.props.list() end

---@class obm.draw3d
obm.draw3d = {}

-- @example obm.draw3d.line(0,0,0,0,100,0)
-- @bind s_aObmDraw3dFunctions LuaDraw3DLine
---Draws a line this frame; with `xray`, over geometry.
---@param x1 number
---@param y1 number
---@param z1 number
---@param x2 number
---@param y2 number
---@param z2 number
---@param rgb? obm.Rgb Default `0xff3030`.
---@param alpha? number Default 1.0.
---@param xray? boolean Default false.
function obm.draw3d.line(x1, y1, z1, x2, y2, z2, rgb, alpha, xray) end

-- @bind s_aObmDraw3dFunctions LuaDraw3DBox
---A box with half-extents `hx, hy, hz`.
---@param cx number
---@param cy number
---@param cz number
---@param hx number
---@param hy number
---@param hz number
---@param rgb? obm.Rgb Default `0x38d0ff`.
---@param alpha? number Default 0.75.
---@param xray? boolean Default false.
function obm.draw3d.box(cx, cy, cz, hx, hy, hz, rgb, alpha, xray) end

-- @bind s_aObmDraw3dFunctions LuaDraw3DSphere
---@param cx number
---@param cy number
---@param cz number
---@param radius number
---@param rgb? obm.Rgb Default `0xffaa20`.
---@param alpha? number Default 0.85.
---@param xray? boolean Default false.
function obm.draw3d.sphere(cx, cy, cz, radius, rgb, alpha, xray) end

-- @bind s_aObmDraw3dFunctions LuaDraw3DCone
---A flat fan on the ground plane along the horizontal part of `(dx, dy, dz)`.
---@param x number
---@param y number
---@param z number
---@param dx number
---@param dy number
---@param dz number
---@param length number
---@param half_angle? number Degrees, default 35.
---@param rgb? obm.Rgb Default `0x38e070`.
---@param alpha? number Default 0.55.
---@param xray? boolean Default false.
function obm.draw3d.cone(x, y, z, dx, dy, dz, length, half_angle, rgb, alpha, xray) end

-- @bind s_aObmDraw3dFunctions LuaDraw3DCircle
---A horizontal ring.
---@param cx number
---@param cy number
---@param cz number
---@param radius number
---@param rgb? obm.Rgb Default `0x38d0ff`.
---@param alpha? number Default 0.9.
---@param xray? boolean Default false.
function obm.draw3d.circle(cx, cy, cz, radius, rgb, alpha, xray) end

-- @bind s_aObmDraw3dFunctions LuaDraw3DAvatar
---A simple 175-unit figure.
---@param x number
---@param y number
---@param z number
---@param yaw? number Radians, default 0.
---@param stride? number The walk phase, default 0.
---@param suit_rgb? obm.Rgb Default `0x1c1e24`.
---@param tie_rgb? obm.Rgb Default `0xc81822`.
---@param gun? boolean Default false.
function obm.draw3d.avatar(x, y, z, yaw, stride, suit_rgb, tie_rgb, gun) end

---@class obm.projectiles
obm.projectiles = {}

-- @bind s_aObmProjectilesFunctions LuaProjectilesSpawn
---@param opts obm.ProjectileOptions
---@return boolean spawned
function obm.projectiles.spawn(opts) end

-- @example obm.projectiles.clear("demo")
-- @bind s_aObmProjectilesFunctions LuaProjectilesClear
---Clear this mod's resources by default. Pass another owner ID or "*" for all mods.
---@param owner? string
function obm.projectiles.clear(owner) end

---@class obm.actions
obm.actions = {}

-- @bind s_aObmActionsFunctions LuaActionsRegister
---Offers an action and calls `fn(id)` when 47 does it; the same id replaces it. In a standalone level it joins the game's own action list, as the campaign's actions do. Elsewhere, or with its own key or binding, it shows `[KEY]  LABEL`.
---@param id string
---@param opts obm.ActionOptions
---@param fn fun(id: string)
---@return boolean registered
function obm.actions.register(id, opts, fn) end

-- @example obm.actions.set_enabled("example",true)
-- @bind s_aObmActionsFunctions LuaActionsEnable
---Enables or disables this mod's action and resets its hold progress.
---@param id string
---@param enabled boolean
---@return boolean found False if this mod has no action with that id.
function obm.actions.set_enabled(id, enabled) end

-- @bind s_aObmActionsFunctions LuaActionsUnregister
---@param id string
function obm.actions.unregister(id) end

-- @bind s_aObmActionsFunctions LuaActionsClear
---Removes all actions.
function obm.actions.clear() end

---@class obm.input
obm.input = {}

-- @example obm.input.is_down("space")
-- @bind s_aObmInputFunctions LuaInputIsDown
---True while the key is held; key names are SDL scancode names (`"F7"`, `"Left Shift"`).
---@param key string
---@return boolean
function obm.input.is_down(key) end

-- @bind s_aObmInputFunctions LuaInputJustPressed
---True during the frame the key went down.
---@param key string
---@return boolean
function obm.input.just_pressed(key) end

-- @bind s_aObmInputGameFunctions LuaInputBindingDown
---True while any key or the button of the binding is held.
---@param id string
---@param mod_id? string Another mod's binding.
---@return boolean
function obm.input.binding_down(id, mod_id) end

-- @bind s_aObmInputGameFunctions LuaInputBindingPressed
---True during the frame the binding went down.
---@param id string
---@param mod_id? string
---@return boolean
function obm.input.binding_pressed(id, mod_id) end

-- @bind s_aObmInputGameFunctions LuaInputBindingReleased
---True during the frame the binding came up.
---@param id string
---@param mod_id? string
---@return boolean
function obm.input.binding_released(id, mod_id) end

-- @bind s_aObmInputGameFunctions LuaInputBindingInfo
---The binding with the player's current keys and button, or nil.
---@param id string
---@param mod_id? string
---@return obm.BindingInfo?
function obm.input.binding_info(id, mod_id) end

-- @bind s_aObmInputGameFunctions LuaInputMouseDelta
---The mouse movement this frame, 0 while the debug overlay or mod UI takes the mouse.
---@return number dx
---@return number dy
function obm.input.mouse_delta() end

-- @bind s_aObmInputGameFunctions LuaInputPadConnected
---@return boolean
function obm.input.pad_connected() end

-- @bind s_aObmInputGameFunctions LuaInputPadAxis
---The axis: -1..1 for the sticks (with the dead zone), 0..1 for the triggers; 0 without a gamepad.
---@param name obm.PadAxis
---@return number
function obm.input.pad_axis(name) end

-- @bind s_aObmInputGameFunctions LuaInputPadDown
---True while an SDL gamepad button (`"a"`, `"leftshoulder"`) is held.
---@param button string
---@return boolean
function obm.input.pad_down(button) end

-- @bind s_aObmInputGameFunctions LuaInputPadPressed
---True during the frame the gamepad button went down.
---@param button string
---@return boolean
function obm.input.pad_pressed(button) end

-- @bind s_aObmInputGameFunctions LuaInputFastDescendPrompt
---While Reprisal's JUMP DOWN prompt applies (the modern controller layout drives 47 from the pad, the modern keyboard and mouse layout from the keyboard, or the Reprisal touch layout drives him, on a ladder, drainpipe or climbing wall, where holding the right stick, the layout's Crouch (Ctrl by default) or the crouch button drops him), the label of that button ("RS", "R3", Crouch's key or mouse button such as "CTRL", or "crouch" on touch) and true when it is a key; else nil.
---@return string|nil label
---@return boolean|nil is_key
function obm.input.fast_descend_prompt() end

-- @bind s_aObmInputGameFunctions LuaInputPointerDown
---True while the left mouse button is held, or a finger is on a touch screen.
---@return boolean
function obm.input.pointer_down() end

-- @bind s_aObmInputGameFunctions LuaInputPointer
---Where the mouse or the last finger is, in the units `obm.hud` draws in. Nil while the mouse turns the camera.
---@return number? x
---@return number? y
function obm.input.pointer() end

-- @bind s_aObmInputGameFunctions LuaInputKeyboardPrompts
---True while the game's prompts name keys, false while they name controller buttons.
---@return boolean
function obm.input.keyboard_prompts() end

-- @bind s_aObmInputGameFunctions LuaInputSetLookScale
---Scales 47's look and aim speed, 0..4; each mod has its own and they multiply.
---@param scale number
function obm.input.set_look_scale(scale) end

---@class obm.hud
obm.hud = {}

-- @bind s_aObmHudGameFunctions LuaHudSuspicionMeter
---The game's suspicion bar, 0 to 100, as its health and suspicion display fills it.
---@return number
function obm.hud.suspicion_meter() end

-- @bind s_aObmHudGameFunctions LuaHudCrosshairShown
---Whether the game shows its crosshair.
---@return boolean
function obm.hud.crosshair_shown() end

-- @example obm.hud.size()
-- @bind s_aObmHudFunctions LuaHudSize
---The game picture's size in HUD pixels.
---@return obm.HudSize
function obm.hud.size() end

-- @bind s_aObmHudFunctions LuaHudWeaponIcon
---Draw the current item sprite centered in the supplied box, or the named item template's. Returns true if available.
---@param x number
---@param y number
---@param width number
---@param height number
---@param template? string An item template name, for an item 47 does not hold.
---@param alpha? number Default 1.
---@return boolean?
function obm.hud.weapon_icon(x, y, width, height, template, alpha) end

-- @bind s_aObmHudFunctions LuaHudItemSilhouette
---A white side view of the held item's own 3D model, centred on `x, y` and
---fitted to the box, or of the item template named once 47 has held it. Its
---longest side runs across: a weapon with the muzzle right and the grip
---down, anything else showing the side that fills the box best, with its
---handle or thicker end left and a blade's back up. Returns true and the
---picture's width and height when drawn.
---@param x number
---@param y number
---@param width number
---@param height number
---@param template? string An item template name.
---@param alpha? number Default 1.
---@return boolean drawn
---@return number? width
---@return number? height
function obm.hud.item_silhouette(x, y, width, height, template, alpha) end

-- @bind s_aObmHudFunctions LuaHudFloorplan
---Draw the walkable floor or the current pause map on a camera-oriented circular radar.
---@param x number
---@param y number
---@param radius number Screen pixels.
---@param range number World units from 47 to the rim.
---@param color integer RGB.
---@param alpha? number
---@param offset_x? number Where 47 sits relative to the centre, in pixels, for a radar that looks ahead. Default 0.
---@param offset_y? number Default 0.
---@param use_map? boolean Use the level's map geometry and colours when available. Default false.
function obm.hud.floorplan(x, y, radius, range, color, alpha, offset_x, offset_y, use_map) end

-- @bind s_aObmHudFunctions LuaHudRect
---@param x number
---@param y number
---@param w number
---@param h number
---@param rgb obm.Rgb
---@param alpha? number Default 1.
function obm.hud.rect(x, y, w, h, rgb, alpha) end

-- @bind s_aObmHudFunctions LuaHudRectOutline
---@param x number
---@param y number
---@param w number
---@param h number
---@param rgb obm.Rgb
---@param alpha? number Default 1.
---@param thickness? number Default 1.5.
function obm.hud.rect_outline(x, y, w, h, rgb, alpha, thickness) end

-- @bind s_aObmHudFunctions LuaHudBand
---The game's dark band with red rules.
---@param x number
---@param y number
---@param w number
---@param h number
---@param alpha? number Default 1.
function obm.hud.band(x, y, w, h, alpha) end

---@alias obm.HudFont boolean|"condensed"|"body"|"heavy"

-- @bind s_aObmHudFunctions LuaHudText
---Text in one of the HUD fonts: `true` or `"condensed"` (Barlow Condensed
---SemiBold), `false` or `"body"` (Barlow Medium), or `"heavy"`, Reprisal's
---lettering (Barlow Condensed Bold at nine tenths of its width).
---@param x number
---@param y number
---@param size number Pixels.
---@param rgb obm.Rgb
---@param alpha number
---@param text string
---@param font? obm.HudFont|integer Default true.
---@param shadow? boolean Default true.
function obm.hud.text(x, y, size, rgb, alpha, text, font, shadow) end

-- @bind s_aObmHudFunctions LuaHudTextSize
---The text's size in pixels; works anywhere.
---@param size number
---@param text string
---@param font? obm.HudFont|integer Default true.
---@return number w
---@return number h
function obm.hud.text_size(size, text, font) end

-- @bind s_aObmHudFunctions LuaHudLine
---@param x1 number
---@param y1 number
---@param x2 number
---@param y2 number
---@param rgb obm.Rgb
---@param alpha? number Default 1.
---@param thickness? number Default 1.5.
function obm.hud.line(x1, y1, x2, y2, rgb, alpha, thickness) end

-- @bind s_aObmHudFunctions LuaHudCircle
---@param cx number
---@param cy number
---@param radius number
---@param rgb obm.Rgb
---@param alpha? number Default 1.
---@param filled? boolean Default true.
---@param thickness? number Default 1.5.
---@param segments? integer Default 0: the renderer chooses from the radius.
function obm.hud.circle(cx, cy, radius, rgb, alpha, filled, thickness, segments) end

-- @bind s_aObmHudFunctions LuaHudArc
---A stroked arc; angles in degrees, 0 to the right, growing clockwise.
---@param cx number
---@param cy number
---@param radius number
---@param from number
---@param to number
---@param rgb obm.Rgb
---@param alpha? number Default 1.
---@param thickness? number Default 1.5.
---@param segments? integer Default 32.
function obm.hud.arc(cx, cy, radius, from, to, rgb, alpha, thickness, segments) end

-- @bind s_aObmHudFunctions LuaHudPolygon
---3 to 64 points. Filled takes any simple polygon, convex or not, in either
---winding; an outline is closed and stroked inside the shape.
---@param points number[] `{ x1, y1, x2, y2, ... }`
---@param rgb obm.Rgb
---@param alpha? number Default 1.
---@param filled? boolean Default true.
---@param thickness? number Default 1.5.
function obm.hud.polygon(points, rgb, alpha, filled, thickness) end

-- @bind s_aObmHudFunctions LuaHudGradientRect
---A rectangle whose opacity runs from left to right.
---@param x number
---@param y number
---@param w number
---@param h number
---@param rgb obm.Rgb
---@param left_alpha number
---@param right_alpha number
---@param vertical? boolean When true, use the two opacities at the top and bottom instead.
function obm.hud.gradient_rect(x, y, w, h, rgb, left_alpha, right_alpha, vertical) end

-- @bind s_aObmHudFunctions LuaHudRadialGradient
---A ring between two radii whose opacity runs from the inner edge to the outer one; `inner` 0 fills the disc.
---@param x number
---@param y number
---@param inner number
---@param outer number
---@param rgb obm.Rgb
---@param inner_alpha number
---@param outer_alpha number
---@param segments? integer Default 64.
function obm.hud.radial_gradient(x, y, inner, outer, rgb, inner_alpha, outer_alpha, segments) end

-- @bind s_aObmHudFunctions LuaHudPushClip
---Shows later HUD drawing only inside the rectangle (and any clip already pushed) until `obm.hud.pop_clip()`. The edges snap to the nearest screen pixel, so clips that meet leave no gap.
---@param x number
---@param y number
---@param w number
---@param h number
function obm.hud.push_clip(x, y, w, h) end

-- @bind s_aObmHudFunctions LuaHudPopClip
---Ends the latest `obm.hud.push_clip`. Clips still pushed when `hud_draw` returns are removed.
function obm.hud.pop_clip() end

-- @bind s_aObmHudFunctions LuaHudIcon
---One of the port's HUD icons centred on `x, y`.
---@param name obm.HudIcon
---@param x number
---@param y number
---@param size number Half-size.
---@param options? obm.HudIconOptions
function obm.hud.icon(name, x, y, size, options) end

-- @bind s_aObmHudFunctions LuaHudProgressBar
---A bar filled to `frac` (0..1).
---@param x number
---@param y number
---@param w number
---@param h number
---@param frac number
---@param fg? obm.Rgb Default `0xc81822`.
---@param bg? obm.Rgb Default `0x18181b`.
---@param alpha? number Default 0.9.
function obm.hud.progress_bar(x, y, w, h, frac, fg, bg, alpha) end

-- @bind s_aObmHudFunctions LuaHudLoadImage
---Loads a PNG; the same path returns the same image. Works anywhere.
---@param png_path string
---@return obm.HudImage?
function obm.hud.load_image(png_path) end

-- @bind s_aObmHudFunctions LuaHudImage
---Draws a loaded image.
---@param id integer
---@param x number
---@param y number
---@param w number
---@param h number
---@param alpha? number Default 1.
function obm.hud.image(id, x, y, w, h, alpha) end

-- @bind s_aObmHudFunctions LuaHudImageRegion
---Draw a rectangle of a loaded image. Source coordinates are in image pixels.
---@param id integer
---@param x number
---@param y number
---@param w number
---@param h number
---@param sx number
---@param sy number
---@param sw number
---@param sh number
---@param angle? number Clockwise degrees around the centre.
---@param alpha? number Default 1.
---@param rgb? obm.Rgb Tint, default white.
function obm.hud.image_region(id, x, y, w, h, sx, sy, sw, sh, angle, alpha, rgb) end

-- @bind s_aObmHudFunctions LuaHudSnapshot
---Copies part of the game picture into an image: the scene only, without the HUD and mod drawings. The copy is taken from the picture the coming frame draws, so a camera set this frame (`obm.camera.set_override`) is in it; `image_ready` turns true once it is taken. Taking the same name again replaces that image's picture and keeps its id. `nil` past 32 images. Works anywhere.
---@param name string Per mod.
---@param x number
---@param y number
---@param w number
---@param h number
---@param opts? obm.SnapshotOptions
---@return obm.HudImage?
function obm.hud.snapshot(name, x, y, w, h, opts) end

-- @bind s_aObmHudFunctions LuaHudImageReady
---`true` once an image has a picture: a loaded PNG, or a snapshot that has been taken. Works anywhere.
---@param id integer
---@return boolean
function obm.hud.image_ready(id) end

-- @bind s_aObmHudFunctions LuaHudIconTarget
---The game's target icon.
---@param x number
---@param y number
---@param size number
---@param alpha? number Default 1.
function obm.hud.icon_target(x, y, size, alpha) end

-- @bind s_aObmHudFunctions LuaHudWorldToScreen
---The screen point of a world point: `sx, sy, true` on screen, `nil, nil, false` otherwise; test `on_screen`. Works anywhere.
---@param x number
---@param y number
---@param z number
---@return number sx
---@return number sy
---@return boolean on_screen
function obm.hud.world_to_screen(x, y, z) end

-- @bind s_aObmHudFunctions LuaHudLogicalToScreen
---A point of the game's 512 x 448 logical screen in HUD pixels. Works anywhere.
---@param x number
---@param y number
---@return number sx
---@return number sy
function obm.hud.logical_to_screen(x, y) end

-- @bind s_aObmHudFunctions LuaHudPlace
---Where a box of w x h goes so that mods' boxes do not overlap: each corner keeps a stack that starts clear of the game's HUD and grows away from the corner, one box after another in the mods' draw order. Call it in hud_draw every frame the box shows.
---@param w number
---@param h number
---@param corner? "top_left"|"top_right"|"bottom_left"|"bottom_right" Default "top_right".
---@return number x
---@return number y
function obm.hud.place(w, h, corner) end

-- @bind s_aObmHudFunctions LuaHudEdgeShift
---How far, in logical pixels, the corner HUD elements move out with widescreen anchoring.
---@return number
function obm.hud.edge_shift() end

-- @bind s_aObmHudFunctions LuaHudGameHudShown
---True while the game draws its own HUD.
---@return boolean
function obm.hud.game_hud_shown() end

---@class obm.HudPrompt
---@field text string The prompt in capitals.
---@field kind "action"|"pickup"|"drop"|"container"
---@field action string What it does: "door", "strangle", "push", "keyhole", "pickup", "change_clothes", "human_shield", "release", "drag_body", "drop_body", "hide", "grab", "place", "retrieve", "exit_keyhole", "exit_closet", "talk", "cancel" or "action".
---@field selected boolean The focused entry of an open list.
---@field open boolean The list is held open.
---@field more boolean A closed list with further choices.
---@field key? string The key, with keyboard and mouse prompts.
---@field pad? string The PS2 button name ("cross", "circle", "square", "triangle", ...).
---@field button? string The controller's own label ("A", "RB"), or nil for a PlayStation symbol.
---@field hold? boolean With the modern pad layout: the button acts when held (the disguise, dragging a body, placing or retrieving).
---@field x? number The object's world position, when the prompt is about a person or an item.
---@field y? number
---@field z? number
---@field person? boolean

-- @bind s_aObmHudGameFunctions LuaHudActions
---The game's interaction prompts now: the action list (its first entry, every entry while held open, or with the modern pad layout one entry per button), the pickup list, the open container list, and the drop prompt while 47 drags a body.
---@param all_drops? boolean Also the drop prompt for a held item.
---@return obm.HudPrompt[]
function obm.hud.actions(all_drops) end

-- @bind s_aObmHudFunctions LuaHudPreview
---True when the port runs with `OPENBLOOD_HUD_PREVIEW=1`.
---@return boolean
function obm.hud.preview() end

-- @bind s_aObmHudFunctions LuaHudSetVanillaVisible
---Hides or shows a stock HUD element.
---@param element obm.HudElement
---@param visible boolean
function obm.hud.set_vanilla_visible(element, visible) end

-- @bind s_aObmHudGameFunctions LuaHudVanillaVisible
---False when a mod has hidden the element.
---@param element obm.HudElement
---@return boolean
function obm.hud.vanilla_visible(element) end

-- @bind s_aObmHudGameFunctions LuaHudSetOsdVisible
---The game's whole on-screen display, as the cheat menu's Show OSD switches it.
---@param on boolean
function obm.hud.set_osd_visible(on) end

-- @bind s_aObmHudGameFunctions LuaHudOsdVisible
---@return boolean
function obm.hud.osd_visible() end

-- @bind s_aObmHudGameFunctions LuaHudWeaponDisplay
---Whether the game's HUD draws its weapon display, and whether that display shows an item (it draws only then).
---@return boolean drawn
---@return boolean showing_item
function obm.hud.weapon_display() end

-- @bind s_aObmHudGameFunctions LuaHudViewReticle
---When Reprisal's view reticle shows: 47 alive, no weapon crosshair, the crosshair option on and not forced off, and not reloading.
---@return boolean
function obm.hud.view_reticle() end

-- @bind s_aObmHudGameFunctions LuaHudOsdSound
---Stops the HUD's current sound and plays sound `id` of the game's HUD sound set (EOSDSound) once, as the game's HUD does; the looped sounds (20 and 21, the binoculars' zoom) also play once. Ids outside the set are ignored.
---@param id integer
function obm.hud.osd_sound(id) end

---@class obm.InstinctObject
---@field ref integer
---@field category "object"|"climbable"
---@field dist number Between 47's origin and the object's.
---@field subobjects? integer[] The mesh sub-objects to highlight; nil for all.

---@class obm.InstinctState
---@field cut_sequence boolean A cut sequence camera runs.
---@field camera boolean 47's camera is in a mode other than third or first person (scope, keyhole, closet, binoculars and the other scripted cameras).
---@field map boolean The map is open.
---@field pickup boolean The pickup menu is open.
---@field injecting boolean 47 uses the syringe on an item.
---@field touch boolean The touch controls are in use.
---@field input boolean 47's input control takes input.

---@class obm.InstinctDuckEntry
---@field [1] string The sound object's name.
---@field volume number Times what the music controller gives it; 1 restores it.
---@field all? boolean Every sound object of that name, not only the first.

---@class obm.instinct
obm.instinct = {}

-- @bind s_aObmInstinctFunctions LuaInstinctObjects
---The objects Instinct shows now, nearest first: the trackers of objects with an action, security cameras, explosion controllers and bomb places, as the objects file corrects them, within `range` of 47. Characters are the caller's (`obm.world.actors`).
---@param range? number Default 1000 (InstinctModeRange).
---@return obm.InstinctObject[]
function obm.instinct.objects(range) end

-- @example obm.instinct.state()
-- @bind s_aObmInstinctFunctions LuaInstinctState
---What refuses Instinct now, or nil without 47.
---@return obm.InstinctState?
function obm.instinct.state() end

-- @bind s_aObmInstinctFunctions LuaInstinctSound
---Stops the HUD's current sound and plays Reprisal's Instinct sound for turning on (HUD sound 16) or off (17).
---@param on boolean
function obm.instinct.sound(on) end

-- @bind s_aObmInstinctFunctions LuaInstinctDuckEmitters
---After `obm.audio.duck_music(music, emitters)`, lowers the level's sound objects of the given names further, as Reprisal's Instinct does on M00 and M01.
---@param entries obm.InstinctDuckEntry[]
---@param music? number 0..1, default 1.
---@param emitters? number 0..1, default `music`.
function obm.instinct.duck_emitters(entries, music, emitters) end

---@class obm.gaze
obm.gaze = {}

-- @example obm.gaze.target()
-- @bind s_aObmGazeFunctions LuaGazeTarget
---The object 47 gazes at, the geom its highlight goes on (an objects file entry's model for a linked action) and that model's sub-objects to highlight (nil for all); nil when nothing is gazed at or the interaction mod's gaze option is off. The highlight is nil for 47's own items and for an entry with `"gaze_highlight": false`.
---@return integer? gazed
---@return integer? highlight
---@return integer[]? subobjects
function obm.gaze.target() end

-- @bind s_aObmGazeFunctions LuaGazePickup
---The pickup menu's selected object (its first entry while it is closed) and whether the menu is open, or nil.
---@return integer? ref
---@return boolean? open
function obm.gaze.pickup() end

---@class obm.ui
obm.ui = {}

-- @bind s_aObmUiFunctions LuaUiSetVisible
---Sets this mod’s request for the shared UI. It stays visible while any mod requests it.
---@param on boolean
function obm.ui.set_visible(on) end

-- @example obm.ui.is_visible()
-- @bind s_aObmUiFunctions LuaUiIsVisible
---Shared visibility by default, or an individual mod's request when given its ID.
---@param owner? string
---@return boolean
function obm.ui.is_visible(owner) end

-- @bind s_aObmUiFunctions LuaUiBeginWindow
---True when the window is open and not collapsed; call `end_window` whatever it returns.
---@param title string
---@param x? number Default 32.
---@param y? number Default 32.
---@param w? number Default 380.
---@param h? number Default 420.
---@return boolean
function obm.ui.begin_window(title, x, y, w, h) end

-- @bind s_aObmUiFunctions LuaUiEndWindow
function obm.ui.end_window() end

-- @bind s_aObmUiFunctions LuaUiText
---@param text string
function obm.ui.text(text) end

-- @bind s_aObmUiFunctions LuaUiSeparator
function obm.ui.separator() end

-- @bind s_aObmUiGameFunctions LuaUiTextDisabled
---@param text string
function obm.ui.text_disabled(text) end

-- @bind s_aObmUiGameFunctions LuaUiTextWrapped
---@param text string
function obm.ui.text_wrapped(text) end

-- @bind s_aObmUiFunctions LuaUiSameLine
---Puts the next widget on the same line.
---@param offset? number Pixels from the window's left edge when not 0, default 0.
---@param spacing? number Default -1.
function obm.ui.same_line(offset, spacing) end

-- @bind s_aObmUiFunctions LuaUiButton
---True the frame it is clicked.
---@param label string
---@return boolean
function obm.ui.button(label) end

-- @bind s_aObmUiGameFunctions LuaUiSmallButton
---True the frame it is clicked.
---@param label string
---@return boolean
function obm.ui.small_button(label) end

-- @bind s_aObmUiFunctions LuaUiCheckbox
---@param label string
---@param value boolean
---@return boolean new_value
---@return boolean changed
function obm.ui.checkbox(label, value) end

-- @bind s_aObmUiGameFunctions LuaUiSliderFloatFormat
---@param label string
---@param value number
---@param min number
---@param max number
---@param format? string Default `"%.3f"`; one float conversion (f, e or g), anything else is replaced by the default.
---@return number new_value
---@return boolean changed
function obm.ui.slider_float(label, value, min, max, format) end

-- @bind s_aObmUiGameFunctions LuaUiSliderInt
---@param label string
---@param value integer
---@param min integer
---@param max integer
---@return integer new_value
---@return boolean changed
function obm.ui.slider_int(label, value, min, max) end

-- @bind s_aObmUiGameFunctions LuaUiCombo
---@param label string
---@param index integer 1-based.
---@param items string[]
---@return integer new_index
---@return boolean changed
function obm.ui.combo(label, index, items) end

-- @bind s_aObmUiGameFunctions LuaUiSetNextItemWidth
---@param pixels number
function obm.ui.set_next_item_width(pixels) end

-- @bind s_aObmUiGameFunctions LuaUiCollapsingHeader
---True while the section is expanded.
---@param label string
---@param open? boolean The first state, default false.
---@return boolean
function obm.ui.collapsing_header(label, open) end

-- @bind s_aObmUiGameFunctions LuaUiOpenPopup
---@param id string
function obm.ui.open_popup(id) end

-- @bind s_aObmUiGameFunctions LuaUiBeginPopup
---True while the popup is open; draw it before `end_popup`.
---@param id string
---@return boolean
function obm.ui.begin_popup(id) end

-- @bind s_aObmUiGameFunctions LuaUiEndPopup
function obm.ui.end_popup() end

-- @bind s_aObmUiGameFunctions LuaUiClosePopup
function obm.ui.close_popup() end

-- @bind s_aObmUiGameFunctions LuaUiBeginDisabled
---Greys out and blocks the widgets until `end_disabled`.
---@param disabled? boolean Default true.
function obm.ui.begin_disabled(disabled) end

-- @bind s_aObmUiGameFunctions LuaUiEndDisabled
function obm.ui.end_disabled() end

-- @bind s_aObmUiGameFunctions LuaUiInputText
---A text field.
---@param label string
---@param text? string
---@param max_length? integer Default 63.
---@return string new_text
---@return boolean changed
function obm.ui.input_text(label, text, max_length) end

-- @bind s_aObmUiGameFunctions LuaUiCopyToClipboard
---True when the text is on the system clipboard.
---@param text string
---@return boolean
function obm.ui.copy_to_clipboard(text) end

---@class obm.TaskInfo
---@field id integer
---@field running boolean
---@field owner string
---@field paused boolean
---@field stack? string
---@field wait "seconds"|"real_seconds"|"frames"|"event"|"none"
---@field event? obm.Event
---@field left number

---Functions that run across frames, resumed just before `frame` fires.
---@class obm.task
obm.task = {}

---Schedule one call after a delay in game seconds.
---@param seconds number
---@param fn function
---@param ... any
---@return integer id
function obm.task.after(seconds, fn, ...) end

---Repeat once per interval in game seconds until cancelled or the callback returns false.
---@param seconds number
---@param fn function
---@param ... any
---@return integer id
function obm.task.every(seconds, fn, ...) end

---Wait for the first truthy result or a timeout in real seconds.
---@param predicate fun(): any
---@param timeout? number
---@return any value
---@return string? reason
function obm.task.wait_until(predicate, timeout) end

-- @bind s_aTaskFunctions LuaTaskWaitEvent
---Resume with the next engine event arguments on the next task pass.
---@param event obm.Event
---@return any ...
function obm.task.wait_event(event) end

-- @bind s_aTaskFunctions LuaTaskRun
---Starts `fn(...)` as a task at once; its id. At most 32 per mod and 128 in all.
---@param fn fun(...): any
---@param ... any Arguments forwarded to fn.
---@return integer
function obm.task.run(fn, ...) end

-- @bind s_aTaskFunctions LuaTaskWait
---Inside a task: waits for that much game time (0 by default: the next frame).
---@param seconds? number
function obm.task.wait(seconds) end

-- @bind s_aTaskFunctions LuaTaskWaitReal
---Inside a task: waits for that much real time.
---@param seconds? number
function obm.task.wait_real(seconds) end

-- @bind s_aTaskFunctions LuaTaskWaitFrames
---Inside a task: waits for `n` frames (1 by default), counting paused frames.
---@param n? integer
function obm.task.wait_frames(n) end

-- @bind s_aTaskFunctions LuaTaskCancel
---True when one of this mod's tasks had that id and is now stopped.
---@param id integer
---@return boolean
function obm.task.cancel(id) end

-- @example obm.task.list()
-- @bind s_aTaskFunctions LuaTaskList
---This mod's tasks.
---@param owner? string
---@return obm.TaskInfo[]
function obm.task.list(owner) end

---@class obm.json
obm.json = {}

-- @example obm.json.encode({score=42})
-- @bind s_aJsonFunctions LuaJsonEncode
---`value` as JSON text, indented when `pretty` is true.
---@param value any
---@param pretty? boolean
---@return string
function obm.json.encode(value, pretty) end

-- @bind s_aJsonFunctions LuaJsonDecode
---The value, or nil and a message for text that is not JSON.
---@param text string
---@return any
---@return string? error
function obm.json.decode(text) end

---@class obm.locale
obm.locale = {}

-- @bind s_aLocaleFunctions LuaLocaleGet
---The loaded scene's text for a key such as `"AllLevels/Interface/Buttons/Yes"`, or nil.
---@param key string
---@return string?
function obm.locale.get(key) end

-- @example obm.locale.language()
-- @bind s_aLocaleFunctions LuaLocaleLanguage
---The language of the game's text: `"en"`.
---@return string
function obm.locale.language() end

---@class obm.MenuButton
---@field index integer
---@field name string
---@field label string
---@field enabled boolean
---@field focused boolean

---The open menu window, as menu_changed reports it.
---@class obm.MenuWindow
---@field window string
---@field subwindow? string
---@field dialog boolean
---@field depth integer

---@class obm.Menu
---@field window string
---@field subwindow? string
---@field dialog boolean
---@field depth integer
---@field buttons obm.MenuButton[]

---@class obm.MissionOutcome
---@field result "complete"|"fail"
---@field reason string
---@field mission string
---@field screen string
---@field window? string

---@class obm.menu
obm.menu = {}

-- @example obm.menu.current()
-- @bind s_aObmMenuFunctions LuaMenuCurrent
---The open menu window and its buttons, or nil when none is open.
---@return obm.Menu?
function obm.menu.current() end

-- @bind s_aObmMenuFunctions LuaMenuSelect
---Focuses a button of the open menu and presses Select on it; by index, element name, label or part of a label.
---@param button integer|string
---@return boolean ok
---@return string? error
function obm.menu.select(button) end

-- @bind s_aObmMenuFunctions LuaMenuBack
---Presses Back in the open menu.
---@return boolean ok
---@return string? error
function obm.menu.back() end

-- @bind s_aObmMenuFunctions LuaMenuPause
---Opens the pause menu as Start does, when the game allows it.
---@return boolean ok
---@return string? error
function obm.menu.pause() end

-- @bind s_aObmMenuFunctions LuaMenuResume
---Closes the pause menu as Start does.
---@return boolean ok
---@return string? error
function obm.menu.resume() end

---@class obm.cutscene
obm.cutscene = {}

-- @example obm.cutscene.playing()
-- @bind s_aObmCutsceneFunctions LuaCutscenePlaying
---Whether an in-engine cut sequence plays, and whether the player could skip it.
---@return boolean playing
---@return boolean skippable
function obm.cutscene.playing() end

-- @bind s_aObmCutsceneFunctions LuaCutsceneSkip
---Skips the cut sequences the player could skip.
---@return boolean ok
---@return string? error
function obm.cutscene.skip() end

---@class obm.debug
obm.debug = {}

-- @example obm.debug.inspect({score=42})
---Render data as text with depth and cycle detection.
---@param value any
---@return string
function obm.debug.inspect(value) end

-- @bind diagnostics Resources
---Inspect usage for this mod, another ID or "*" for totals.
---@param owner? string
---@return obm.Resources
function obm.debug.resources(owner) end

-- @bind diagnostics Profile
---Time a synchronous function in the Mods overlay and return its results.
---@param name string
---@param fn function
---@param ... any
---@return any ...
function obm.debug.profile(name, fn, ...) end

-- @bind s_aObmDebugFunctions LuaDebugAddTab
---Adds a tab to the F1 debug overlay, drawn by `fn` each frame it is shown.
---@param title string
---@param fn fun()
---@return obm.Subscription
function obm.debug.add_tab(title, fn) end

-- @bind s_aObmDebugFunctions LuaDebugOpen
---Opens the overlay, on the mod tab named `title` if given.
---@param title? string
function obm.debug.open(title) end

-- @bind s_aObmDebugFunctions LuaDebugClose
function obm.debug.close() end

-- @bind s_aObmDebugFunctions LuaDebugIsOpen
---@return boolean
function obm.debug.is_open() end

---@class obm.DevTask
---@field owner string
---@field id integer
---@field wake_frame integer
---@field running boolean
---@field source "eval"|"run"

---@class obm.DevView
---@field rooms? boolean Room volumes with their names; the one the camera is in is white.
---@field openings? boolean The openings between rooms, red while a door hides what is behind.
---@field nav? boolean Where people can walk; red where they cannot get to from 47's place.
---@field people? boolean What people are doing, their tension and the way they are walking.
---@field sight? boolean How far and wide people and cameras see, colored by tension, and what each last noticed.
---@field xray? boolean Draw the lines over the walls.
---@field range? number How far from the camera to draw, 3000 by default.

---@class obm.DevLogOptions
---@field since? integer
---@field tail? integer
---@field limit? integer
---@field contains? string

---Developer tools are available to all in-game scripts. Server operations require a running debug server.
---@class obm.dev
obm.dev = {}

-- @example obm.dev.frame()
-- @bind s_aDevFunctions LuaDevFrame
---The number of frames the game has completed.
---@return integer
function obm.dev.frame() end

-- @bind s_aDevFunctions LuaDevWait
---Inside a task: waits until `n` more frames have completed (1 by default).
---@param n? integer
function obm.dev.wait(n) end

-- @bind s_aDevFunctions LuaDevWaitUntil
---Inside a task: calls `fn` at the start of each frame until its first result is truthy, and returns its results; nil after `max_frames` (600 by default).
---@param fn fun(): any
---@param max_frames? integer
---@return any
function obm.dev.wait_until(fn, max_frames) end

-- @bind s_aDevFunctions LuaDevRun
---Starts `fn(...)` as a background task; its id.
---@param fn fun(...): any
---@param ... any
---@return integer
function obm.dev.run(fn, ...) end

-- @bind s_aDevFunctions LuaDevTasks
---The unfinished tasks.
---@return obm.DevTask[]
function obm.dev.tasks() end

-- @bind s_aDevFunctions LuaDevCancel
---True when a task with that id was stopped.
---@param id integer
---@return boolean
function obm.dev.cancel(id) end

-- @bind s_aDevFunctions LuaDevPause
---Holds the game at the start of its next frame. Needs `--debug-server`.
function obm.dev.pause() end

-- @bind s_aDevFunctions LuaDevResume
---Lets the game run. Needs `--debug-server`.
function obm.dev.resume() end

-- @bind s_aDevFunctions LuaDevIsPaused
---@return boolean
function obm.dev.is_paused() end

-- @bind s_aDevFunctions LuaDevStep
---Pauses and lets `n` frames run (1 by default). Inside a task it waits for them; elsewhere it returns the frame they end on. Needs `--debug-server`.
---@param n? integer
---@return integer?
function obm.dev.step(n) end

-- @bind s_aDevFunctions LuaDevPress
---Holds an input for `frames` ticks from now (1 by default) at `value` (1 by default); the number of lines added. `name` is a pad input such as `"cross"` or `"lefty"`, a mouse input such as `"mouseleft"`, or an SDL key name such as `"E"`: the game's controls, `obm.input` and prompts with a `key` all read it.
---@param name string
---@param frames? integer
---@param value? number
---@return integer
function obm.dev.press(name, frames, value) end

-- @bind s_aDevFunctions LuaDevKey
---Presses and releases the key `name` (an SDL key name such as `"Escape"`, `"Return"` or `"Down"`) through SDL's event queue, for the screens that read SDL events: the launcher's settings over the game and the F12 console. The game's own controls and mods read the keyboard state; use `obm.dev.press` for those.
---@param name string
function obm.dev.key(name) end

-- @bind s_aDevFunctions LuaDevInput
---Adds input script lines, `FROM TO NAME [VALUE [PERIOD PULSE]]` with ticks counted from now; the number added.
---@param lines string
---@return integer
function obm.dev.input(lines) end

-- @bind s_aDevFunctions LuaDevClearInput
function obm.dev.clear_input() end

-- @bind s_aDevFunctions LuaDevInputTick
---@return integer
function obm.dev.input_tick() end

-- @bind s_aDevFunctions LuaDevScreenshot
---Writes the last presented frame as a PNG; the path, or nil and a message.
---With `window`, the next frame as the window shows it, with what mods draw over the game.
---@param path? string
---@param window? boolean
---@return string? path
---@return string? error
function obm.dev.screenshot(path, window) end

-- @bind s_aDevFunctions LuaDevLog
---Lines from the captured log, and the sequence number to pass as `since` next.
---@param opts? obm.DevLogOptions
---@return { lines: table[], next: integer }
function obm.dev.log(opts) end

-- @bind s_aDevFunctions LuaDevStats
---Frame-time average and worst over `frames` (60 by default), and the last frame's timings and draw counts.
---@param frames? integer
---@return obm.DevStats
function obm.dev.stats(frames) end

-- @bind s_aDevFunctions LuaDevModSave
---Omit `key` to list the mod's sorted save keys, or supply it to read one value.
---@overload fun(mod_id: string): string[]
---@param mod_id string
---@param key? string
---@return any value
---@return obm.StorageReadStatus? status As in `obm.storage.read` when reading a key.
function obm.dev.mod_save(mod_id, key) end

-- @bind s_aDevFunctions LuaDevStatus
---The table the debug server's `/status` returns.
---@return obm.DevStatus
function obm.dev.status() end

-- @bind s_aDevFunctions LuaDevStates
---The debug save states.
---@return obm.DevState[]
function obm.dev.states() end

-- @bind s_aDevFunctions LuaDevSaveState
---Queues a debug save state for the start of the next frame.
---@param name string
function obm.dev.save_state(name) end

-- @bind s_aDevFunctions LuaDevLoadState
---Queues loading a debug save state at the start of the next frame.
---@param name string
function obm.dev.load_state(name) end

-- @bind s_aDevFunctions LuaDevDeleteState
---Queues deleting a debug save state at the start of the next frame.
---@param name string
function obm.dev.delete_state(name) end

-- @bind s_aDevFunctions LuaDevSettings
---The effective configuration.
---@return table<string,any>
function obm.dev.settings() end

-- @bind s_aDevFunctions LuaDevSetSetting
---True when the setting at `path` took `value`. It applies now and is not saved.
---@param path string
---@param value boolean|integer|number|string
---@return boolean
function obm.dev.set_setting(path, value) end

-- @bind s_aDevFunctions LuaDevPixel
---r, g, b of a pixel of the last presented frame, or nil and a message.
---@param x integer
---@param y integer
---@return integer|nil r
---@return integer|string|nil g
---@return integer? b
function obm.dev.pixel(x, y) end

-- @bind s_aDevFunctions LuaDevCompare
---The difference of two PNGs of the same size, or nil and a message.
---@param png_a string
---@param png_b string
---@return { mean: number, max: integer, differing: integer, width: integer, height: integer }?
---@return string? error
function obm.dev.compare(png_a, png_b) end

-- @bind s_aDevFunctions LuaDevTrace
---Switches an OPENBLOOD_TRACE_* log at runtime: true, false, or a level.
---@param name string
---@param value? boolean|integer|string
function obm.dev.trace(name, value) end

-- @bind s_aDevFunctions LuaDevTraces
---The traces that switch at runtime; `value` is nil when off.
---@return { name: string, env: string, value: string? }[]
function obm.dev.traces() end

-- @bind s_aDevFunctions LuaDevEnv
---The globals of a running mod or its level's mission script, for a test that reads or sets them; nil when no such mod runs.
---@param mod string
---@return table?
function obm.dev.env(mod) end

-- @bind s_aViewFunctions LuaDevView
---Draws the level's structure over the game: `true` for everything, `false` for nothing, or a table with the parts wanted. Stays on between levels. Returns what is shown.
---@param what? obm.DevView|boolean
---@return obm.DevView
function obm.dev.view(what) end

-- @bind s_aDevFunctions LuaDevFreezeAi
---Stops the frame update of every person but 47 and the crowd steering.
---@param on boolean
function obm.dev.freeze_ai(on) end

-- @bind s_aDevFunctions LuaDevNoclip
---47 flies through walls with the movement keys; true when on.
---@param on boolean
---@return boolean
function obm.dev.noclip(on) end

-- @bind s_aDevFunctions LuaDevFreeCam
---Pauses the game and flies the camera with the movement keys and the mouse; true when on.
---@param on boolean
---@return boolean
function obm.dev.freecam(on) end

-- @bind s_aDevFunctions LuaDevRestartMission
---Queues a load of the current scene; true when queued.
---@return boolean
function obm.dev.restart_mission() end

-- @bind s_aDevFunctions LuaDevSeed
---Seeds the game's random numbers now and after each scene load; nil stops reseeding.
---@param n? integer
function obm.dev.seed(n) end

-- @bind s_aDevFunctions LuaDevMemory
---Lua heap by mod, the engine heap and its pools, in bytes.
---@return { lua: table?, heap: table, pools: table[] }
function obm.dev.memory() end

-- @bind s_aDevFunctions LuaDevDump
---`value` as indented JSON text.
---@param value any
---@return string
function obm.dev.dump(value) end

-- @bind s_aDevFunctions LuaDevQuit
---Quits as closing the window does.
function obm.dev.quit() end

---@class obm.cheats
obm.cheats = {}

-- @example obm.cheats.get()
-- @bind s_aObmCheatsFunctions LuaCheatsGet
---The engine's cheat switches.
---@return obm.Cheats
function obm.cheats.get() end

-- @bind s_aObmCheatsFunctions LuaCheatsSet
---Sets the fields present in `patch`; they stay until changed.
---@param patch obm.CheatsPatch
function obm.cheats.set(patch) end

---@class obm.save
obm.save = {}

-- @bind s_aObmSaveFunctions LuaSaveCanQuickSave
---True in a mission where the pause menu would allow a save.
---@return boolean
function obm.save.can_quick_save() end

-- @bind s_aObmSaveFunctions LuaSaveQuickSave
---Saves to the quick save slot at the start of the next frame.
---@return boolean allowed
function obm.save.quick_save() end

-- @bind s_aObmSaveFunctions LuaSaveQuickLoad
---Loads the quick save slot at the start of the next frame, also when 47 has died.
---@return boolean allowed
function obm.save.quick_load() end

---@class obm.SaveSlot
---@field slot integer|"quick"
---@field empty boolean
---@field loadable boolean
---@field level? integer
---@field mission? string
---@field name? string
---@field time? string

-- @example obm.save.slots()
-- @bind s_aSaveFunctions LuaSaveSlots
---The pause-menu save slots of the active profile, and how many more saves the difficulty allows (-1 for no limit).
---@return obm.SaveSlot[] slots
---@return integer saves_left
function obm.save.slots() end

-- @bind s_aSaveFunctions LuaSaveLast
---The newest save of the running mission, the quick save included, or nil.
---@return obm.SaveSlot?
function obm.save.last() end

-- @bind s_aSaveFunctions LuaSaveSave
---Saves to the slot at the start of the next frame, as the pause menu does; true when allowed.
---@param slot integer
---@param name? string
---@return boolean allowed
function obm.save.save(slot, name) end

-- @bind s_aSaveFunctions LuaSaveLoad
---Loads the slot at the start of the next frame, as the pause menu does; true when allowed. "quick" is the quick save, if it fits the running mission.
---@param slot integer|"quick"
---@return boolean allowed
function obm.save.load(slot) end

-- @bind s_aSaveFunctions LuaSaveSetData
---Keeps `value` for this mod and writes it into each game save from now on; nil removes it.
---@param value any
function obm.save.set_data(value) end

-- @bind s_aSaveFunctions LuaSaveGetData
---This mod's value, as set or as read from the last loaded save.
---@return any
function obm.save.get_data() end

-- @bind s_aSaveFunctions LuaSaveKeep
---Keeps a value in every save. `save` returns it whenever the game is saved; `load` gets it back after that save is loaded, once the scene is in place, and is not called for a save without it.
---@param key string
---@param save fun(): any
---@param load fun(value: any)
function obm.save.keep(key, save, load) end

-- @bind s_aSaveFunctions LuaSaveLoading
---True while a loaded save's scene starts, until `game_loaded`: a script can leave out what only a new mission needs.
---@return boolean
function obm.save.loading() end

---@class obm.movies
obm.movies = {}

-- @example obm.movies.playing()
-- @bind s_aObmMoviesFunctions LuaMoviesPlaying
---@return boolean
function obm.movies.playing() end

-- @bind s_aObmMoviesFunctions LuaMoviesSkipIntros
---Skips the logo movies before the main menu, plays them, or with nil follows the launcher's setting.
---@param on boolean?
function obm.movies.skip_intros(on) end

-- @bind s_aObmMoviesFunctions LuaMoviesSkip
---In a `movie_start` listener, skips that movie.
---@return boolean
function obm.movies.skip() end

---@class obm.ghost
obm.ghost = {}

-- @bind s_aObmGhostFunctions LuaGhostClear
---Clear this mod's resources by default. Pass another owner ID or "*" for all mods.
---@param owner? string
function obm.ghost.clear(owner) end

-- @bind s_aObmGhostFunctions LuaGhostStartRecord
---Starts recording 47's position every 0.1 s, up to 3,600 frames.
function obm.ghost.start_record() end

-- @bind s_aObmGhostFunctions LuaGhostStopRecord
---Stops recording and returns the frames.
---@return obm.GhostFrame[]
function obm.ghost.stop_record() end

-- @bind s_aObmGhostFunctions LuaGhostPlay
---Plays frames as a figure with a name plate.
---@param id string
---@param frames obm.GhostFrame[]
---@param opts? obm.GhostOptions
---@return boolean
function obm.ghost.play(id, frames, opts) end

-- @bind s_aObmGhostFunctions LuaGhostSetPose
---Places a figure; its facing and walk follow its movement between calls.
---@param id string
---@param x number
---@param y number
---@param z number
---@param label? string Default: the id.
---@param rgb? obm.Rgb Default `0x38d0ff`.
---@param armed? boolean Default false.
---@return boolean
function obm.ghost.set_pose(id, x, y, z, label, rgb, armed) end

-- @example obm.ghost.remove("demo")
-- @bind s_aObmGhostFunctions LuaGhostRemove
---@param id string
function obm.ghost.remove(id) end

---@class obm.net
obm.net = {}

-- @example obm.net.allowed()
-- @bind s_aObmNetFunctions LuaNetAllowed
---True when the player allowed mod networking.
---@return boolean
function obm.net.allowed() end

-- @bind s_aObmNetFunctions LuaNetOpen
---Binds this mod's UDP socket to `port` on all interfaces.
---@param port? integer Default 0.
---@return boolean
function obm.net.open(port) end

-- @bind s_aObmNetFunctions LuaNetSend
---Sends a datagram of at most 1,400 bytes to a numeric IPv4 address or `"localhost"`.
---@param host string
---@param port integer
---@param data string
---@return boolean sent
function obm.net.send(host, port, data) end

-- @bind s_aObmNetFunctions LuaNetPoll
---The next waiting packet, or nil when none is waiting: test `data`.
---@return string? data
---@return string host
---@return integer port
function obm.net.poll() end

-- @bind s_aObmNetFunctions LuaNetClose
---Closes this mod's socket.
function obm.net.close() end

---@class obm.contracts
obm.contracts = {}

-- @example obm.contracts.list()
-- @bind s_aObmContractsFunctions LuaContractsList
---The contracts in `contracts/*.json`.
---@return obm.Contract[]
function obm.contracts.list() end

-- @bind s_aObmContractsFunctions LuaContractsActive
---The active contract, or nil.
---@return obm.Contract?
function obm.contracts.active() end

-- @bind s_aObmContractsFunctions LuaContractsStart
---Makes a contract active.
---@param id string
---@return boolean
function obm.contracts.start(id) end

-- @bind s_aObmContractsFunctions LuaContractsClear
---No active contract.
function obm.contracts.clear() end

-- @bind s_aObmContractsFunctions LuaContractsSave
---Writes `contracts/<id>.json`.
---@param contract obm.ContractDraft
---@return boolean saved
---@return string? id
function obm.contracts.save(contract) end

-- @bind s_aObmContractsFunctions LuaContractsDelete
---@param id string
---@return boolean deleted
function obm.contracts.delete(id) end

---@class obm.scripts
obm.scripts = {}

---What an `obm.scripts.hook_api` handler returns to skip the call with a result of 0.
---@type string
obm.scripts.BLOCK = "__OBM_BLOCK__"

-- @example obm.scripts.list()
-- @bind s_aObmScriptsFunctions LuaScriptsList
---The scripts loaded in the scene.
---@return obm.SceneScript[]
function obm.scripts.list() end

-- @bind s_aObmScriptsFunctions LuaScriptsSend
---Sends the message named `msg` to the object. A new name is registered for the session; false once the
---game's 1,024-name table is full.
---@param ref obm.Ref
---@param msg string
---@param sender? obm.Ref Default 0.
---@return boolean sent
function obm.scripts.send(ref, msg, sender) end

-- @bind s_aObmScriptsFunctions LuaScriptsOnMessage
---Calls `fn` for each message named `msg` (`"*"` for all) delivered to a script; returning false blocks it.
---@param msg string
---@param fn fun(ev: obm.ScriptMessage): boolean?
---@return obm.Subscription
function obm.scripts.on_message(msg, fn) end

-- @bind s_aObmScriptsFunctions LuaScriptsHookApi
---Calls `fn` each time a scene script calls the interface `name`. Return nil to let the call run, `obm.scripts.BLOCK` to skip it, or a value to use as its result.
---@overload fun(name: string, fn: fun(call: obm.ScriptCall): any): obm.Subscription
---@param name string
---@param opts obm.HookApiOptions
---@param fn fun(call: obm.ScriptCall): any
---@return obm.Subscription
function obm.scripts.hook_api(name, opts, fn) end

-- @bind s_aObmScriptsFunctions LuaScriptsDisable
---Stops the named scripts or the given object’s script until disconnected or reloaded.
---@param name_or_ref string|obm.Ref
---@return obm.Subscription
function obm.scripts.disable(name_or_ref) end

-- @bind s_aObmScriptsFunctions LuaScriptsReplace
---Runs Lua in place of each script with that name loaded from now on.
---@param name string
---@param def obm.ScriptReplacement
---@return obm.Subscription
function obm.scripts.replace(name, def) end

-- @bind s_aObmScriptsFunctions LuaApiSignature
---The result letter and one letter per parameter, and whether `obm.api` can call it; nil for an unknown name.
---@param name string
---@return string? letters
---@return boolean? callable
function obm.scripts.signature(name) end

---The scene scripts' interfaces by name, such as `obm.api.Silevelcontrol__Getdifficulty()`.
---@type table<string, fun(...: integer|number|string|boolean|nil): integer|number|nil>
obm.api = {}

---@class obm.DocumentOptions
---@field default? any
---@field scope? "mod"|"profile"|"campaign"|"save"
---@field compress? boolean
---@field normalize? fun(value:any):any

---@class obm.TriggerOptions
---@field id string
---@field position obm.Position
---@field radius? number Required for spheres.
---@field half_extents? obm.Position Required for boxes.
---@field actors? obm.Ref[]|"all"|fun():obm.Ref[] Defaults to the player.
---@field filter? fun(ref:obm.Ref):boolean
---@field once? boolean
---@field on_enter? fun(actor:obm.Ref,zone:obm.Zone)
---@field on_exit? fun(actor:obm.Ref,zone:obm.Zone)

---@class obm.GoalOptions
---@field id string
---@field title? string
---@field required? number
---@field optional? boolean
---@field briefing? boolean Also allocate an in-game briefing slot.
---@field depends? string[] IDs of earlier goals.
---@field on_change? fun(goal:obm.Goal)
---@field on_complete? fun(goal:obm.Goal)

---@class obm.CameraPathOptions
---@field ease? string|fun(t:number):number
---@field spline? boolean
---@field collision? boolean|number
---@field smooth? boolean
---@field hold? boolean
---@field on_complete? fun()

---@class obm.Keyframe
---@field ease? string|fun(t:number):number
---@field position obm.Position
---@field target obm.Position
---@field fov? number
---@field duration? number Seconds from the previous keyframe.

---@class obm.VoiceOptions
---@field stream? boolean
---@field on_complete? fun(voice:obm.Voice)
---@field attach? obm.Ref
---@field position? obm.Position
---@field range? number
---@field volume? number
---@field group? string
---@field loop? boolean

---@class obm.MotionOptions
---@field collide? boolean
---@field on_hit? fun(hit:obm.RaycastHit,ref:obm.Ref)

---@class obm.ClipOptions: obm.AnimOptions
---@field weight? number
---@field mask? integer
---@field pose? table<integer,number>
---@field on_complete? fun(clip:obm.Clip)
---@field on_interrupt? fun(clip:obm.Clip,reason:string)
---@field layer? "upper"|"body"
---@field fade? number

---@class obm.animation
obm.animation = {}

---@class obm.assets
obm.assets = {}

---@class obm.commands
obm.commands = {}

---@class obm.effects
obm.effects = {}

---@class obm.entity
obm.entity = {}

---@class obm.exports
obm.exports = {}

---@class obm.files
obm.files = {}

---@class obm.imports
obm.imports = {}

---@class obm.LinkOptions
---@field cost? number
---@field both? boolean
---@field tag? string

---@class obm.RouteOptions
---@field keymask? integer
---@field stopping_distance? number
---@field respect_reservations? boolean
---@field clearance? number
---@field max_cost? number
---@field accept? fun(point:obm.PathPoint):boolean
---@field allow_link? fun(link:obm.LinkOptions):boolean

---@class obm.navigation
obm.navigation = {}

---@class obm.objectives
obm.objectives = {}

---@class obm.resources
obm.resources = {}

---@class obm.trigger
obm.trigger = {}

-- @bind s_aObmAiActorFunctions LuaAnimationClip
---@param ref obm.Ref
---@param name string|integer Animation name or exact engine sequence ID.
---@param seconds? number Blend duration in seconds.
---@param weight? number
---@param mask? integer
---@param pose? table<integer,number>
---@return number? frame
---@return number? blend_seconds
---@return integer? sequence
---@return integer? last_frame
function obm.ai.clip(ref, name, seconds, weight, mask, pose) end

---@param child obm.Ref
---@param parent obm.Ref
---@param offset? obm.Position
---@return obm.Subscription?
---@return string?
function obm.animation.attach(child, parent, offset) end

-- @example obm.animation.play(0,"idle")
---@param ref obm.Ref
---@param name string
---@param opts? obm.ClipOptions
---@return obm.Clip?
---@return string?
function obm.animation.play(ref, name, opts) end

-- @example obm.assets.preload("mod.json")
---@param path string
---@param kind? "image"|"json"|"bytes"
---@return any
---@return string?
function obm.assets.preload(path, kind) end

---@param path string
---@return boolean
---@return string?
function obm.assets.unload(path) end

---@param name string
---@param volume number
---@param seconds? number
function obm.audio.group(name, volume, seconds) end

---@param tracks table[]
---@param loop? boolean
---@return {stop:fun(self:table)}
function obm.audio.playlist(tracks, loop) end

---@param path string
---@param opts? obm.VoiceOptions
---@return obm.Voice?
---@return string?
function obm.audio.start(path, opts) end

---@param points obm.Keyframe[]
---@param opts? obm.CameraPathOptions
---@return obm.Subscription
function obm.camera.path(points, opts) end

function obm.camera.stop() end

---@param ref obm.Ref
---@param offset obm.Position
---@param fov? number
---@param collision? boolean|number
---@return obm.Subscription
function obm.camera.track(ref, offset, fov, collision) end

-- @example obm.commands.complete("help")
---@param prefix string
---@return string[]
function obm.commands.complete(prefix) end

---@param name string
---@param fn fun(args:string):any
function obm.commands.register(name, fn) end

---@param line string
---@return any
---@return string?
function obm.commands.run(line) end

-- @bind watcher Evaluate
---@param expression string
---@param owner? string Inspect another loaded mod by ID.
---@return any
---@return string?
function obm.debug.evaluate(expression, owner) end

-- @bind watcher Listeners
---@param owner? string
---@return {owner:string,event:string,priority:integer,source:string}[]
function obm.debug.listeners(owner) end

-- @bind watcher Profiler
---@param sources? boolean
---@return {owner:string,name:string,calls:integer,ms:number,allocated:integer,freed:integer}[]
function obm.debug.profiler(sources) end

-- @bind watcher Watch
---Reloads an active mod when one of its scripts changes, and an animation when its `animations/*.anm` file does.
---@param enabled? boolean
---@return boolean
function obm.debug.watch_files(enabled) end

---@param image obm.HudImage
---@param p obm.Position
---@param size number
---@param seconds number
---@param normal? obm.Position
---@return obm.Subscription
function obm.effects.decal(image, p, size, seconds, normal) end

---@param opts obm.Environment
function obm.effects.environment(opts) end

-- @example obm.effects.fade(0.1,0,0)
---@param seconds number
---@param from number
---@param to number
---@param color? integer
---@return obm.Subscription
function obm.effects.fade(seconds, from, to, color) end

---@param origin obm.Position
---@param velocities obm.Vec3[]
---@param opts? obm.ParticleOptions
---@return obm.Subscription
function obm.effects.particles(origin, velocities, opts) end

---@param value obm.Ref|string
---@return obm.Entity?
---@return string?
function obm.entity.get(value) end

-- @example obm.exports.register("example",function() return 42 end)
-- @bind published Publish
---@param name string
---@param fn function
function obm.exports.register(name, fn) end

---@param path string
---@param mod? string
---@return any
---@return string?
function obm.files.json(path, mod) end

-- @example obm.files.list("")
-- @bind files Files
---@param dir? string
---@param mod? string
---@return string[]
function obm.files.list(dir, mod) end

-- @bind files Read
---@param path string
---@param mod? string
---@return string?
---@return string?
function obm.files.read(path, mod) end

-- @bind s_aObmHudFunctions LuaHudBatch
---@param commands table[]
function obm.hud.batch(commands) end

-- @bind images UnloadImage
---@param id integer
---@return boolean
function obm.hud.unload_image(id) end

-- @bind imported Call
---@param id string
---@param name string
---@param ... any
---@return any
function obm.imports.call(id, name, ...) end

---@param id string
---@return table<string,function>?
---@return string?
function obm.imports.get(id) end

-- @example obm.imports.names("openblood.speedrun_hud")
-- @bind imported Names
---@param id string
---@return string[]?
function obm.imports.names(id) end

---@param key string
---@param values? table
---@return string
function obm.locale.format(key, values) end

---@param code string
---@param messages table<string,string>
function obm.locale.register(code, messages) end

---@param code? string
function obm.locale.select(code) end

-- @example obm.navigation.draw({})
---@param path obm.PathPoint[]
---@param color? integer
function obm.navigation.draw(path, color) end

---@param from obm.Position
---@param to obm.Position
---@param opts? obm.RouteOptions
---@return obm.PathPoint[]?
---@return number|string
function obm.navigation.path(from, to, opts) end

---@param from obm.Position
---@param to obm.Position
---@param maxCost? number
---@param opts? obm.RouteOptions
---@return boolean
---@return number|string
function obm.navigation.reachable(from, to, maxCost, opts) end

---@return boolean
function obm.objectives.complete() end

---@param def obm.GoalOptions
---@return obm.Goal?
---@return string?
function obm.objectives.create(def) end

-- @example obm.objectives.get("demo")
---@param id string
---@return obm.Goal?
function obm.objectives.get(id) end

---@param ref obm.Ref
---@param force obm.Position
---@param seconds number
---@param mass? number
---@param opts? obm.MotionOptions
---@return boolean
---@return string|obm.Subscription? reasonOrContactListener
function obm.physics.apply_force(ref, force, seconds, mass, opts) end

-- @example obm.physics.overlap(obm.vec3(0,0,0),100)
---@param center obm.Position
---@param radius number
---@param kind? string
---@return obm.QueryResult[]
function obm.physics.overlap(center, radius, kind) end

---@param from obm.Position
---@param to obm.Position
---@return obm.RaycastHit?
---@return string?
function obm.physics.raycast(from, to) end

---@param ref obm.Ref
---@param velocity obm.Position
---@param opts? obm.MotionOptions
---@return boolean
---@return string|obm.Subscription? reasonOrContactListener
function obm.physics.set_velocity(ref, velocity, opts) end

---@param ref obm.Ref
---@return obm.Vec3?
---@return number? mass
function obm.physics.velocity(ref) end

---@param seed integer
---@return obm.Random
function obm.random(seed) end

---@param key string
---@param mod? string
---@return boolean
function obm.resources.clear(key, mod) end

-- @example obm.resources.list(true)
---@param conflicts? boolean
---@return {key:string,owner:string,priority:number,active:boolean,conflict:boolean,order:integer,value:string,source?:string}[]
function obm.resources.list(conflicts) end

---@param value? number
---@return number
function obm.resources.priority(value) end

-- @bind s_aSaveFunctions LuaSaveScope
---@return string?
---@return string?
function obm.save.scope() end

---@param def {initial:string,states:table<string,table>}
---@return obm.Machine
function obm.state_machine(def) end

---@param key string
---@param opts? obm.DocumentOptions
---@return obm.Document?
---@return string?
function obm.storage.open(key, opts) end

-- @bind s_aTaskFunctions LuaTaskPause
---@param id integer
---@param paused boolean
---@param owner? string
---@return boolean
function obm.task.pause(id, paused, owner) end

---@return obm.Timeline
function obm.timeline() end

---@param def obm.TriggerOptions
---@return obm.Zone
function obm.trigger.box(def) end

-- @example obm.trigger.get("demo")
---@param id string
---@return obm.Zone?
function obm.trigger.get(id) end

---@param def obm.TriggerOptions
---@return obm.Zone
function obm.trigger.sphere(def) end

-- @bind widgets Colored
---@param color integer
---@param text string
function obm.ui.colored(color, text) end

-- @bind widgets Image
---@param id integer
---@param width? number
---@param height? number
function obm.ui.image(id, width, height) end

---@param index integer
---@param count integer
---@param columns? integer
---@return integer?
---@return boolean
function obm.ui.navigate(index, count, columns) end

---@param items function[]
function obm.ui.row(items) end

-- @bind widgets Table
---@param id string
---@param headers string[]
---@param rows table[]
function obm.ui.table(id, headers, rows) end

-- @bind widgets Tabs
---@param id string
---@param labels string[]
---@param active? integer
---@return integer
function obm.ui.tabs(id, labels, active) end

---@class obm.Document
local Document = {}

---@param backup? integer
---@return any
---@return string?
function Document:read(backup) end

---@param value any
---@return boolean
---@return string?
function Document:write(value) end

---@return boolean
---@return string?
function Document:delete() end

---@param transform fun(old:any):any
---@return boolean
---@return any
function Document:update(transform) end

---@param backup? integer
---@return boolean
---@return string?
function Document:restore(backup) end

---@class obm.Random
local Random = {}

---@return number
function Random:next() end

---@param low integer
---@param high integer
---@return integer
function Random:integer(low, high) end

---@param list table
---@return table
function Random:shuffle(list) end

---@class obm.Entity
---@field ref obm.Ref
local Entity = {}

---@return obm.WorldObject?
function Entity:info() end

---@return boolean
function Entity:valid() end

---@return obm.Vec3?
function Entity:position() end

---@param p obm.Vec3
---@param yaw? number
---@return boolean
---@return string?
function Entity:move(p, yaw) end

---@return obm.Entity?
function Entity:parent() end

---@return obm.Entity[]
function Entity:children() end

---@param fn fun(entity:obm.Entity)
---@return obm.Subscription
function Entity:on_removed(fn) end

---@class obm.Clip
---@field done boolean
---@field opts obm.ClipOptions
---@field sequence? integer
---@field ref obm.Ref
---@field name string
local Clip = {}

---@param weight number
---@param mask? integer
---@param pose? table<integer,number>
---@return boolean
function Clip:mix(weight, mask, pose) end

---@param seconds number
---@return boolean
function Clip:blend(seconds) end

---@return boolean
function Clip:stop() end

---@class obm.Voice
---@field id string
local Voice = {}

---@param volume number
---@param seconds? number
---@return boolean
function Voice:fade(volume, seconds) end

---@param seconds? number
---@return boolean
function Voice:stop(seconds) end

---@class obm.Zone
---@field id string
local Zone = {}

---@return boolean
function Zone:remove() end

---@param point obm.Position
---@return boolean
function Zone:contains(point) end

---@class obm.Goal
---@field id string
---@field title string
---@field progress number
---@field required number
---@field complete boolean
---@field optional boolean
local Goal = {}

---@param amount? number
---@return boolean
function Goal:advance(amount) end

---@return boolean
function Goal:available() end

---Remove the Lua goal. Native briefing entries last until scene unload.
---@return boolean
function Goal:remove() end

---@class obm.Machine
---@field current string
local Machine = {}

---@param name string
---@param ... any
---@return boolean
function Machine:transition(name, ...) end

---@param event string
---@param ... any
---@return any
function Machine:dispatch(event, ...) end

---@class obm.Timeline
---@field elapsed number
---@field duration number
---@field paused boolean
---@field pause fun(self:obm.Timeline,value?:boolean):obm.Timeline
---@field seek fun(self:obm.Timeline,seconds:number):obm.Timeline
---@field skip fun(self:obm.Timeline):obm.Timeline
---@field id? integer
local Timeline = {}

---@param fn function
---@param ... any
---@return obm.Timeline
function Timeline:call(fn, ...) end

---@param seconds number
---@return obm.Timeline
function Timeline:wait(seconds) end

---@return boolean
function Timeline:stop() end

---@return obm.Timeline
---@param from? number
function Timeline:play(from) end

-- @bind s_aDynamicsFunctions LuaCreateNode
---Create a group or duplicate an existing node under a group.
---@param name string
---@param parent? obm.Ref
---@param clone? obm.Ref
---@param recursive? boolean Copy a whole subtree.
---@return obm.Ref?
function obm.world.create_node(name, parent, clone, recursive) end

-- @bind s_aDynamicsFunctions LuaDestroyNode
---Delete a dynamic node.
---@param ref obm.Ref
---@return boolean
function obm.world.destroy_node(ref) end

-- @bind s_aDynamicsFunctions LuaReparent
---@param ref obm.Ref
---@param parent? obm.Ref
---@return boolean
function obm.world.reparent(ref, parent) end

-- @bind s_aDynamicsFunctions LuaComponents
---@param ref obm.Ref
---@return obm.Components?
function obm.world.components(ref) end

-- @bind s_aDynamicsFunctions LuaBoneLink
---Omit the offset to detach.
---@param child obm.Ref
---@param parent obm.Ref
---@param bone integer
---@param x? number
---@param y? number
---@param z? number
---@return boolean
function obm.world.bone_link(child, parent, bone, x, y, z) end

-- @bind s_aDynamicsFunctions LuaRigidMotion
---Returns velocity and total mass for an initialized body.
---@param ref obm.Ref
---@param x? number
---@param y? number
---@param z? number
---@param impulse? boolean
---@return number?
---@return number?
---@return number?
---@return number?
function obm.world.rigid_motion(ref, x, y, z, impulse) end

-- @bind s_aDynamicsFunctions LuaSphereCast
---@param x number
---@param y number
---@param z number
---@param x2 number
---@param y2 number
---@param z2 number
---@param radius number
---@param height? number
---@param depth? number
---@return obm.CastHit?
function obm.world.sphere_cast(x, y, z, x2, y2, z2, radius, height, depth) end

---@param name string
---@param opts? {position?:obm.Position,parent?:obm.Ref,clone?:obm.Ref,yaw?:number,recursive?:boolean}
---@return obm.Entity?
---@return string?
function obm.entity.create(name, opts) end

---@return obm.Components?
function Entity:components() end

---@param parent? obm.Ref
---@return boolean
---@return string?
function Entity:set_parent(parent) end

---@return boolean
---@return string?
function Entity:destroy() end

---@param name string
---@param parent? obm.Ref
---@param recursive? boolean
---@return obm.Entity?
---@return string?
function Entity:clone(name, parent, recursive) end

---@param child obm.Ref
---@param parent obm.Ref
---@param bone integer
---@param offset? obm.Position
---@return obm.Subscription?
---@return string?
function obm.animation.bone(child, parent, bone, offset) end

---@param from obm.Position
---@param to obm.Position
---@param radius number|obm.Vec3 Sphere radius or ellipsoid radii.
---@return obm.CastHit?
---@return string?
function obm.physics.cast(from, to, radius) end

---@param ref obm.Ref
---@param force obm.Position
---@return boolean
---@return string?
function obm.physics.impulse(ref, force) end

---@param ref obm.Ref
---@param fn fun(hit:table,ref:obm.Ref)
---@return obm.Subscription
function obm.physics.on_collision(ref, fn) end

-- @bind s_aObmAudioFunctions LuaAudioTime
---Current position and duration in seconds.
---@param id string
---@param seek? number
---@return number?
---@return number?
function obm.audio.playback(id, seek) end

-- @bind s_aObmAudioFunctions LuaAudioStream
---Stream PCM16 WAV from an unpacked or ZIP mod.
---@param path string
---@param volume? number
---@param loop? boolean
---@param emitter? string
---@return boolean
---@return string?
function obm.audio.stream(path, volume, loop, emitter) end

---@param seek? number
---@return number?
---@return number?
function Voice:time(seek) end

---@param shots table[]
---@param onComplete? fun()
---@return obm.Subscription
function obm.camera.sequence(shots, onComplete) end

---Convert errors and unsuccessful results into false and a reason.
---@param fn function
---@param ... any
---@return boolean
---@return ...any
function obm.try(fn, ...) end

---@param label? string
---@return obm.Scope
function obm.scope(label) end

---@param filter? string
---@return obm.ScopeInfo[]
function obm.debug.scopes(filter) end

---@class obm.Owned
---@field active boolean
---@field value any
---@field disconnect fun(self:obm.Owned):boolean

---@class obm.Scope
---@field info obm.ScopeInfo
---@field closed boolean
local Scope = {}

---Run a callback with automatic ownership of created resources.
---@param fn function
---@param ... any
---@return ...any
function Scope:run(fn, ...) end

---Dispose a dependent handle before its parent.
---@param value any
---@param dispose? function
---@param parent? obm.Owned
---@return obm.Owned
function Scope:own(value, dispose, parent) end

---@generic T
---@param value T
---@param dispose? fun(value:T)
---@return T
function Scope:add(value, dispose) end

---@return boolean
function Scope:disconnect() end

---@class obm.inventory
obm.inventory = {}

-- @example obm.inventory.find("key")
---@param template string|integer
---@return obm.InventoryItem?
function obm.inventory.find(template) end

---@class obm.LoadoutEntry
---@field template string
---@field remaining? integer
---@field equip? boolean

---@param items (string|obm.LoadoutEntry)[]
---@return obm.Ref[]?
---@return string?
function obm.inventory.loadout(items) end

---@class obm.Choice
---@field event? string
---@field to? string|fun(data:table,graph:obm.Graph):string?
---@field when? fun(data:table,graph:obm.Graph):boolean
---@field action? fun(data:table,graph:obm.Graph)

---@class obm.GraphNode
---@field text? string
---@field choices? obm.Choice[]
---@field enter? fun(data:table,graph:obm.Graph)
---@field exit? fun(data:table,graph:obm.Graph)

---@class obm.GraphDef
---@field start string
---@field nodes table<string,obm.GraphNode>
---@field complete? fun(data:table,graph:obm.Graph)

-- @example obm.dialogue.tree({start="hi",nodes={hi={text="Hello"}}})
---@param def obm.GraphDef
---@param data? table
---@return obm.Graph
function obm.dialogue.tree(def, data) end

---@param def obm.GraphDef
---@param data? table
---@return obm.Quest
function obm.quest(def, data) end

---@class obm.Graph
---@field id? string
---@field node? obm.GraphNode
---@field data table
local Graph = {}

---@return obm.Choice[]
function Graph:choices() end

---@param index? integer
---@return boolean
---@return string?
function Graph:choose(index) end

---@class obm.Quest: obm.Graph
local Quest = {}

---@param event string
---@return boolean
---@return string?
function Quest:advance(event) end

---@class obm.ScenarioDef
---@field goals? obm.GoalOptions[]
---@field quests? table<string,obm.GraphDef>
---@field zones? obm.TriggerOptions[]
---@field events? table<string,function>
---@field mission? obm.MissionDef

---@class obm.Scenario
---@field scope obm.Scope
---@field goals table<string,obm.Goal>
---@field chains table<string,obm.Quest>
---@field mission? obm.Mission
---@field disconnect fun(self:obm.Scenario):boolean

---@param def obm.ScenarioDef
---@return obm.Scenario?
---@return string?
function obm.mission.scenario(def) end

---@class obm.Behaviour
---@field interrupt fun(self:obm.Behaviour,reason?:string):boolean
---@field disconnect fun(self:obm.Behaviour):boolean
---@field tick fun(self:obm.Behaviour):boolean|"running"
---@field reset fun(self:obm.Behaviour)

---@param tree table|function
---@param context? table
---@return obm.Behaviour
function obm.ai.behaviour(tree, context) end

---@class obm.ScheduleEntry
---@field at number
---@field run fun(ref:obm.Ref)
---@field leave? fun(ref:obm.Ref)

---@param ref obm.Ref
---@param entries obm.ScheduleEntry[]
---@param clock? fun():number
---@return obm.Subscription
function obm.ai.schedule(ref, entries, clock) end

---@class obm.Spawner: obm.Scope
---@field spawn fun(self:obm.Spawner,point?:obm.Position):obm.Entity?,string?
---@field reset fun(self:obm.Spawner)

---@param def {name:string,clone?:obm.Ref,parent?:obm.Ref,position?:obm.Position,limit?:integer}
---@return obm.Spawner
function obm.entity.spawner(def) end

---@class obm.Checkpoint
---@field reset fun(self:obm.Checkpoint):boolean,string?

---@param refs obm.Ref[]
---@param opts? {capture?:function,restore?:function,reset?:function}
---@return obm.Checkpoint
function obm.checkpoint(refs, opts) end

---@class obm.sync
obm.sync = {}

---@class obm.SyncPacket
---@field base? integer
---@field removed? (string|integer)[]
---@field channel string
---@field seq integer
---@field state table

---@class obm.Channel
---@field delta fun(self:obm.Channel,base:obm.SyncPacket):obm.SyncPacket
---@field reconnect fun(self:obm.Channel,peer:any,packet:obm.SyncPacket):boolean,string?
---@field interpolate fun(self:obm.Channel,a:table,b:table,t:number):table
---@field state table
---@field snapshot fun(self:obm.Channel):obm.SyncPacket
---@field receive fun(self:obm.Channel,peer:any,packet:obm.SyncPacket):boolean,string?
---@field send fun(self:obm.Channel,host:string,port:integer):boolean,string?
---@field forget fun(self:obm.Channel,peer:any)
---@field predict fun(self:obm.Channel,input:table,reduce:fun(state:table,input:table)):integer
---@field reconcile fun(self:obm.Channel,peer:any,packet:obm.SyncPacket,ack:integer):boolean,string?

-- @example obm.sync.channel("demo",{score=0})
---@param name string
---@param initial? table
---@return obm.Channel
function obm.sync.channel(name, initial) end

---@param id string
---@param initial table
---@param draw fun(data:table):boolean
---@return obm.Subscription
function obm.ui.widget(id, initial, draw) end

---@param items table[]
---@param selected? integer
---@param columns? integer
---@return integer?
---@return boolean?
function obm.ui.menu(items, selected, columns) end

---@param x number
---@param y number
---@param width number
---@param height number
---@param fraction number
---@param color? obm.Rgb
function obm.hud.meter(x, y, width, height, fraction, color) end

---@param text string
---@param seconds? number
---@param color? obm.Rgb
---@return obm.Subscription
function obm.hud.notify(text, seconds, color) end

---@param from obm.Position
---@param to obm.Position
---@param seconds number
---@return obm.Subscription
function obm.lights.transition(from, to, seconds) end

---@param from table
---@param to table
---@param seconds number
---@return obm.Subscription
function obm.effects.grade(from, to, seconds) end

---@param center obm.Position
---@param radius number
---@return obm.Subscription
function obm.navigation.obstacle(center, radius) end

---@param from obm.Position
---@param to obm.Position
---@param opts? obm.LinkOptions
---@return obm.Subscription
function obm.navigation.link(from, to, opts) end

-- @bind debugger LuaBreakpoint
---Use the source path shown by the console.
---@param path string
---@param line integer
---@param active? boolean
---@param variable? string Local variable name.
---@param equals? string Compare its scalar display value.
---@param watch? boolean Break on changes to this variable throughout the file.
---@return boolean
function obm.debug.breakpoint(path, line, active, variable, equals, watch) end

-- @bind debugger LuaResume
---Continue the stopped task or step to its next Lua line.
---@param step? boolean|"into"|"over"|"out"|"continue"
---@return boolean
function obm.debug.resume(step) end

-- @bind debugger LuaSnapshot
---Whether a task is paused, followed by the last stack and locals.
---@return boolean
---@return string
function obm.debug.snapshot() end

-- @bind sprites NewBurst
---@param x number
---@param y number
---@param z number
---@param velocities obm.Vec3[]
---@param size? number
---@param gravity? number
---@param color? obm.Rgb
---@return fun(age:number,alpha:number)
function obm.hud.burst(x, y, z, velocities, size, gravity, color) end

-- @bind sprites Surface
---@param id integer
---@param ax number
---@param ay number
---@param az number
---@param bx number
---@param by number
---@param bz number
---@param cx number
---@param cy number
---@param cz number
---@param dx number
---@param dy number
---@param dz number
---@param alpha? number
function obm.hud.surface(id, ax, ay, az, bx, by, bz, cx, cy, cz, dx, dy, dz, alpha) end

-- @bind visual LoadFont
---@param path string
---@param pixels? number
---@return integer?
function obm.ui.load_font(path, pixels) end

-- @bind visual Label
---@param font integer
---@param text string
---@param size? number
function obm.ui.label(font, text, size) end

-- @bind visual Drag
---@param kind string
---@param data string
function obm.ui.drag(kind, data) end

-- @bind visual Drop
---@param kind string
---@return string?
function obm.ui.drop(kind) end

-- @bind visual Focus
function obm.ui.focus_next() end

---Release this exact request without affecting a replacement.
---@param key string
---@return obm.Subscription?
---@return string?
function obm.resources.handle(key) end

-- @bind s_aObmMusicFunctions LuaMusicAvailable
---Check whether a track can be requested in the current level.
---@param track string|integer
---@return boolean
---@return string?
function obm.music.available(track) end

---@class obm.Prefab: obm.Scope
---@field root obm.Entity
---@field nodes table<string,obm.Entity>

---@class obm.Relations
---@field join fun(self:obm.Relations,person:string,faction:string)
---@field change fun(self:obm.Relations,a:string,b:string,delta:number,mutual?:boolean):number
---@field score fun(self:obm.Relations,a:string,b:string):number
---@field snapshot fun(self:obm.Relations):table

---@class obm.Campaign
---@field read fun(self:obm.Campaign):table?,string?
---@field advance fun(self:obm.Campaign,event:string,update?:function):boolean,any

---@class obm.Director: obm.Scope
---@field id string
---@field data table
---@field active obm.Scope
---@field enter fun(self:obm.Director,id:string):boolean,string?
---@field dispatch fun(self:obm.Director,event:string):boolean,string?


---Attach a named script component with init, events and remove hooks.
---@param ref obm.Ref
---@param name string
---@param def obm.ComponentDef
---@return obm.Scope?
---@return string?
function obm.entity.component(ref, name, def) end

-- @example obm.entity.components(0)
---Look up attached script components.
---@param ref obm.Ref
---@return table<string,obm.Scope>
function obm.entity.components(ref) end

---Instantiate a JSON or Lua scene tree with optional components.
---@param def string|obm.PrefabDef
---@param origin? obm.Position
---@param parent? obm.Ref
---@return obm.Prefab?
---@return string?
function obm.entity.prefab(def, origin, parent) end

---Bind a guarded action and optionally refresh it on a named event.
---@param id string
---@param opts obm.ContextOptions
---@param fn function
---@return obm.Scope?
---@return string?
function obm.actions.context(id, opts, fn) end

-- @example obm.ai.relations({}):snapshot()
---Track directed reputation with faction fallback.
---@param initial? table
---@return obm.Relations
function obm.ai.relations(initial) end

---The mission's objectives in order, with what they say and whether they are done.
---@param mission obm.Mission
---@return obm.MissionObjective[]
function obm.mission.objectives(mission) end

---Pauses the game and shows a briefing. `obm.mission.define` does this for a mission with a `briefing`.
---@param def string|obm.Briefing|(string|obm.BriefingPage)[]
---@param done? fun() Runs when the player has closed it.
---@param mission? obm.Mission Its objectives go on the last page.
---@param once? boolean Calls `done` at once when this launch has shown the level's briefing, as after Restart.
function obm.mission.briefing(def, done, mission, once) end

---Pauses the game and shows the mission's objectives as they stand.
---@param mission obm.Mission
function obm.mission.show_objectives(mission) end

---Shows the results and what to do next: go on, play again, load the last save. `obm.mission.define` does this at the end of a standalone mission.
---@param opts? obm.MissionResults
---@param mission? obm.Mission
function obm.mission.results(opts, mission) end

---True while a briefing, the objectives or the results are shown.
---@return boolean
function obm.mission.screen_open() end

---Closes the screen that is shown: a briefing goes on to the mission, and results are left without a choice.
function obm.mission.close_screen() end

---Persist stage transitions and campaign data.
---@param key string
---@param def obm.CampaignDef
---@return obm.Campaign
function obm.mission.campaign(key, def) end

---Stage encounters and release the previous encounter on success.
---@param def obm.DirectorDef
---@return obm.Director?
---@return string?
function obm.mission.director(def) end

---Run camera, audio, animation, subtitle and function cues on a shared clock.
---@param cues obm.Cue[]
---@param opts? obm.CutsceneOptions
---@return obm.Cutscene
function obm.cutscene.sequence(cues, opts) end

-- @bind s_aNavWorldFunctions LuaNavBlock
---Create or move a native pathfinder obstacle. Only the ID removes one.
---@param id? integer
---@param x? number
---@param y? number
---@param z? number
---@param radius? number
---@return integer|boolean?
function obm.world.nav_obstacle(id, x, y, z, radius) end

-- @bind s_aObmShaderFunctions LuaShaderChain
---Apply a sequence of up to eight fragment shader passes.
---@param passes {spv?:string,msl?:string,params?:number[]}[]
function obm.shader.chain(passes) end


---Stagger and recycle a batch of particles until disconnected.
---@param origin obm.Position
---@param velocities obm.Position[]
---@param opts? obm.ParticleOptions
---@return obm.Subscription
function obm.effects.emitter(origin, velocities, opts) end

-- @bind visual Transform
---Drag screen-projected world axes or the yaw handle during UI drawing.
---@param id string
---@param x number
---@param y number
---@param z number
---@param yaw number
---@param snap? number
---@param degrees? number
---@return number
---@return number
---@return number
---@return number
---@return boolean changed
function obm.ui.transform(id, x, y, z, yaw, snap, degrees) end

-- @bind visual Styled
---Apply RGB text, button, hover, active, background and frame rounding during draw. Returns its results in ui_draw.
---@param style table
---@param draw function
---@return ...any
function obm.ui.styled(style, draw) end

---Render sequential items in a grid. True if any renderer reports a change.
---@param columns integer
---@param items table
---@param render function
---@return boolean
function obm.ui.layout(columns, items, render) end

---Create a persistent styled window. Return true from draw to store its state.
---@param id string
---@param opts obm.PanelOptions
---@param draw fun(data:table):boolean
---@return obm.Subscription
function obm.ui.panel(id, opts, draw) end


-- @bind s_aDynamicsFunctions ContactResponse
---Set the rigid body face response. Omit coefficients to reset.
---@param ref obm.Ref
---@param friction? number
---@param restitution? number
---@return boolean
function obm.world.contact_response(ref, friction, restitution) end

---Layer a property change by priority and restore the previous value on disconnect.
---@param ref obm.Ref
---@param name string
---@param value any
---@return obm.Subscription?
---@return string?
function obm.world.override(ref, name, value) end

---Layer friction and restitution in [0,1] for rigid body face contacts.
---@param ref obm.Ref
---@param opts obm.MaterialOptions
---@return obm.Subscription?
---@return string?
function obm.physics.material(ref, opts) end

---Apply a damped spring to two rigid bodies or a body and a fixed point. Options include length, stiffness, damping, break_force and on_break.
---@param ref obm.Ref
---@param target obm.Ref|obm.Vec3
---@param opts? obm.ConstraintOptions
---@return obm.Subscription?
---@return string?
function obm.physics.constraint(ref, target, opts) end


---Call a public function by name with SDK argument validation. Returns true plus all results, or false and a diagnostic on invalid input, an exception or an explicit error pair.
---@param name string
---@param ... any
---@return boolean
---@return ...any
function obm.call(name, ...) end


-- @bind s_aNavWorldFunctions LuaNavGate
---Override native link masks in a box. Pass only an ID to remove.
---@param id? integer
---@param x? number
---@param y? number
---@param z? number
---@param xx? number
---@param yy? number
---@param zz? number
---@param open? boolean
---@param mask? integer
---@param priority? number
---@return integer|boolean?
function obm.world.nav_gate(id, x, y, z, xx, yy, zz, open, mask, priority) end

---Open or close native pathfinder links with destinations in the box. Layers follow resource priority.
---@param lower obm.Position
---@param upper obm.Position
---@param open boolean
---@param mask? integer
---@return obm.Subscription?
---@return string?
function obm.navigation.gate(lower, upper, open, mask) end


---Check the SDK signature without invoking the function. Runtime state and complex table fields are checked on use.
---@param name string
---@param ... any
---@return boolean
---@return string?
function obm.validate(name, ...) end

---Return live counts and increases since a previous snapshot by owner, source and kind.
---@param baseline? table<string,obm.Retained>
---@return table<string,obm.Retained>
---@return obm.Retained[]
function obm.debug.retained(baseline) end


-- @bind s_aDynamicsFunctions RigidComponent
---Attach a native rigid body or remove the exact event passed as the second argument.
---@param ref obm.Ref
---@param event? integer
---@return integer|boolean?
function obm.world.rigid_component(ref, event) end

---Attach a rigid body to a dynamic prop with geometry. Disconnect to detach.
---@param ref obm.Ref
---@return obm.Scope?
---@return string?
function obm.physics.body(ref) end

---@class obm.Dependency
---@field owner string
---@field scope integer
---@field label string
---@field source string
---@field kind string
---@field parent? integer
---@field child? integer

---@alias obm.OperationStatus "pending"|"completed"|"failed"|"cancelled"
---@class obm.Operation
---@field status obm.OperationStatus
---@field id? integer
---@field cancel fun(self:obm.Operation,reason?:string):boolean
---@field disconnect fun(self:obm.Operation):boolean
---@field await fun(self:obm.Operation):obm.OperationStatus,...
---@field on_complete fun(self:obm.Operation,callback:fun(status:obm.OperationStatus,...:any)):obm.Operation

---@class obm.ActionDef
---@field tick fun(context:table):boolean|"running"
---@field start? fun(context:table)
---@field finish? fun(context:table,success:boolean)
---@field cancel? fun(context:table,reason:string)
---@field when? fun(context:table):boolean
---@class obm.ActionNode
---@field action obm.ActionDef

---@class obm.Member
---@field ref obm.Ref
---@field role? string
---@class obm.GroupEntry
---@field at number
---@field run fun(ref:obm.Ref,role:string?,group:obm.Group)
---@field leave? fun(ref:obm.Ref,role:string?,group:obm.Group)
---@class obm.Group: obm.Scope
---@field data table
---@field members obm.Member[]

---@class obm.Generation
---@field goals obm.GoalOptions[]
---@field points obm.Position[]
---@field count? integer
---@field radius? number

---@class obm.Journey
---@field data table
---@field path? string
---@field save fun(self:obm.Journey):boolean,string?
---@field visit fun(self:obm.Journey,path:string):boolean,string?
---@field resume fun(self:obm.Journey):boolean,string?


---List disposable resources with parent row indices and linked child scope IDs.
---@param filter? string
---@return obm.Dependency[]
function obm.debug.dependencies(filter) end

---Start a cancellable task and preserve all results, including nils.
---@param fn function
---@param ... any
---@return obm.Operation
function obm.task.operation(fn, ...) end

---Build a reusable action leaf for a behaviour tree.
---@param def obm.ActionDef
---@return obm.ActionNode
function obm.ai.action(def) end

---Coordinate role-specific actions on a shared schedule.
---@param members obm.Member[]
---@param entries obm.GroupEntry[]
---@param clock? fun():number
---@return obm.Group
function obm.ai.group(members, entries, clock) end

---Pair distinct goals and destinations deterministically.
---@param seed integer
---@param def obm.Generation
---@return obm.ScenarioDef
function obm.mission.generate(seed, def) end

---Resume a persistent conversation without repeating entry callbacks.
---@param key string
---@param def obm.GraphDef
---@param data? table
---@return obm.Graph
function obm.dialogue.conversation(key, def, data) end

---Store world data and a resumable destination.
---@param key string
---@return obm.Journey
function obm.scene.journey(key) end

---@class obm.Environment
---@field weather? string
---@field intensity? number
---@field light? number[]
---@field grade? obm.AtmosphereOptions

---@class obm.ParticleOptions
---@field duration? number
---@field size? number
---@field gravity? number
---@field color? obm.Rgb
---@field lifetime? number

---@class obm.ComponentDef
---@field data? table
---@field init? fun(part:obm.Scope)
---@field remove? fun(part:obm.Scope)
---@field events? table<obm.Event,function>

---@class obm.PrefabDef
---@field id? string
---@field name? string
---@field offset? obm.Position
---@field position? obm.Position
---@field clone? obm.Ref|string
---@field recursive? boolean
---@field yaw? number
---@field rigid_body? boolean
---@field properties? table<string,any>
---@field components? table<string,obm.ComponentDef>
---@field children? obm.PrefabDef[]

---@class obm.ContextOptions: obm.ActionOptions
---@field when? fun():boolean
---@field event? obm.Event

---@class obm.CampaignDef
---@field start string
---@field scope? "mod"|"save"|"campaign"|"profile"
---@field stages table<string,table<string,string|boolean>>

---@class obm.Encounter
---@field scenario? obm.ScenarioDef
---@field objects? obm.PrefabDef[]
---@field when? fun(data:table):boolean
---@field enter? fun(data:table,scope:obm.Scope,director:obm.Director)
---@field leave? fun(data:table)
---@field transitions? table<string,string>

---@class obm.DirectorDef
---@field data? table
---@field start string
---@field encounters table<string,obm.Encounter>

---@class obm.Cutscene: obm.Scope
---@field elapsed number
---@field duration number
---@field paused? boolean
---@field pause fun(self:obm.Cutscene,value?:boolean):obm.Cutscene
---@field seek fun(self:obm.Cutscene,seconds:number):obm.Cutscene
---@field skip fun(self:obm.Cutscene):boolean

---@class obm.CameraCue: obm.CameraPathOptions
---@field points obm.Keyframe[]
---@class obm.SoundCue: obm.VoiceOptions
---@field path string
---@class obm.ClipCue: obm.ClipOptions
---@field ref obm.Ref
---@field name string
---@class obm.Cue
---@field at number
---@field camera? obm.CameraCue
---@field audio? obm.SoundCue
---@field clip? obm.ClipCue
---@field line? {speaker:string,text:string,wav?:string,seconds?:number}
---@field run? fun(scope:obm.Cutscene,elapsed:number)
---@class obm.CutsceneOptions
---@field duration? number
---@field on_complete? fun()

---@class obm.PanelOptions
---@field initial? table
---@field x? number
---@field y? number
---@field width? number
---@field height? number
---@field title? string
---@field style? table<string,number>

---@class obm.MaterialOptions
---@field friction? number
---@field restitution? number

---@class obm.ConstraintOptions
---@field stiffness? number
---@field damping? number
---@field length? number
---@field break_force? number
---@field on_break? fun(force:number)

---@class obm.Components
---@field contact_material? integer
---@field rigid_body boolean
---@field group boolean
---@field skeleton boolean
---@field events string[]

---@class obm.ScopeInfo
---@field id integer
---@field resources integer
---@field owner string
---@field source string
---@field label string

---@class obm.MapOptions
---@field navigation? boolean
---@field animals? boolean

---@class obm.CastHit
---@field ref obm.Ref
---@field x number
---@field y number
---@field z number
---@field nx number
---@field ny number
---@field nz number

---@class obm.Retained
---@field owner string
---@field kind string
---@field source string
---@field count integer
---@field added? integer

---@class obm.DevStatus
---@field ok boolean
---@field context string
---@field frame integer
---@field paused boolean
---@field step_frames_left integer
---@field scene string
---@field scene_loaded boolean
---@field gameplay boolean
---@field engine_paused boolean
---@field input_tick integer
---@field fps number

---@class obm.DevState
---@field name string
---@field label string
---@field scene string
---@field frame integer

---@class obm.DevStats
---@field samples integer
---@field average_frame_ms number
---@field slowest_frame_ms number
---@field last? obm.FrameStats

---@class obm.FrameStats
---@field frame_ms number
---@field main_loop_ms number
---@field update_ms number
---@field render_ms number
---@field wait_ms number
---@field swapchain_ms number
---@field overlay_ms number
---@field draw_calls integer
---@field vertices integer
---@field passes integer
---@field textures integer
---@field meshes integer
---@field script_calls integer
---@field heap_free integer
---@field heap_total integer
