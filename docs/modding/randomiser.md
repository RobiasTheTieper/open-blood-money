# The Randomiser

`port/builtin_mods/randomiser` is a built-in gamemode with its own **RANDOMISER** entry on the launcher's main menu. It plays one of the eleven main missions (A Vintage Year to Amendment XXV) with new targets, kill conditions and complications, and optionally a random start and exit, a random loadout and shuffled items. It runs only in a game started from that entry: Play, Quick Play and Contracts are never randomised. Everything comes from a seed, and a short code such as `BM-M05-7F3A9C-N5` gives the same contract on every machine, so players can share and race it.

It follows the Hitman community's Roulette (a kill method and a disguise per target, plus complications), but it checks every rule it sets, and only asks for what the game can detect and the level can provide.

## Playing

Choose **RANDOMISER** on the launcher's main menu. Its page has the contract's options: the **Contract difficulty** (Easy, Normal, Hard), the switches **Random start and exit**, **Random loadout** and **Shuffled items**, the **Target markers**, and a **Code** to play a particular contract. Under **MISSION** are the **Game difficulty** (Quick Play's) and the missions: choosing one starts it, with Quick Play's loadout and notoriety. There is no window in the game: a second in, the contract starts. The Randomiser keeps running in that game until you quit to the launcher, so a mission started from the game's own menus in between is randomised too.

- The **dossier** (top right, under the compass; `Tab` / `RANDOMISER DOSSIER` toggles it) shows the contract's code, the targets with their area and distance, the kill conditions and the complications, with the time left for Against the clock. For the first half minute of a random start it also shows the disguise 47 starts in and where.
- With **Target markers** on, targets within 45 m are marked with their distance and an arrow when they are on another floor.
- Once every target is down, the exit is marked (with an edge guide when it is off-screen), and **LEAVE** (`E`) there ends the contract. Without **Random start and exit**, any of the mission's exits will do; with it, only the set exit, and the mission's other exits are refused.
- A completed contract ends with the game's mission complete. A failed one (a broken complication, a required condition missed, 47 dead) ends with the game's mission failed, which gives the reason.

Restarting the mission replays the same contract until it is completed (in the same session); after that, or after restarting the game, the mission gets a new one. A completed contract counts as the mission completed in the campaign. Turn the mod off to play the missions as they are.

## Difficulty

| Difficulty | Targets | Kill conditions | Complications |
| --- | --- | --- | --- |
| Easy | 1 | none | none |
| Normal | 2 | bonus: shown met or missed, the contract passes either way | 1 |
| Hard | 3 | required: missing one fails the contract | 2 |

A complication is always required: breaking it fails the contract at once.

## What changes, and how it is checked

| Part | What the mod does | What the game reports |
| --- | --- | --- |
| Targets | Picks living people from the pause map's icons, spread over rooms, 8 m apart and in different outfits where possible; the story's targets step back to ordinary people | `actor_killed` |
| Kill method | Fiber wire, poison, accident, any firearm, pistol, headshot, melee or explosive, plus shotgun, submachine gun, assault rifle and sniper rifle when the level already has one | `actor_killed`'s `cause` and `headshot` |
| Disguise | 47's suit, or an outfit someone other than the target wears | `actor_killed`'s `disguise` |
| Complications | No pacifications, no witnesses, bodies stay hidden, camera shy (levels with cameras only), suit only, no alarms, silent hands, against the clock, Silent Assassin | The live rating statistics, `actor_killed`, `weapon_fired`, the actors' `sedated` flag |
| Random start and exit | 47 starts in the outfit of someone in play, a couple of metres from them (a waiter in the kitchen, a guard at his post), away from the targets and the cameras: an outfit is picked first, so the many guards do not crowd out the rest, then one of its wearers. The change is instant, so his suit is not left anywhere: such a contract has no Suit only and no condition to kill in his suit, nor one to kill in the outfit he starts in. With no one to stand in for, one of the level's start spots in his suit. Then one exit away from the start | The LEAVE action at the exit |
| Random loadout | Replaces 47's weapons and tools with what the conditions need and one or two more (a detonator with a remote mine; no gun with Silent hands) | |
| Shuffled items | Shuffles where the loose weapons and tools lie (never keys, food, containers or the level's story items), and lays the tools the conditions need, and a few more, beside them | |

Contradictory rules are never paired: no gun kill with Silent hands, no outfit with Suit only, no Suit only or suit condition after a start in disguise, no Silent Assassin with No witnesses or Bodies stay hidden, no Camera shy on levels without cameras.

## Codes

`BM-<mission>-<seed>-<difficulty><switches>`: `BM-M05-7F3A9C-N5` is Normal (`E`, `N` or `H`) on A New Life with seed `7F3A9C`; the last digit adds 1 for a random start and exit, 2 for a random loadout and 4 for shuffled items. Each part of a contract draws from its own random stream (`scripts/rng.lua`), so a code gives the same contract on every machine. `tools/port/tests/randomiser_test.lua` checks that codes round-trip and that contracts keep these rules on every level.

## Level data

`scripts/levels.lua` holds the curated part of each mission: its title, the base of the time limit, names for its exits and start rooms (such as *Seaplane Hangar* or *Underground Parking Garage*), people never to pick (`exclude`: those in a vehicle, a locked cell or a moving float) and story items the shuffle leaves alone (`protect`). `scripts/levels_generated.lua` holds 47's start, the map's exits and the start spots.

The Randomiser tab of the F10 or Shift+F1 overlay makes that data:

1. **DUMP LEVEL** stores the scene's people, items, item templates, outfits and map icons.
2. **CHECK SPOTS** dumps the level too, then teleports 47 (in god mode and invisible) to the map's exits and to up to 24 spread-out places where people stand, and stores which of those are not trespassing in his suit.
3. **RECORD SPOT** adds where 47 stands.

They write to `mod_saves/openblood.randomiser/` in the user directory, and `tools/port/randomiser_levels.py <that folder>` writes `port/builtin_mods/randomiser/scripts/levels_generated.lua` from them.

## Testing

Start directly into the Randomiser with `--mission 1 --gamemode openblood.randomiser` (`OPENBLOOD_GAMEMODE` does the same), as its main-menu entry does; `OPENBLOOD_LAUNCHER_SCREEN=randomiser` opens its page in a launcher capture. With `OPENBLOOD_HUD_PREVIEW=1` (the port's switch for test captures) 47 leaves when he stands at the exit, so a scripted run can play a contract from start to end. The **Code** setting picks a fixed contract (`--set mods.configs.openblood.randomiser.seed=BM-M01-00ABCD-N5`).

A mission started directly with `DefaultScene=M01/M01_Main` has no campaign profile, so the game cannot work out the next scene when the mission ends and stops with a debug break when the mission ends; missions started from the launcher go on to the debriefing.
