# Stability: the stress harness, crash reports and what they found

The stability pass of 15 and 16 November 2026 made the native port survive real
play through the debug overlay's Scenarios and Save states tabs. It was a series
of crash hunts driven by `tools/port/stress_port.py`, with every shared-source
change kept type-identical on the PlayStation 2 so `make match` stays exact.

## Crash-finding harness

`tools/port/stress_port.py`:
- `scenes` — one process per scene with `DefaultScene`, kept alive for
  `--seconds`; the run is a crash when the process dies or the log carries a
  `fatal signal`/AddressSanitizer report.
- `cycle` — one process that switches through every disc scene, one per
  `OPENBLOOD_DEBUG_SCENE_TEST_FRAMES` frames, wrapping around.
- `states` — one process that saves and reloads a save state every 600 frames.
- `mixed` — cycle + state cycle + giving the first item templates.

The scene names come from the ISO (the `.SUP` member of each archive), and each
run keeps its log, a copy of the matching `.ips` report and a crash signature
built from the top stack symbols. `--binary` points it at the AddressSanitizer
build.

Debug hooks (all need `OPENBLOOD_DEBUG_UI_TRACE=1`, and now work with
`OPENBLOOD_DEBUG_UI=0`):
- `OPENBLOOD_DEBUG_SCENE_TEST=a,b,c` loads one scene per period, wrapping.
- `OPENBLOOD_DEBUG_STATE_TEST=cycle` saves at frame 60 and reloads at 180, then
  every 600 frames.
- `OPENBLOOD_DEBUG_ITEM_TEST=1` gives the scene's first item templates.

## Crash reporting

The crash handler now writes, before the backtrace:
- `context: scene "...", frame N, game time T s` from the main loop;
- the last 64 user-visible actions (scene loads, state saves/loads, item gives)
  through `port/engine/system/_sdl/crashcontext.cpp`;
- the running script and its object;
- the last script message id and the eight most frequent message ids
  (`ScriptDeliverMessage` counters).

A crash log therefore shows what the overlay did, which scene and frame it
happened in, and which script messages were active. `SIGTRAP` is reported as
well (`fatal signal SIGTRAP (ZDebugBreak)`), so a `ZDebugBreak()` in recovered
code leaves a crash file and a backtrace instead of ending the process
silently.

## Fixed in this pass

- **Security camera visibility payload** (`849ab8bc4`). `UpdateVisible` sends
  three 32-bit words; `ZSecurityCamera::OnObjectVisible` and the
  `SendSecurityCameraObject*` helpers addressed them through `REF*`. `REF` is
  pointer-sized natively, so the extra-flags write landed past the 12-byte
  message and smashed `UpdateVisible`'s stack canary. The payload now uses
  `endian_REF`, and `SObjectVisibleUpdate` does too, so the three words line up
  natively. Seen as `SIGABRT` in `ZCheckVisible::UpdateVisible` after a guard
  first saw Hitman.
- **Scheduled event reaping** (`e9bd6760e`). A forked script thread could be
  reaped after its event was freed; `ZScheduledEvent::~ZScheduledEvent` then
  called `SetEvent(nullptr, ...)` and faulted at 0x40. The write is skipped when
  the event is gone (native only) and a one-shot `scheduledevent:` line reports
  it. Seen as `SIGSEGV` in `ZScheduledUpdate::SetEvent`.
- **Perception payload** (`ac249955f`). `sPerception` is copied to the guest
  verbatim; its `REF` fields widened the native struct and shifted `level`,
  `dress`, `time` and `info`, so scripts sent commands to bogus objects. The two
  slots are `endian_REF` now. Seen as `SIGSEGV` in
  `ScriptEngine::SendScriptCommand` from a script's perception handler.
- **Message cue payload size** (`36f136820`). A script state in a message
  handler queues the message; the cue copied the *guest* body size out of the
  native struct, which is too small when the payload has REF fields. The cue now
  copies the native size and converts on delivery.
- **Null item creation** (`0f27f300f`). Giving a template whose item cannot be
  created dereferenced a null item in the inventory; it returns 0 now.
- **Script command targets** (`1726d1e69`). `ScriptSendCommand` and
  `ScriptEngine::SendScriptCommand` now return when the target geom has no
  event list instead of reading through a pointer that is never null.
- **Pool capacity** (`2b2a1ddf6`, `598aeb815`). The item pool ran out while a
  save state was restored (REFTAB::Add wrote through a null block from
  ZPoolAllocRefTab::NewBlock). Native tables cost about 2.5x the PS2's per item
  and a native lazily created free stack costs 632 bytes against 144; the five
  static pool buffers now hold eight times the PS2 size on the host.
- **Check-inside payload** (`598aeb815`). `CCheckInside::SendMessage` sent one
  REF to messages that declare two; the native build sends both (actor zero).
- **Door CanPenetrate payload** (`8c5d8e5c6`). Shooting a gate in
  `M00_main` crashed in `CDoorBase::Command` with a fault address of
  `0x7500000001`. The projectile sends an `SHM3ProjectilePenetrate` built on
  its stack (`weapon template, projectile, answer, hit count, weapon`) and reads
  the answer and hit count back out of it. The door declared its own
  `SDoorPenetrateQuery` with the same member order, which is identical on the
  PS2 but not on the host: `SProjectilePenetrate` ends with a bool, so as a base
  class it rounds up to a pointer boundary, putting the sender's `nHitCount` at
  0x18 and `pWeapon` at 0x20 while the door's record had `pOperator` at 0x18.
  The door read the hit count plus the stale upper half of the stack slot as a
  weapon pointer, which is where `0x7500000001` came from. The handler now uses
  the sender's type and its `pWeapon`/`nHitCount` names; the PS2 offsets are
  unchanged and `make match` stays exact.
- **Save-state item counts and the debug hooks.** The periodic
  `N items` figure is the port's `g_DebugLiveItems`, and `ZItem::NukeIt`
  resets the item pool at every scene change without running a destructor, so
  the counter kept the previous scene's total. A save/load cycle therefore
  looked as if every load duplicated the world (83, 166, 249, ...) while the
  geom buffer was matching the scene's objects correctly. The counter and the
  restored-state reference count now reset with the pool, and a cycle keeps the
  scene's own count. The inventory-menu debug break after loading the long
  `state1` test state came from `OPENBLOOD_DEBUG_ITEM_TEST`: it gave the player
  the same four templates every 600 frames, so that state's inventory grew past
  the menu's 192 entries. The hook now gives one template per call, in a cycle,
  and skips templates the player already carries.
- **Bomb target sort stride** (`3a4af69d0`). Throwing a bomb in `M02_main`
  crashed in `QSortCompareFunc` (fault `0xb7ebcbf0000000b3`).
  `ZHM3ItemBomb::Explode` and `CExplosionController` sorted their `ZBaseGeom*`
  target arrays with an element size of 4, the PS2 pointer size, so the
  comparator read 8-byte pointers at a 4-byte stride. Both calls pass
  `sizeof(m_pTargets[0])` now, which is 4 on the PS2 and 8 on the host.
- **Level table bounds** (`598aeb815`). `ZLevelLinking` walked past its 13-row
  table because the table has no empty terminator; the native loops are bounded
  and reject a null name.

## Native-width and undefined-behaviour fixes from UndefinedBehaviorSanitizer

A `-fsanitize=undefined` build (recovering mode) on a mission load and 30
seconds of play found these; all are port-only branches so the PS2 code and
`make match` are untouched.

- `TIMETYPE(int)` shifted a negative value and `ZSysInterface::Rand` multiplied
  a signed int until it wrapped. Both now go through `uint32` on the host.
- `ZKeysDepack::ReadOffset` shifted by a negative count (`-bits - bit`), which
  the EE masks to five bits; the host masks explicitly.
- The OSD alpha ramp converts a negative float to a byte; the host truncates
  through `int32` first.
- The string manager's blocks start with `ZFreeHeader` (list pointers). The
  first block is now eight-aligned and allocation sizes round to eight; the
  footer stays four bytes because the string terminator clears its last byte
  (`m_NonZero`) to mark a block allocated.
- `ComValueInfo` records are packed on the host (24 to 16 bytes) because CCom
  hands out four-byte-aligned records. `ZPoolAllocator` pads its native
  `ZAllocHeader` and rounds sizes to eight for the same reason, and the five
  static pool buffers are aligned explicitly.
- `ZCONTROL::SetNextFocus` and `ZWINDOWS::SetFocusedControl` no longer
  dereference a null control when a menu has no focus target yet.

Still reported by UBSan but benign on the host (unaligned loads on arm64/x86;
the original data is four-byte aligned by design): `ZRawStrip`'s
`STempStripsUniqueId` and `ZActiveImpactPrim` in collision data, the
`ZBinTreeNode`-like arrays in old collision boxes, one V3 loop index in
`ZHM3OverlayCameraClass::Setup` (the original writes four V3s through
`vertex[0][v]`), and an enum load in `ZHitman3Movement` that reads a raw byte.

## Cut sequences and the fog screen

The first cutscene in M00 (the guard at the gate) ran its first shot and then
froze on a flat fog colour. `ZCutSequenceCamera::Init` reads the CUTS chunk,
which stores PlayStation 2 `SCut` records: 0x34 bytes each, ending in a
four-byte keyframe pointer. The native `SCut` widens that pointer to eight
bytes, so `pCuts + m_iCutNum` (native units) skipped four bytes per record and
put the keyframe block in the wrong place: the first cut read a keyframe 144
frames long but with a garbage first `iFrame`, `m_fStartFrame` became
-1126130944, the cut never advanced and the camera stayed on the first shot
while the script spun. The native build now copies the records with the
on-disc 0x34-byte stride into an owned `SCut` array and points each record's
`pKeyFrame` into the keyframe block. Verified on the user's state1: both cuts
play, the camera deactivates, and gameplay resumes. `make match` stays exact.

## Remaining visual gaps (found while playing, 15 November 2026)

- **Inventory background was flat red** (fixed). Holding Square opens the
  inventory, whose item view is a separate ortho-2D camera (view 666,
  `ItemViewCamera`, `CameraType = 5`). `ZOldViewSDL::Clear` filled every camera
  viewport with the camera's `BackCol`, and the item view's is `0xff0000`. The
  PS2's `ZOldViewPS2::Clear` only fills for letterbox (4), perspective (0) and
  ortho-2D (5) camera types, and the ortho-2D fill uses `GS_TEST_CLEAR_COLOR`
  with a zero-alpha clear sprite, so the alpha test rejects it and the frame
  under the view survives: the inventory's blurred background is the main
  view's post-filtered frame. The port now fills only for perspective cameras,
  which restores the blurred inventory and the M00 briefing background.
- **Tutorial picture-in-picture was grey** (fixed by the camera-clear rule
  below). The PIP is the event camera (`ZHM3CameraEventCameraClass`), which
  creates its own view (id 2) with a right-hand viewport. Its camera is
  ortho-2D (CameraType 5), so on the PS2 its clear is rejected by the alpha
  test and its own scene draws over the frame; the port's unconditional clear
  painted the camera's `BackCol` (0x7f865e) over it first. With the perspective-
  only clear the PIP shows the live event camera view (the guard at the gate).
  `OPENBLOOD_TRACE_VIEWS=1` keeps the view/camera/post-effect trace.
- The training mission's *video* clips are PlayStation 2 `.PSS` (MPEG-2)
  streams. They now play (video with FFmpeg, the stream's PCM audio through
  SDL), and the game's own sound bank is mixed as well; see
  `docs/development/port/sound-and-movies.md`. Without FFmpeg at build time the movie
  player falls back to the skip-everything stub.
- **Host payloads without a guest layout** (fixed in `2d16a4fe2`).
  `ProjectileHit`, `CanPenetrate`, `BiteAttack`, `Action_GetActionList`,
  `ActorDamage` and `RemoveNamedAction` now have `SScriptMessageLayout`
  entries, so a script state receives the PS2 record and no message is dropped.
  The layouts and the two field kinds (`SCRIPT_FIELD_STRING`,
  See [Message payload layouts](../../internals/scripts/payload-layouts.md) for the native conversion and its layout checks.

## Pools and long sessions

The port keeps IOI's static pools. Their sizes are PS2 byte counts, so the
native buffers scale with `sizeof(uintptr)`, but that only doubles them while a
native table object is about 1.7 times the PS2's and a save state can bring
several hundred runtime items back. Scene loads and state restores therefore
ran the item pool dry, and `REFTAB::Add` wrote through the null block that
`ZPoolAllocRefTab::NewBlock` returned.

- The five buffers (items, rooms, link actions, animation callbacks, scheduled
  events) hold eight times the PS2 bytes; the item pool holds sixteen
  (1.5 MB), because a restored save state measured 770 KB of live tables.
- `ZItem::ZItem` now keeps a state-table member null when the pool cannot
  afford it, as the shipped code does (the compiler's null check around
  placement new skips the construction), and the save, load and command paths
  test the members. `ZPoolAllocLinkSortRefTab::CreateFreeStack` does the same;
  a removed entry without a free stack is unlinked and dropped. One-shot
  warnings name the first failure.
- `OPENBLOOD_POOL_STATS=1` prints every pool's current, size and peak bytes
  every 300 frames and at each scene unload, and the periodic `debug stats`
  line carries the game heap, live items, live free stacks and restored state
  references. A pool whose peak climbs from scene to scene is a leak; one that
  settles is at capacity.

## Known pre-existing AddressSanitizer reports

- `ZDllSound::AddEvent` compares 11 bytes of a shorter event name (the original
  does the same); run with `ASAN_OPTIONS=strict_memcmp=0`.
- `CCheckInside::SendMessage` passes one REF to `checkinsideenter`, whose script
  message declares two; ASan reports an 8-byte read past the 4-byte local. The
  PS2 original has the same over-read, so it is not fixed here.

## Target PIP: one-frame flash and GPU hang

The scripted target PIP (the `ZHM3CameraEventCameraClass` inset that appears
while Diana speaks in the training mission) has two symptoms that share one
cause:

- on the frame it opens and the frame it closes, the whole picture is a flat
  sepia fill (RGB 131,109,67), HUD included. The frame capture
  (`OPENBLOOD_CAPTURE_DIR` plus a burst of captures that a view's
  scissor-override change armed; that burst was removed once the fix below
  held) shows it on the two transition frames;
- the same frame can wedge the GPU: the main thread blocks in
  `SDL_AcquireGPUCommandBuffer` -> `-[_MTLCommandBuffer init...]` ->
  `_dispatch_semaphore_wait_slow` because a submitted command buffer never
  completes, and the game freezes.

The event camera renders through `CreateView(2, SCREEN)` and sets the view's
override scissor from its slide-in viewport. On the activation frame the
override scissor is still zero, so the camera's view reports the full main
viewport and it paints its backdrop over the finished frame; the same
unbounded draw is the likely GPU hang.

Stopgap: `ZSysInterfaceSDL::InitConfiguration` sets the game's own
`PipCamEnabled` option to false. The PIP is then skipped entirely (the event
camera's push is gated on it in `ZHM3CameraEventCameraClass::UpdateView*`), so
the mission is playable. Re-enable it once the second view's viewport and
scissor are handled: the open/close frame should clear only the PIP rectangle.

### PIP flash: latest evidence

`OPENBLOOD_TRACE_DRAW=1` logs every fill and clear with its frame number, and a
per-call dump (scissor, vertex count, texture, target, first vertex and colour)
for the frames around the scissor-override change.

On a flashing frame the dump shows a normal frame: about 865 textured calls with
the main camera's scissor `0,0-502,448`, 21 with the PIP strip
`502,0-512,448`, three render passes, no overflow. The captured image of that
same frame is a flat backdrop colour (`7d6243`) plus the 10 px strip
(`7f865e`). So the scene draws are recorded with the right scissor yet do not
appear; the frame reads as the camera's clear colour.

Ruled out so far: the camera clear fill (a "first clear only" guard changed
nothing and was reverted), the finish/fade pass (`OPENBLOOD_NO_FINISH`), the
post-filter viewport/scissor (implemented and seeded), oversized sprites, and
the swapchain acquire. A Metal frame capture of that frame (Xcode's GPU
capture) is the next step: it will show whether the draws are discarded by a
pipeline/depth state or landed in another attachment.

### PIP flash: cause and fix (16 November 2026)

For one frame, every camera drew with zero transforms, which left a flat fill.
- **Cause.**
  - `ZHM3CameraEventCameraClass` adds its cameras to view 2 when the PIP opens and removes them when it closes.
  - `AddCamera` and `RemoveCamera` call `ZOldDrawBase::Invalidate`, so the next `ZRender::BeginScene` runs `ZOldDrawBase::Flush`, which destroys and re-adds the camera entries of every view.
  - The port fills a rebuilt entry's matrices (and the bones and light sets of rebuilt geoms) in `UpdateDynamic`. That ran after the frame was presented, to prepare the next frame.
  - So on the flush frame, every camera entry (main, event, overlay and OSD) was recorded with zero matrices.
- **What the frame showed.**
  - Every mesh and sprite collapsed, and the HUD vanished with them.
  - Only the screen-space fills survived: the main camera's clear (`BackCol` 7d6243) through the curves, finish and noise passes, plus the PIP's own 10-pixel clear.
  - A per-camera log on that frame showed `c2s 0 0 r2c 0 0` for all four entries.
- **Why the PS2 never shows it.**
  - Its VIF chain references transforms and bones by address.
  - That chain is sent in `Flip`, after `UpdateDynamic` has filled them.
  - The port copies transforms and bones into the draw list when it records a draw.
- **Fix.** The pop-in fix, `ZOldDrawSDL::UpdateDynamicBeforeDraw`, now runs at the end of `UpdateLight`, between visibility and building the draw list. It fills the rebuilt entries before they are drawn.
- **Verification.**
  - Reproduced with `OPENBLOOD_DEBUG_STATE_TEST=load:state2`, an input script that dismisses the load dialog and walks forward (`240 270 cross 1`, `300 10000000 lefty -1.0 0 0`), and the capture burst.
  - The opening and closing frames of the PIP show the scene, the HUD and Hitman. Before the fix, both were flat 160 KB captures.

## Script time budget (16 November 2026)

Gameplay frames took 44 ms, 42 ms of it in the engine update, at about 150,000 guest calls a frame.
- **Cause.** The engine's script budgets are in EE cycles, but the port's `TimeStampCounter` ran on the host counter, which ticks at 24 MHz on Apple Silicon.
  - `ZScheduledUpdate::ScheduleEvents` runs scheduled scripts for up to `m_lMaxCyclesToRun` (1,000,000 cycles, 3.4 ms on the PS2). On the 24 MHz counter that was 42 ms.
  - A script yields after 5,000 cycles (`SF_CheckTimeout` and `ZScriptC::SchedUpdate`), 17 µs on the PS2 and 208 µs on the port.
  - Polling scripts stayed runnable and used up the whole budget every frame.
- **Fix.**
  - `ZSysInterfaceSDL::TimeStampCounter` now converts the host counter to the EE clock (294.912 MHz), and `CycSec` is that rate.
  - `StepTime` uses the constant rather than `CycSec`, because save states store `CycSec`, and one written before this change would otherwise run game time 12 times fast.
- **Result.** With the same save-state walk, the engine update is about 4.5 ms and about 7,000 guest calls a frame, and frames sit at the 33 ms cap. The target PIP still opens and closes on schedule.

## Courtyard floor patches in M04 (16 November 2026)

Dark patches on M04's courtyard floor (save state `hospital`) changed shape as the camera moved.
- **Cause.** `So04B_TerrasseFloor_16_01` and `_16_02` are the same dot3 prim at the same position, but `16_01` is upside down. It is the slab reused as a ceiling, with its normals facing down, so the light from above leaves it dark. The port drew both copies at the same depth, and they fought.
- **What the PS2 does.** `VU_dot3render` runs `backface_culling` on every batch (`strip_adc_distrib`, with no flag), so the upside-down copy is never drawn from above.
- **Fix.**
  - `SDrawStateSDL::lCull` adds back-face culling, and every dot3 pass sets it. The GS's y axis points down, so a triangle whose winding agrees with its normals is clockwise in clip space, and the pipeline therefore culls its counter-clockwise faces.
  - Two other differences from the PS2 code came up while reading it, and both are fixed:
    - Dot3 surfaces are drawn without the strips' depth bias, because the dot3 program projects with `m_TransferMatrixHomogeneousScaleBias` and has no bias. (Changed on 23 November 2026, see "Posters sinking into normal-mapped walls".)
    - Strip and dot3 prims with normal planes (`GetNormalPlanes`) are skipped when the camera is behind both planes, as `VColClip` (0x523 to 0x538) and the dot3 `normplanes` block do.
- **Checked.**
  - The courtyard pan shows an even floor, and the static shadows such as the bench's still draw.
  - An M00 walk looks the same with and without the culling.

## Memory card saves (16 November 2026)

At boot the game showed "Memory Card (8MB) (for PlayStation 2) is not inserted", and no profile or save could be created.
- **Cause.** The port replaced `ZHM3SavePS2` (`saveps2.cpp`) with a stub that answered "no device" (status 8) to every call.
- **Change.** The port now compiles the decompiled save code itself: `saveps2.cpp`, `savegamefilestreamsps2.cpp` (the CRC-padded card streams) and `hm_icn.cpp` (the save icon). Below it, the port emulates the card in the user directory (`mc0/`):
  - `sceMcGetInfo` reports a formatted 8 MB PS2 card that has not been swapped.
  - `sceMcDelete` returns the library's codes (0, or -4 for a missing file).
  - `McFileExists` also finds directories. The save code tests a profile folder as `BESLES-53028Hitman0/`.
  - `ZSysFilePS2::CreateIconFiles` writes `icon.sys` with Sony's `MakeIconSys` and the Shift JIS title conversion, then the icon.
  - `SaveProgress_Init` and `SaveProgress_End` only reset the byte counters. The PS2 draws its progress bar from a GS vblank callback, and saves to disk finish at once.
  - `ReadPS2SystemFile` reads `SYSTEM.CNF` as the PS2 startup does. That gives the save folder its product code and sets the US-build flag.
  - One portability fix in shared source: `ZMCCheckFileCRC` aligns its directory buffer through `uintptr` instead of `uint32`. The unit stays exact.
- **Checked** with scripted input:
  - Creating a profile writes the folder and files the PS2 writes, at the PS2 sizes: the profile (0x8800 bytes), three `SaveGameN.control`/`.data` pairs (0x6400 and 0xA3000 bytes), `SaveGameInfo` (0x400), `icon.sys` (964 bytes, `PS2D`) and `HM_Icon1.ICN`.
  - The game then goes on to the main menu.
  - On the next boot, the profile is listed under Load, loads, and reaches the main menu.
  - An in-mission save and load uses the same streams, but has not been played through yet.

## No fused multiply-add (16 November 2026)

The Emotion Engine has no fused multiply-add: `madd.s` and `msub.s` round the product before they add. Host compilers fuse `a + b * c` into one `fmadd` (Apple clang does so by default on arm64), which rounds once and can give a slightly different result.
- **What it broke.** The fused form of `CheckLineOct`'s box test turned an exact 0 into a tiny negative number for a line passing through a box corner, so the box was missed. `native_asm_test` failed on that diagonal.
- **Fix.** The port now builds every unit with `-ffp-contract=off` (`flags` in `port/port.json`), so its float results follow the EE's rounding order. `checklines.cpp` and `spherecheckssdl.cpp` keep their `#pragma STDC FP_CONTRACT OFF`, which records why those units depend on it.
- **Checked.** Frame times are unchanged: an engine update of about 4.4 ms at the 33 ms frame, in M04 and M00. A capture of the M04 rooftop matches the one from before the change.

## Posters sinking into normal-mapped walls (23 November 2026)

In M03's corridors (save state `render_bug`) the opera poster `Pc03A_PosterA_02` and most of its frame were missing from a distance. They popped in when 47 was about 1.5 metres away.
- **Cause.**
  - The poster is an ordinary strips prim with bias 0. `BiasToScale` gives it a scale of 1.0078, so it is drawn as if 0.8% farther away.
  - The wall behind it, `Si03C_WallEnd_A_02`, is a dot3 prim at every LOD, and the dot3 program takes no bias.
  - The poster hangs about a centimetre off the wall. Beyond about 1.3 metres, 0.8% of the distance is more than that gap, so the wall passed the depth test over the poster.
  - The PS2 code does the same: `DrawNormalMapped` always uses `VU_dot3render`, its Z and the strips' Z come from the same near and far planes, and both programs store it with `ftoi4`. As far as the code shows, the original has this artefact too.
- **Fix.** `StripsUniforms` takes a dot3 flag instead of the bias switch. Dot3 passes now use `Dot3BiasScale()`: the bias 0 scale less a quarter of one bias step, 1 + 0.2 × 9.75 / 255. A dot3 surface still wins over a coplanar bias 0 strip, as on the PS2, but anything more than 0.02% of the distance in front of it stays in front. A poster 1 cm off the wall now shows out to about 50 metres.
- **Checked.** The same walk shows the poster and its whole frame from the far end of the corridor, with no depth fighting on the walls or the skirting.

## Review of the system code (26 November 2026)

A review of `port/engine/system/` (with the PC data converters in `_sdl/pcdata/`), `port/engine/startup/`, `port/engine/serializerlib/` and `port/engine/enginedata/` found these, all fixed. None showed in the 13-mission sweeps; each was found by reading and, where a test can reach it, confirmed with one.
- **Null item state tables.** `NewItemStateTable` leaves a table null when the item pool is full (the case "Pool capacity" above describes), and every user tests it except the port copies of `ZItem::~ZItem`, which called `Clear` through all four, and `ZItem::PostLoad`, which added to `m_pStateRemove` untested (`diagnosticsoverridesdl.cpp`). Both test it now.
- **Unset weapon prims.** `ZEngineDataBase::PurgePrimBuffer` (the game's text and the port copy in `enginedata/_sdl/gamedataoverridesdl.cpp`) leaves the `WeaponPrims` entry of a loadout hash that no prim matches unset, then compares it with every prim. The port copy starts them at 0, which matches only entries already cleared.
- **PC-data property wrappers.** `ZSysFileSDL::GetZipFile` serves a PC-data scene's converted `.PRP` through one of eight wrapper slots, keyed by the archive. Slots were never given back when `RemoveBig` deleted the archive, so a ninth archive at a new address would have read the raw PC member. In a 15-scene cycle (`OPENBLOOD_DEBUG_SCENE_TEST` over the premission and postmission scenes of M01 to M06) the archives reused one address and every `.PRP` was converted, so this was latent; a slot whose archive is no longer mounted is now reused.
- **Gamepad hot-plug.** When the open gamepad was removed, a second one already connected stayed unused until it was replugged, because SDL sends no new `GAMEPAD_ADDED` event for it. `ZGameControlDeviceSDL::Close` opens it.
- **ISO records.** `IsoFindInDirectory` and `IsoListDirectory` read a directory record's name without checking that it lies inside its sector; a damaged image could read past the 2,048-byte buffer. Records are bounded now.
- **Prim converter** (`pcprims.cpp`): `TArray::Push` read its argument after `Reserve`'s `realloc`, and `PcMergeCharacterModels` pushes an element of the same array (`FirstNew.Push(FirstNew[lSame])`), a use after free at 16, 32, ... entries. The root temp header's reference count started at 1 for a record that never names it, so every header holding only a static shadow kept an unreferenced temp header, and a shadow root's words at 0x38 and 0x3c (triangle count and lerp flag) were counted as stream handles. With the fix 25 of the 68 PC archives have 1,997 handles fewer in all (M06_main's table 36,595 to 36,484), and `pc_prims_test` still matches every triangle, shadow, decal, water patch and scatter field. Bone chains now drop the mirror bit a Mirror-class material gives them, since their temp header has no mirror fields (none of the 68 archives has such a chain). Tweened objects need their 0x34-byte record, and the scatter master tiles' sums are checked in 64 bits.
- **Animation checks** (`pcanimations.cpp`): `ParseChunk` walked past the member when a parent's data offset lay before its children's start (a 40-byte member that claims 1,500 children read about 12 KB past its end; it is now rejected as "truncated"), and `CheckVariations` accepted template offsets that do not start a list, from which the merge's `BuildVariations` would read pairs out of step. The 68 PC members and their PS2 twins pass as before, and the merge keeps all 11,381 state streams byte-identical.
- **Test builds.** A guarded function-local static in `pcprims.cpp` (`OPENBLOOD_TRACE_MATERIAL`) needed `__cxa_guard_acquire`, which the `-nostdinc++` build lines of `pc_prims_test` and `pc_models_test` do not link. It is read once without a guard now.

## Review of the game overrides (26 November 2026)

A review of the port copies in `port/hitman3/` and `port/engine/{zwindows,geomsbase,eventsbase,fysix}/` against their `src/` originals (`port/overrides.json`) found these, all fixed:

- **`ZOSD::EnableOSDElement` was not the game's.** The port copy (`hitman3/gui/_sdl/hudlayoutoverridesdl.cpp`, added with `pc_hud_size`) ended with the tail of `ZOSD::LoadInit`, storing `m_rWestOutline` in `m_aCornersOutline[3]` and enabling the frame update, instead of the game's: for `OSDELEM_HINT` the hint `m00/Tutorials/H01_GetToPier` when no text shows, then `m_bShowOSDElement = true` and `m_fLastOSDElemShow`, which start the element's blinking (`src/hitman3/gui/osd.cpp`). The PS2 code at 0x3a5d60 has the `AddHint` call, the two `sb 1` at 0x8f4 and 0x8f5 and the time store at 0x8f0, and no outline store; the PC's 0x660780 is the same. With the PS2 layout every briefing's close (`EnableOSDElement(OSDELEM_ALL)`) put West's shadow in East's compass slot, and the blinking element started in whatever phase it was left. The docs that described the store as the PS2's and the hint as the PC's are corrected.
- **Tables keyed by object pointers filled up.** The key labels of the action, pickup and drop menus (`ingamemenusoverridesdl.cpp`, eight entries) and the ragdoll frame guard (`engine/fysix/_sdl/ragdolloverridesdl.cpp`, eight entries) never free an entry, and each scene makes new menus and a new ragdoll container. Once eight addresses had been seen, a new menu got no label (no key cap, no `[G]`, no PC-data pad glyph), and every new ragdoll shared entry 0, reset on each call: two such ragdolls active at once took it from each other and the guard never skipped a frame, so above 30 fps they stepped 0.025 s every frame. Both now give a new object the entry used longest ago; objects in use touch theirs every frame.
- **The Lua mods could read past the captured script imports.** `ScriptLoaded` (`engine/eventsbase/_sdl/scriptcoverridesdl.cpp`) passed the capture buffer to `PortModScriptLoaded` when a script's `Imports` read fewer bytes than its import list describes, the case `ScriptCheckImports` logs; `PushScriptImports` walks the whole list, so it read the previous script's bytes or past the buffer. Only a complete capture is passed on now.
- **`OPENBLOOD_SCRIPT_CHECK`'s list outlived the level.** It kept the names (pointers into the unloaded level image) and REFs of earlier scenes' scripts, and a reported script, whose REF was cleared, was added again nameless by its next update and reported anew. `ScriptLevelDetach` now empties the list (`ScriptCheckForget`), and a reported script stays listed, marked.
- **`PortLiveRatingStats`** (`hitman3/levelcontrol/_sdl/levelcontroloverridesdl.cpp`), which the debug overlay and `obm.rating.live` call, dereferenced 47 without a check while a scene loads, and the preferred weapon's kill count without the test the game's `MissionCompleted2` makes.
- **Launcher.** A key rebind swallowed every key release while it waited, so ImGui kept the Enter that started it held and missed the next press of Enter; releases now reach ImGui. A custom level with a `scene_code` based on M00 or M13 renamed slot 1 or 11 but started slot 0's or 12's briefing; both now use one slot (`CustomLevelSlot`). A frame rate between the listed ones (the ini takes 30 to 240) showed as 30 and now shows the listed rate below it. The mission page reopened on Requiem when the last choice was a mod level. With the PC version, a PS2 disc image set as `pc_install` passed the check and played the disc with the PC version's settings; the PC version now needs a PC installation (`CheckPcInstall`). The capture hook (`OPENBLOOD_LAUNCHER_CAPTURE`) leaked its texture or readback buffer when the other failed and did not check the map.

## Mod runtime and debug overlay review (26 November 2026)

A review of `port/engine/mods/`, `port/engine/debug/` and the mod API against what a hostile or broken mod can pass. Each bug below was reproduced with a test mod or read from the engine code it calls, and fixed; the test mods are in the review worktree's `build/review/mods-*` (storage, networking, API abuse, props).
- **Safe mode ran no built-in mod.** `ModManagerIsModActive` and `ModManagerActiveOrderGet` returned nothing in safe mode, so `OPENBLOOD_NO_MODS=1` also stopped the rating, cheats and the other built-in mods ([builtin.md](../../modding/builtin.md) says they run). Safe mode never scans an installed mod, so the active set is the built-in mods alone; `mod_parsers_test` now checks the load order.
- **Forged refs.** `ModRefToBaseGeom` checked static refs against the base-geometry memory manager but passed dynamic ones on. `ZFixedSizeMemoryManagerBase::REF2Ptr` compares a block's id with the ref's generation cut to `int16`, and a free block's id is negative, so `65535 * N + i + 1` reached free block `i` and its stale `m_pExtraGeom`. Dynamic refs must now name an allocated block.
- **`obm.storage.write` of a table that holds itself.** The conversion visited a table once per path to it, to a depth of 32, in C and outside the instruction budget, with every node allocated outside the Lua heap: `t[1..4] = t` never returned. It now stops at the reader's limits (131,072 values, 1,024 keys per object) and raises an error, which also keeps every stored value readable (a larger one was written and then read back as `nil`).
- **Engine buffers.** `obm.scene.load` (`ZScene::m_SceneName[260]`), `obm.mission.fail` and `set_objective_text` (`ResourceCollection::GetResourceText`'s `key[200]`, the briefing's 128-byte texts) and `obm.scripts.send` (`RegisterZMsg` past `m_pZMsgStrings[1024]`) wrote past fixed buffers for long or many strings.
- **ImGui from Lua.** `slider_float` passed the mod's format string to ImGui's printf; `combo` gave ImGui strings converted from numbers that nothing referenced; `end_disabled` without `begin_disabled`, and a window left open inside a popup after an error, unbalanced ImGui's stacks. `obm.ui` now keeps one stack of the windows, popups and disabled blocks a listener begins and ends what is left, innermost first, after each listener.
- **GPU resources.** `obm.props.remove`/`clear` and `obm.models.replace`/`clear` from `hud_draw` or `ui_draw` released buffers that the scene's draw list, already built for the frame, still bound at submit; those releases now wait for the next frame start (`ModGlbReleaseDeferred`, `ModLuaModelsChanged`). Re-spawning a prop with another model leaked its two buffers each time. A hot reload kept meshes built from a mod's `.glb` after their replacements ended. `obm.hud.load_image` had no size limit; it now shares the `.glb` texture upload (4096 x 4096).
- **NaN and infinity.** They passed `SDL_clamp` into time and look scales, light colours (an undefined float-to-int conversion), prop scales and 47's position. The functions that keep such values now raise an argument error for them.
- **Networking.** On Windows a datagram sent to a gone peer made the next `recvfrom` fail with `WSAECONNRESET`, which ended `obm.net.poll` for the frame, so a mod that sent to every peer never read the live ones (reproduced: a send to a closed port, then to itself, polled 0 packets; now 1). The socket has `SIO_UDP_CONNRESET` off, and datagrams over 1,400 bytes are dropped instead of being delivered cut (POSIX) or ending the poll (Windows).
- **Debug test drivers.** The `pctuning climb` guide, the `models closeup` actor order, the `OPENBLOOD_SCENEFX_WALK` start and the `pcfixes` water frame were kept from the first run in a session, so a restart used the first scene's freed objects or the wrong place ([debug-ui.md](debug-ui.md)).

Left as they are, for a decision:
- `obm.api` calls the script interfaces as the compiled scripts do, and they trust their arguments: refs are not checked against the class an interface expects, nor indices against their tables (`Silevelcontrol__Settargetnum(ref, 100000)` writes past `m_arTargets`). Closing it needs per-interface argument metadata or an allowlist; [lua.md](../../modding/lua.md#security-model) now says so.
- The heap limit applies to every allocation while a mod's call is running, also to the runtime's own pushes in engine hooks that a mod's call triggers (`actor_killed` from `obm.world.explode`, `mission_outcome` from `obm.mission.complete`). Near the 256 MB limit such a push raises through the engine's C++ frames to the mod's `pcall`.
- The copies of strings passed to `obm.api` are freed by a hot reload while the scene's scripts may still hold them.
- Lua's pattern matching runs in C, outside the instruction budget ([lua.md](../../modding/lua.md#instruction-budget)).
- The `.glb` texture cache keeps up to 64 models' textures for the session and is not cleared by a hot reload.

## Renderer review (26 November 2026)

A review of `port/engine/drawing/` and `port/shaders/`. The draw list records the frame's calls and passes and binds their textures and buffers only in `DrawListSubmit`, so a GPU object released between a `DrawListAdd*` and the submit is bound after SDL has freed it; most of the bugs below are that kind or a per-frame static that a second view overwrote. None showed in the 13-mission sweeps; each was found by reading and, where a run can reach it, checked with one.
- **Post filter bloom target.** `ZPostFilterSDL::Update` draws the bloom list into its own bloom target through a pass added with no owner (`DrawListAddPass(pList, 0, 0, bloom, true)`). `~ZPostFilterSDL` cancelled only the passes carrying the filter and then released the targets, so a filter destroyed mid-frame left the frame drawing into a freed texture. The pass carries the filter now, and a cancelled pass that drew into a target of its own skips its calls (`SDrawPassSDL::bSkipCalls`). Instrumenting the destructor showed no filter destroyed mid-frame in the M01 movie case or the sweeps.
- **Static projections and a picture-in-picture.** `StaticProjectionFlush` reset the frame's camera, so a second view drawn after the main view's flush recorded its characters over `s_aMeshes`, which the queued pass reads at submit, and replaced `s_Pass`. Nothing is recorded after the frame's flush now, as `shadowmapsdl.cpp` and `highlightsdl.cpp` already keep their first camera.
- **Mirrored cameras and mods.** `MirrorCameraFromSpace` called `ZCameraViewEntrySDL::UpdateMatrices`, which applies a mod's camera override and records the pose mods read to the main perspective camera, so with an override the mirror or PC water reflection showed the unmirrored override view, and the recorded pose ended each frame mirrored. A mirrored camera skips the hooks.
- **PC water groups.** `DrawWaterPc` skipped water patches of mirror group 16 and up altogether, not only their reflection; they draw without a reflected view now.
- **Mod post filter presets.** The atmosphere and shader presets raised `m_fNoiseMax` and `m_fNoiseScale` and never put them back, so a preset's film grain stayed after it was turned off. The custom post shader bound the depth target as a sampler where the device has no sampleable depth format (`bDepthSampler`), wrote alpha because its write mask was not enabled, and leaked the buffer of an empty shader file.
- **Blur.** `postfilter.hlsl`'s `Blur` divides by the sum of a tap pair's Gaussian weights; with a sigma under about 0.076 taps both underflow to 0 and the tap offset is 0/0. `PostBlur` draws no taps below a sigma of 0.1, where they add less than 1e-21.
- **Overflow and allocation failures.** `DrawListAddMesh` returns whether it added a call, so the PC material no longer gives its eight maps to whatever call was last when the list was full. The dot3 scratch buffer kept its capacity after a failed allocation and was then written through null. The movie upload and the capture readback check their transfer buffers and fence.
- **Cleanup.** One `ShaderBlobSDL` / `ShaderIndexSDL` / `ShaderCreateSDL` (`shaderssdl.cpp`) replaces the copies of the shader lookup and creation in eleven files. Debug switches read on every fill, clear, scatter entry, mirror, water group, character or post filter frame are read once. The capture burst that `CalcScissor` armed on a scissor-override change (the aid for the PIP flash above) is gone.

Checked and found sound: every uniform block in `port/shaders` lines up with the C++ that fills it (`SDrawUniformsSDL`, `SFragmentUniformsSDL`, the PC material and PC water rows, `SModSurfaceLights`, the enhance, shadow map, static projection, highlight and post filter blocks), and every program is drawn with the samplers `shaders.json` declares (the PC material always gets its eight extra maps). Render targets are made once when the GPU opens and never resized. Over the 13 missions in both versions no texture was released while its upload was pending or while the frame's calls used it, and no mesh buffer either.

Left as they are:
- `TextureRelease`, `TextureReleaseAll` and `MeshCacheClear` do not drop the uploads still queued for what they release. Uploads are queued while the views draw and sent by the same frame's `Present`, and textures and meshes are released only when a scene's buffers are installed, between frames, so nothing reaches it today.
- `InstanceBuffer` (`zoldviewpcmaterialsdl.cpp`) releases a PC-material instance's lit vertex buffer when its lights or matrix change, which would free a buffer the frame already uses if that happened twice in one frame; lights are gathered before drawing, so it does not.
- Shaders still `normalize` vectors that can be zero in degenerate cases (`PSBonePixel`'s decoded normal, `surface.hlsl`'s and `shadowmap.hlsl`'s derivative normals, a few in `pcmaterial.hlsl` and `staticprojection.hlsl`), and `SafePow`, `AlphaPasses`, `VSFull` and `GS_COLOR_SCALE` are copied between `.hlsl` files; changing them means regenerating `shaderssdl_generated.cpp`.
- The PC material's white cube and the mod's custom post shader and pipeline are not released at shutdown.

### The M01 movie crash

One of three runs of the M01 opening movie from the disc (`M01_Esta.pss`, launcher mission 1, movies on) ended in an access violation in the NVIDIA Vulkan driver (`nvoglv64.dll`, `DrvPresentBuffers`, reading 0x4c230) under `vkQueuePresentKHR`, reached from `GpuEndFrame`'s `SDL_SubmitGPUCommandBuffer`. What the frame does during a movie: `GpuMovieUpload` copies the decoded frame into one movie texture, recreated only when the movie's size changes, with a transfer buffer released after the copy is recorded, and `BlitPicture` blits it to the swapchain in the same command buffer. Nothing in that path or in the draw list releases an object the frame still uses: instrumented runs logged no texture or mesh released with its upload pending or in use by the frame's calls and no post filter destroyed mid-frame, and render targets are never resized. The crash was not reproduced in 23 further runs of the same case, most of them beside other instances of the port (14 with the code the review started from, two of them instrumented, and 9 with its fixes). It is not attributable to the port's rendering from what the code and the runs show; the post filter fix above is the only lifetime bug found that could free a texture a frame binds.

## No GPU device (5 December 2026)

The port renders through Vulkan or Direct3D 12 on Windows and Metal on Apple devices. When SDL finds no such device (an old or missing driver, a remote desktop session, a virtual machine; before the shaders were built as DXIL too, also `SDL_GPU_DRIVER=direct3d12`), the launcher used to return without a word, and a direct launch played on in its no-GPU mode until `ZOldViewSDL::Clear` wrote into the draw list that was never opened. `GpuReportUnavailable` (`gpusdl.cpp`) now tells the player why in a message box and the launcher or the game quits (exit code 1). Under the offscreen or dummy video driver, the headless test runs, the game keeps running without drawing: `ZOldViewSDL::Draw` and `ZOldDrawSDL::QueueShadow` skip the draw list when it has no GPU, and M01 and M06 play 900 and 4,000 frames that way.

## Collision tree overflow with the Randomiser (8 December 2026)

M05 crashed a second into a Randomiser contract, writing to address 8 in `CNodeQuad::Init`, called from `CQuadtree::Move` through `ZTreeGroup::MoveDynamicGeom` while `ZEngineGeomControl::UpdateMovedGeoms` moved the frame's moved geoms. Each tree group keeps its dynamic geoms in a quadtree of 0x2800 nodes, and `Move` gave a node from the pool without asking whether one was left. The pool runs dry because `Move` clamps only a box's low corner up to 0 and its high corner down to 0xffff: a box wholly outside the tree (a position that is not a number, or one far out of the group's area on every axis, which the Randomiser's item swap and placed items can produce and the game itself never does) gets a negative size, `GetDepth` of it is below 0, and `CNodeQuad::Add` descends past the deepest level until the pool is empty. The port's `CQuadtree::Move` (`port/engine/collision/_sdl/quadtreeoverridesdl.cpp`) clamps both corners into the tree, as `AddMinMax` keeps such a box at its edge, and puts the geom in the parent node when no node is left, as `Add` does.

## Outfit changes and restored state (18 December 2026)

The native projectile code attaches a mark to a bone. Changing clothes can replace the surface while keeping the character, its reference and its skeleton alive. That is why checking the actor reference at draw time still let marks appear on a new outfit. See [Decal prims](prim-decode.md#decal-prims) for the renderer changes.

These checks used an instrumented macOS build with isolated profiles and Xbox 360 and PC data. Counts are renderer and game-state observations. The mission sweep covered loading each of the 13 missions and returning to M08 in the same process.

| Regression check | Expected result |
| --- | --- |
| M08, distribute 32 marks equally between 47 and another actor, change clothes, then repeat with the same model | Both the bone lookup and the age list keep the other actor's 16 marks. 47 has none. |
| M08, load a save containing eight splats and eight drag marks with Show Blood off | All 16 records load. None project during the initial pause or after resuming. |
| M08, toggle Show Blood with eight splats, eight drag marks, one pool and one scenery bullet hole | The projection count goes from 18 to 1 and back to 18 once the renderer processes the pending marks. |
| Create 23 trail marks and reload with one surface unavailable | The first eight trail slots are retired. The missing slot maps to −1 and later records follow the compacted slots with either visibility setting. |
| M03, call the mission projectile's mark routine against the actor running `M03_M03_Operasinger` | Both tested ammunition material IDs (0 and 1) respect the actor's blood switch. This checks the impact routine separately from the timing of the staged shot. |
| Save with Simplify strangle set to Disabled and auto-crouch enabled in Controls, then restart with the override Off | Loading the old save preserves the current Controls preference. |

`make port-test` covers the accessory count, wire modes, cosmetic rotation, wall slide at 30, 60 and 120 fps, and splat queue selection for saves. The scene checks above require game data.

## M05 pool skylight with Xbox 360 data (18 December 2026)

The skylight shattered and its `KillPlane` descended through the pool, but the wife survived. The dynamic collision tree covered a half-size of about 2.56 × 10²⁷ game units. Distant objects mapped to the same cell as the pool and filled the 64 candidate slots in `ZCollisionDamage::FrameUpdate` before the query reached her.

The Xbox loader had reversed the four grid bytes in a vegetation field. `EncodeScatter` saw zero rows and the converter substituted a 0x50-byte mesh placeholder. `ZScatterObj::CalcCenSize` then read past it looking for bounds at offset 0x78. The loader now preserves the grid bytes, packed vertex attributes and distribution bytes while converting the floats. The shared PC and Xbox converter rejects a scatter field it cannot encode. M05's tree half-size is now about 38,291 units.

`TestXboxScatter` checks the byte layout without game data. For the mission check, let the wife reach `Waypoint_InDoorPool` alone, then activate `Glass_Skylight`. She should take 100 damage. The guard and pool cleaner outside the falling glass should survive.

## NPC routes with Xbox 360 data (18 December 2026)

The Xbox scene loader swapped the first four bytes of each `PF4RunTime::ZLink` as a single integer. The engine reads two 16-bit fields there, travel cost and destination node. In A New Life all costs are zero, so every link pointed to node zero in its destination graph. This changed 102 of 162 destinations. With separate 16-bit conversions all 162 links have a reverse connection. Across 25 scenes with links on the World disc, the conversion corrects 2,261 of 3,806 destinations, including 48 outside their destination graph.

`TestXboxScene` checks a link with distinct cost and node values through the archive reader. For a gameplay check, skip the M05 intro on difficulty 0 and stay at spawn. Vinnie should climb the stairs into `M05_MH_Hallway_201`. With gunfire at the hedge, check separately whether he receives the alert and whether he reaches `Pos_HidingPlace` in `M05_MH_Storage_101` once he starts fleeing. The guards can react without Vinnie starting to flee.

## Dialogue timing with Xbox 360 data (18 December 2026)

In the Xbox 360 [localization table](../../internals/formats/loc.md), folder offsets are little-endian and sound IDs are big-endian. Reading both as little-endian left Vinnie's opening speech without a valid handle. The M05 script called `Zhm3Actor__Playlocaleresourceasspeech` and skipped `Audio__Setnotifytarget`. This brought his departure from the couch forward and changed where he was when the guards reacted.

`TestXboxLocaleSounds` covers nested folders, repeated offsets, optional strings, sound-only entries and a truncated ID. On the World ISO, 42,931 nonzero IDs failed the sound table lookup before conversion. After reading all 55 LOC files through the port's Xbox archive reader, all 42,942 nonzero IDs refer to records in their own scene's SND table.

### Steam and Xbox scene comparison

The macOS port ran both data sets with difficulty 0, the same loadout and seed 47. The stock `--deterministic` option disables the sound engine and suppresses gunshot reactions. For the controlled comparisons a local test build kept the sound engine running against SDL's dummy audio device with the virtual frame clock. Audio playback still has its own clock. These are first observations sampled roughly five times per simulated second, not guaranteed frame numbers for a retail run.

- **A New Life.** At 30 fps, equip the SMG at frame 24, aim at the hedge at (−3850, 45, −1940) and fire at frames 54, 59, 64, 69 and 74. Before conversion, Vinnie started moving at frame 114 on Xbox data and 264 on Steam data. Only the Steam run reached the panic room. After conversion he started moving at 264 and reached the room at 654 on both. In a separate run, activating `Glass_Skylight` at frame 1170 killed his wife by sample 1212 on both.
- **Timing sensitivity.** With five shots spaced a quarter second apart starting 1.8 seconds in, both data sets sent Vinnie to the panic room at 30 fps and neither did at 120 fps. A later burst at 120 fps sent him there on both. In two pairs of real-time runs with the standard build, each data set reached the room once. Some guard paths still diverged after the alert.
- **Other openings.** All 13 missions loaded on both data sets. A Vintage Year had nine additional PC tourists marked `PC_ONLY`. Till Death Do Us Part had 19 additional PC characters marked `NO_PS2`. In A Dance with the Devil, `PartyGuardBehindTank` chose different first destinations with seeds 47 and 2 and the same destination with seeds 1 and 23. This remains a difference to investigate.

## Xbox 360 mission results (18 December 2026)

The iPhone displayed the pool backdrop and the Restart and Continue buttons after M05. The shared menu reader skipped eight blocks in the disc's `postmiss.xml` because `ReadBool` expects `True` and the file uses `PS2="true"`. The menu converter now normalizes those platform selectors. `TestXboxPostMissionMenu` checks that comments and other platforms stay intact.

The 11 post-mission scenes use 1280 × 720 panels and meters inside a layout the port renders at 640 × 480. Halving both axes left the last rows below the panel. The converter now scales those graphics to half width and two-thirds height. All 13 newspaper scenes already have page and photo sizes matching the PC data. Their article fonts also use page units. The converter preserves these sizes and the glyphs' byte fields. `TestXboxScene` checks the font conversion.

To reproduce, complete Quick Play in M05 or M03. Check the statistics through the last row, then the noise and violence meters, rating and earnings. Continue to the newspaper and check the headline, photograph and article columns.

## Steam and Xbox 360 mission comparisons (18 December 2026)

The macOS port ran the Steam archive and World Xbox 360 ISO in separate user directories. The sweep covered 116 paired gameplay runs and 11 paired Quick Play results checks. These are short scenarios with the same engine on both sides. They cannot establish how the original executables behave or how a physical iPhone schedules frames.

### Sound controller conversion

The Xbox loader reversed whole 32-bit words in the packed sound graph. Some controllers store separate bytes or two 16-bit fields in a word. In Flatline a RandomLoop with two to four loops, 70 percent probability and settings 1 became zero to zero loops, probability 1 and settings 70. This matters for gameplay because sound controllers, AI and effects all draw from the same random generator. In a trace of The Murder of Crows, the first different call followed RandomPlay. Steam selected a sound entry while Xbox went straight to a script random call.

`SoundControllers` now restores byte flags and converts the shorts independently. Across 70 disc sound graphs the six affected controller types had 320 entries. Decoding the original fields as big-endian and checking the converted fields as little-endian showed 308 changed entries in 39 scenes, including all 13 main missions. All 320 agreed after conversion. `TestXboxSoundControllers` reproduced seven failed checks before the change. Run `ctest --test-dir build/port/cmake -R openblood_xbox360_test --output-on-failure` for the synthetic regression test.

### Scenarios and remaining differences

- **Openings.** At 30 fps on Professional, seed 153, match actors by full name and compare positions every 15 frames through frame 540. The 1,026 shared actors started at the same positions within 0.01 game units. Door names, positions and lock states matched for 789 doors at frame 60. The two crowd differences described above remained. M01, M09, M10 and M11 had shared actors more than 100 units apart at some point. In M11, a trace first split at a random waypoint selection before the player took any action.
- **Movement.** On Normal, seed 42, pause and resume, change disguise, run toward a shared actor's initial coordinates for up to ten seconds, stop, and restore the suit. All 11 main contracts accepted the path request and produced matching sampled player positions. Several walks were still in progress at the cutoff. These tests used the Lua disguise command and did not exercise the change animation.
- **Results.** Force completion with `obm.mission.complete_all()` at frame 40. In all 11 contracts on both sources, Continue advanced through LevelPerformance, LevelPerformance2 and MissionBreakdown to the mission's newspaper. This bypasses normal exit conditions.
- **Gunfire.** On Rookie at 30 fps, seed 47, equip the MP7 at frame 75, aim 620 units forward and 80 below the player's origin at 99, fire at 120, 129, 138, 147 and 156, verify 20 of 25 rounds remain, then holster at 210. Sample through frame 570, counting each shared actor once if positions differ by more than 100 units. For the controlled run a local diagnostic build kept audio enabled with the virtual clock and mixed 1,600 stereo frames per audio update at 48 kHz. At 120 fps it mixed 400. These changes were confined to the test executable.
- **Interpretation.** The controlled 30 fps count went from 32 to zero in M06 and 19 to two in M12. M03 still had 15 and M11 had 19 on two runs after conversion. In M02 and M04 even the Steam runs differed on repeat. A short real-time check with the regular build still gave different alert counts in M06 and M12. Matching a controlled run does not imply identical damage, timing or patrols in normal play.
- **A New Life.** The same hedge burst starting 1.8 seconds in sent Vinnie to the panic room on both sources at 30 fps and neither at 120 fps within the 26-second test window. Moving the first shot to 2.2 seconds at 120 fps sent him there on both. Activating the skylight at frame 1170 at 30 fps registered one accident kill on each source, with the wife dead by the sample at 1215.

## Follow-up on patrols, sound propagation and frame timing

The two data sets specify different routes for the guard behind the tank in A Dance with the Devil. The original M11 property stream gives `Hell!Guards!PartyGuardBehindTank!Waypoints!List` the mode `LOOPING` on Steam and `RANDOM` on Xbox 360. Comparing the 448 Steam and 439 Xbox PathFollower records across the main missions found 438 matching records. Steam also has nine extra entries in M01. Forcing the M11 guard to loop in a diagnostic build moved the first difference in random calls from index 741 to 788 at seed 153. Other characters still diverged. The loader respects the source patrol mode.

### A New Life

Use the five-shot hedge test above with seeds 23 and 47. For each run, equip at 0.8 seconds, aim at 1.45 seconds and fire every quarter second from 1.8 seconds, rounding each action to the nearest frame. Sample actor positions twice a second for 26 seconds. Use `obm.mission.level_time()` for elapsed simulation seconds. The results screen and `obm.mission.game_time()` interpret the same 1,024 ticks per second as milliseconds.

1. **Clock.** At 120 fps, 3,120 frames used to advance the simulation by 24.375 seconds. Carrying fractional ticks between frames gave 26 seconds at 30, 60 and 120 fps. The clock fix alone restored the seed 47 panic-room outcome at 120 fps.
2. **Doors.** In four pairs with seed 23 at 30 fps, only the Steam run sent Vinnie to the panic room. The outside guards heard the same shots. The first different sound notification was a door heard only by `FBI_Patrol01` at tick 3447. Its script then requested a random position. Reconstructing the Xbox sound graph planes restored the notification at the same tick and distance (175.7 units). All 111 notifications in the replay agreed on tick, listener, event type and distance.
3. **Hearing.** At 120 fps the first two outdoor guards checked the gunshots at ticks 2022 and 2030 in the seed 23 run. Advancing the listener rotation at the original rate moved those checks to ticks 2116 and 2150, as at 30 fps. This only changes NPC sound processing. It does not force any guard or target to take a particular action.

After all three changes, the controlled Rookie runs used 48,000 audio samples per second divided evenly between frames. All 12 runs fired five shots (25 rounds down to 20) and sent Vinnie to the panic room. In every pair both sources gave the same first sample in the room and no shared actor exceeded 100 units of separation. The front guard received gunshot notifications at ticks 2116 and 3140 and the back guard at 2150 and 3174 throughout. Arrival still varied with frame rate. With seed 47 the first sample in the room was at 21.5 seconds at all three rates. With seed 23 it was at 21.5, 22 and 16.5 seconds at 30, 60 and 120 fps respectively.

### Replaying variable frame times in A New Life

With the standard macOS build, a 120 fps cap, dummy audio and seed 47, Vinnie reached the room twice in four Steam runs and once in four Xbox runs. The debugger stepped 3,120 frames per run. These took 31.6 to 45.9 simulation seconds, so firing on the same frame numbers did not reproduce the controlled shot times. All eight runs spent five rounds.

A separate diagnostic build recorded the cycle delta at each `StepTime` and the queue depth at each mixer update in a live pair. Replaying both frame sequences against both data sets with both audio queue sequences gave eight runs. With the Steam frame sequence (first shot at 2.219 seconds) Vinnie was in the room by 22.4 seconds in all four. With the Xbox sequence (first shot at 2.153 seconds) he stayed out through 31.38 seconds in all four. Swapping the audio queues had no effect on that outcome. Each Steam/Xbox replay pair agreed on Vinnie's sampled rooms and all 32 actors stayed within 100 units of their counterparts.

The replays reproduced the live outcomes but some paths changed even on the same data. The live Steam capture first showed Vinnie in the room at 18.12 seconds. The diagnostic replay uses a virtual clock for script and pathfinding budgets. Those budgets remain a possible source of variation. This test varied the whole frame sequence, so it cannot isolate the first shot or reproduce a player's precise speedrun.

### Other missions

Repeating the 30 fps gunfire test after the clock and sound graph fixes still showed shared actors more than 100 units apart in M03 (26), M11 (21), M10 (12), M12 (4) and M04 (3). M02, M06 and M08 had none, although the player's final health differed in M08. These are counts from a single pair per mission. They do not distinguish a data difference from variation between runs.

### Xbox sound graph audit

Across 70 World ISO sound graphs, 1,102 of 1,510 exit normals differed from the plane defined by the corners by at least 0.0001 or were invalid. This included 48 non-finite normals. `SoundExitNormal` uses the normalised cross product of the first two edges from the first corner. After loading through the archive reader, all 1,510 normals agreed with `tools/port/scene/sgp.py` and all 1,509 exits with matching corners on Steam agreed with the Steam normals within 0.0001. `TestXboxSoundGraph` checks opposite winding, a non-finite value and a finite but incorrect direction.

## Comparing 30 and 120 fps with sound

Run `python3 tools/port/tests/mission_timing_test.py build/port/cmake/openbloodmoney <data>` with a Steam ZIP, PC directory or Xbox 360 ISO. This runs the port twice per seed in temporary profiles, checks that the MP7 fired five times, and samples the guards and Vinnie at each common 1/30 second. It needs the local game content and a working graphics backend. It never writes to the player's profile.

The test sets `OPENBLOOD_DETERMINISTIC_AUDIO=1` alongside `--deterministic`. Normally deterministic runs have sound disabled. The opt-in mixer consumes 48,000 sample frames per simulated second without opening a device, so guards can hear shots and dialogue can finish even when the debugger stops between frames. Live sessions continue to use the device clock.

### What changed

- In the first frame of M05, draw 81 from the shared random sequence went to a script at 30 fps and to a particle emitter at 120 fps. Each script owner now gets separate sequences for decisions, destination searches, list and waypoint choices, speech and actions. Gait, gaze, aim, draw speed, weapon spread and recoil use the actor or weapon reference. A synchronous message can run on the sender's thread, so nested calls use the recipient until the handler returns.
- These streams keep the game's 15-bit generator and change the order of its draws, including at 30 fps. A seed from an older build can now produce another route. A mission restart or explicit developer seed resets the streams. Loading a save restarts them from the saved engine seed. The save layout is unchanged and does not contain the individual stream positions.
- Splitting scheduled work over four frames changed the ordering of startup scripts and off-screen priority messages. These now run together at the start of each original gameplay interval. Visibility and hearing budgets advance at the end. See [Frame timing](frame-timing.md) for the other per-frame systems.
- In the opening of M06 the PS2 path pools ran out of blocks. Instrumenting the no-buffer branch of `ZActor::MoveToPosition` counted 2,547 retries at 30 fps and 2,627 at 120 fps over four seconds of the Steam scene. Raising each of the three block counts to 128 removed those failures. Off-screen NPCs accumulate their own elapsed time for avoidance, collision and position updates. Becoming visible immediately consumes the pending time.

### A New Life regression at `79516db`

The first off-screen steering pass must still run immediately. Deferring it to the fourth render frame left the target at his authored height 15.7 units above the floor for two samples. `ZHumanBoid::FrameUpdate` now recognises the actor's first full update and grounds its tracker before the actor uses it.

On macOS, the two frame rates and both game data sets gave the same first observations on the 30 Hz sample grid. All eight replays saw the first FBI alert at step 62 (2.067 s) and Vinnie moving at step 283 (9.433 s). His first sample in the panic room was step 464 (15.467 s) for seed 23 and step 643 (21.433 s) for seed 47. Through the first 12 seconds the largest 30 vs 120 fps separation was 0.0 units to one decimal place for Vinnie, 37.0 for his escort and 46.4 for the outside guard. The test allows one sample of timing variation and checks the opening positions within one unit for Vinnie and half a metre for the guards.

With a third seed (153), Vinnie instead went to the entrance hall and then the hall. He did not reach the panic room in 24 seconds on either data set at either rate. The room sequence matched at half-second resolution. The 60 fps runs for seeds 23 and 47 also matched the room sequences at that resolution.

These measurements cover the scripted burst in this port. Live input, device frame pacing, later combat and the original retail executables are separate tests.

### Gunfire in other missions

With the same virtual mixer, repeat the Rookie MP7 test above at 30 and 120 fps, seed 47. Compare NPC positions by full name at matching times over 12 seconds. Each name was unique within its scene. The table counts a character once if the separation ever exceeded 100 world units. Each column compares frame rates within the same data source.

| Mission | Actors per run | Steam | Xbox 360 |
| --- | ---: | ---: | ---: |
| M03 | 79 | 12 | 9 |
| M06 | 130 | 6 | 9 |
| M10 | 129 | 1 | 2 |
| M11 | 123 | 4 | 6 |

The M03 Steam run ended with 150 health at 30 fps and 61 at 120 fps. The Xbox data gave 77 and 128 respectively. The direction of that difference changes with the scene data. This sample does not establish a general damage multiplier. It does show that combat outcomes can still diverge. In M11 the player took no damage in any of the four runs.

## Steam files on two port revisions (18 December 2026)

The macOS builds of v0.1.16 (`a953a3b`) and `79516db` used the same extracted Steam installation, separate profiles, Rookie difficulty and the deterministic clock. Times below are frame number divided by the requested frame rate. This keeps the old clock drift in the comparison. The Windows executable was not part of these runs.

### A New Life with sound

The unmodified v0.1.16 port disables sound under `--deterministic`. With sound disabled on both revisions, all five shots fired but no FBI agent entered alert or combat in any of the 12 hedge replays. Those runs cannot test the response to gunfire.

For the sound test, a separate build of v0.1.16 used only the offline mixer from `79516db` and the opt-in switch in `ZDllSoundSDL` startup. It kept the old listener rotation, clock, random sequence and movement code. To reproduce that build, apply the `soundsdl.cpp` changes through the mixer cleanup, omit the `DispatchSoundEvents` override and enable sound creation with `OPENBLOOD_DETERMINISTIC_AUDIO=1` in `sysinterfacesdl.cpp`.

Replay the M05 hedge burst described above for 26 seconds. Sample Vinnie's room every 0.1 seconds. Each time below is the first observation in the panic room. Hall means he was still in the hall at the cutoff and had never entered the panic room.

| Seed | v0.1.16 with mixer, 30 fps | v0.1.16 with mixer, 120 fps | `79516db`, 30 fps | `79516db`, 120 fps |
| ---: | ---: | ---: | ---: | ---: |
| 23 | 21.6 s | Hall | 15.5 s | 15.5 s |
| 47 | 16.4 s | Hall | 21.5 s | 21.5 s |
| 153 | 21.8 s | 23.3 s | Hall | Hall |

On `79516db` the destination matched across rates for each seed. The same seed can produce a different route across revisions because the allocation of random draws changed. These three samples cannot establish the probability of taking either route. Later guard movement still varied. For seed 47 the escort's largest separation between rates was 37 units over the first 12 seconds and 432 units over the full 26 seconds.

### Unmodified builds with deterministic sound disabled

With seed 47, compare positions by full actor name every half second from the first gameplay frame through 12 seconds. Count each actor once per mission if the distance between its 30 and 120 fps positions ever exceeds 100 units. The opening runs leave 47 stationary. The gunfire runs use the five-shot MP7 sequence starting at 4 seconds in M03, M06, M10 and M11. These runs exclude reactions that require the sound system.

| Mission | Actors | Opening v0.1.16 | Opening `79516db` | Gunfire v0.1.16 | Gunfire `79516db` |
| --- | ---: | ---: | ---: | ---: | ---: |
| M01 | 71 | 18 | 3 | — | — |
| M02 | 99 | 43 | 20 | — | — |
| M03 | 79 | 17 | 3 | 20 | 7 |
| M04 | 47 | 12 | 1 | — | — |
| M05 | 32 | 9 | 0 | — | — |
| M06 | 130 | 70 | 7 | 69 | 4 |
| M08 | 111 | 77 | 3 | — | — |
| M09 | 104 | 31 | 1 | — | — |
| M10 | 129 | 33 | 1 | 34 | 1 |
| M11 | 123 | 30 | 6 | 30 | 6 |
| M12 | 76 | 19 | 3 | — | — |

Across 1,001 actors in 11 openings, 359 exceeded the threshold in v0.1.16 and 48 in `79516db`. In the four gunfire tests the counts were 153 and 18 out of 461. M13 was tested separately because its opening advanced the game clock by less than three seconds over the same frame budget.

M02 accounted for 20 of the 48 remaining opening differences. Repeating all four M02 runs reproduced the recorded actor and player samples exactly at each revision and rate. Comparing **between revisions** at a fixed 30 fps also showed 307 of the 1,001 actors exceeding the threshold. Improved consistency across rates does not imply identical patrols across versions.

## Steam retail and high frame rates (18 December 2026)

### A New Life, Rookie

The Windows reference was the original Steam executable, build 251797, at 1600×1200 and roughly 43–44 fps. The first group of six idle starts and three five-shot MP7 trials used a temporary profile. Positions were sampled about every 16 ms. Times from the first visible gameplay frame have about 0.05–0.10 s uncertainty. The macOS port replays start at simulation frame zero. The fade, the unknown retail seed and the precise location of bullet strikes limit direct comparisons.

Run `python3 tools/port/tests/mission_timing_test.py build/port/cmake/openbloodmoney <data>` for the hedge burst. Add `--idle` to leave 47 at spawn. Use `--seed` to select an individual case. The tests use deterministic audio and compare the two render rates at each common gameplay tick. They check the first 12 seconds of movement and the destination, allowing one tick of timing error. The values below are seconds from simulation start at `2a74999`.

| Scenario | Seed | First walk | Jogger starts | Destination | Steam files, 30 and 120 fps | Xbox 360 files, 30 and 120 fps |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| Idle | 47 | 9.333 | 21.900 | Upstairs | 29.033 | 29.033 |
| Idle | 153 | 6.167 | 29.000 | Upstairs | 25.800 | 25.800 |
| Burst | 8 | 9.333 | — | Upstairs | 26.933 | 26.933 |
| Burst | 23 | 9.367 | — | Panic room | 16.467 | 16.433 |
| Burst | 47 | 9.333 | — | Panic room | 22.667 | 22.667 |
| Burst | 153 | 6.167 | — | Upstairs | 25.833 | 25.833 |

Upstairs means Vinnie's Y reached 399. Panic room means he entered `M05_MH_Storage_101`. Every burst in the table first registered an FBI alert at 2.067 s. Seed 8 previously split between destinations. Both branches occurred in retail, where two bursts sent Vinnie upstairs and one sent him to storage 20.52 s after the first shot. The port's table uses a different time origin. The exact hedge impacts in retail could not be verified.

The retail jogger started at 21.39–21.50 s or 28.59 s. His moving speed was about 217 units/s, which the port also reproduced. Previously a shared animation roll could change his routine by seven seconds. Even with the same clips, holding each last pose for one render frame moved seed 47's start from 21.900 s to 21.733 s at 120 fps. We now hold the last pose through the gameplay interval.

The retail target began walking at 5.70–5.97 s and reached the upper floor at 25.23–25.51 s. His elapsed travel time was 19.53–19.55 s, compared with 19.63–19.70 s in these idle port runs. The port selected different opening speech clips across seeds. In a separate trace, line 01 preceded a roughly six-second start and line 03 a roughly nine-second start. None of the six retail idle samples showed the longer delay. The retail line IDs are unknown. Matching travel speed alone does not establish a match for the dialogue wait.

In the seed 153 idle replay, the first camera view promoted scripts after three render frames. At 120 fps this changed the order of the escort's seated animation and Vinnie's instruction to follow. The escort used the 13-frame fast get-up instead of the 39-frame one. The camera countdown now follows gameplay ticks. Sound stop notifications also wait until the tick's actor pass finishes. The escort's maximum opening separation fell from 211.9 to 3.8 units on both data sets. See [Frame timing](frame-timing.md) for the engine changes.

### Intermediate rates

At `2a74999`, the four Steam-data hedge replays at 44, 60 and 120 fps agreed on the destination for each seed. Seeds 8 and 153 went upstairs. Seeds 23 and 47 reached storage. The exact timing still varies. For seed 47 the first storage sample came at 21.82 s at 44 fps, compared with 22.67 s on the 30 and 120 fps test grid. At 43, 45, 60, 90 and 144 fps the first storage sample fell between 22.70 and 22.80 s. These extra runs sampled about ten times a second and rounded each input to a render frame. A second 44 fps run reproduced the same actor samples through 25 seconds.

### Wider sample

Repeat the 12-second Steam comparisons above with seed 47 and deterministic audio disabled. Count each character once for each measure if any half-second sample differs. The baseline is the port at `0131a35`.

| Replay | Characters | Over 100 units before | After | Different AI state before | After |
| --- | ---: | ---: | ---: | ---: | ---: |
| Eleven idle openings | 1,001 | 48 | 22 | 114 | 31 |
| Four gunfire openings | 461 | 18 | 13 | 46 | 20 |

The remaining idle differences over 100 units were in M02 (10), M03 (3), M08 (2), M10 (1), M11 (3) and M12 (3). Gunfire differences remained in M03 (7), M06 (3) and M11 (3). In M03 the player's final health was 122.33 at 30 fps and 128.33 at 120 fps. This is a fixed-seed comparison within the port. Only M05 has a live retail timing reference here.

The build before aligning the initial camera countdown and sound notifications had 16 idle outliers and 12 under gunfire. It failed the M05 escort test on both data sets. The build at `2a74999` kept the corrected startup order despite the increase in those counts.

### Follow-up on retail dialogue and intermediate rates

Five more idle trials on the same retail Steam build used standard equipment. Vinnie started walking at 8.37 s on a fresh launch, then 8.24, 6.99, 7.38 and 8.42 s on four restarts. Together with the six earlier samples this establishes multiple start times. The stationary periods after turning are consistent with three speech durations. The retail M05 script contains four choices with the same selection thresholds as the port. No playback ID was confirmed and none of the eleven starts took nine seconds. Keep the four choices and the wait for speech completion.

In the 44 fps port trace for seed 47, Vinnie heard the front guard's first shot at 17.48 s and turned in the entrance hall. At 30 fps he heard a shot at 18.43 s after entering the hall. Moving just the scheduler to the interval boundary moved the early reaction to 45 fps. Aligning the vision checks as well fixed both cases. See [Frame timing](frame-timing.md) for the clock and first-view changes.

Run the following with a Steam install or Xbox 360 ISO as `<data>`.

```sh
python3 tools/port/tests/mission_timing_test.py build/port/cmake/openbloodmoney <data> --seed 47 --fps 43 --fps 44 --fps 45 --fps 60 --fps 90 --fps 120 --fps 144
```

The test samples the first render frame that completes each gameplay interval. Inputs round to the nearest render frame. At rates divisible by 30 the original one-tick timing limit and one-unit witness limit still apply. At other rates the test allows three ticks and 20 units for Vinnie to account for input and sample rounding. The guard limit is 50 units. These checks compare two runs of the port. Retail did not use this scripted input sequence.

| Steam data, seed 47 | First walk (s) | First storage sample (s) |
| --- | ---: | ---: |
| 30 fps | 9.333 | 22.667 |
| 43 fps | 9.349 | 22.721 |
| 44 fps | 9.318 | 22.682 |
| 45 fps | 9.333 | 22.667 |
| 60 fps | 9.333 | 22.667 |
| 90 fps | 9.333 | 22.667 |
| 120 fps | 9.333 | 22.667 |
| 144 fps | 9.333 | 22.701 |

The Xbox 360 data gave the same 30 and 44 fps measurements. Both data sets passed all six 30 and 120 fps scenarios. The burst with seed 8 reached the upper floor at 26.933 s at 30 fps and 26.900 s at 120 fps. With seed 23 the first panic-room sample was at 16.467 s on Steam data and 16.433 s on Xbox 360 data at both rates. The two idle replays on both data sets matched all sampled positions of Vinnie, the escort and the front guard during the first 12 seconds at 30 and 120 fps.

### Follow-up across missions

The same seed 47 comparison over 12 seconds produced these counts. Each character counts at most once per column.

| Replay | Characters | Over 100 units at `2a74999` | At `be75fb5` | Different AI state at `2a74999` | At `be75fb5` |
| --- | ---: | ---: | ---: | ---: | ---: |
| Eleven idle openings | 1,001 | 22 | 12 | 31 | 18 |
| Four gunfire openings | 461 | 13 | 11 | 20 | 16 |

Idle differences above 100 units remained in M02 (5), M03 (3), M08 (2) and M12 (2). Under gunfire M11 went from three to zero, M06 stayed at three and M03 went from seven to eight. M03's TouristFemale2 reached the lobby at 30 fps and remained in the auditorium corridor at 120 fps, 1,586 units apart at 12 seconds. Player health ended at 122.329 and 122.332, although damage arrived at different times. This sample covers opening behaviour with one seed. It cannot establish full mission parity.

### Guest assignments, door waits and weapon draws

Run the opening comparison with a PC directory, Steam ZIP or Xbox 360 ISO as `<data>`. Omit the mission switches for all 15 scenarios.

```sh
python3 tools/port/tests/mission_openings.py build/port/cmake/openbloodmoney <data> --mission M02 --mission M03 --mission M06 --mission M08 --mission M12
```

The report compares 30 fps with `--fps` (default 120) in temporary Rookie profiles with audio disabled. It samples every half second from 0 to 12 seconds, counting each actor once per measure. The gunfire replay equips the MP7 at 2.5 seconds, aims forward at 3.3, fires five shots from 4.0 to 5.2, checks the magazine and holsters at 7.0. Use the separate M05 test above for the hedge burst with audio enabled.

All 15 Steam replays with seed 47 preserved the recorded 30 fps samples from `be75fb5`. The table counts differences between rates within each build.

| Replay | Characters | Over 100 units before | After | Different AI state before | After |
| --- | ---: | ---: | ---: | ---: | ---: |
| Eleven idle openings | 1,001 | 12 | 4 | 18 | 4 |
| Four gunfire openings | 461 | 11 | 8 | 16 | 9 |

M02 assigned waiting guests once per render frame. M08 and M12 counted only one render delta while waiting at a door off screen. In M06 the MP7 became visible roughly 41 ms earlier at 120 fps, changing when nearby NPCs reacted. See [Frame timing](frame-timing.md) for the fixes.

Three idle gaps above 100 units remained in M03 and one in M08 (`TouristFemale_06`, 114.82 units at 1.5 s). M03 accounted for all eight gunfire gaps. In M10, `RoulettePlayer_04` now reports idle at 120 fps and moving at 30 fps at the 3.0 s sample. The positions agree to the nearest unit and the states agree again at 3.5 s.

An experimental change to steer visible actors once per gameplay interval reduced the largest M03 gunfire gap for seed 47, but changed final health at 120 fps from 122.33 to 118.33. With seed 153 it moved final health from 78 to 150 against 98 at 30 fps. The change was discarded. Check multiple seeds and damage as well as positions when investigating crowd avoidance.

Across Steam seeds 8, 23, 47 and 153, the number of actor runs over 100 units apart fell from 28 to zero for M02 idle, seven to zero for M06 gunfire, seven to one for M08 idle and six to zero for M12 idle. M03 stayed at 12 idle and 34 under gunfire. The seed 47 trace recorded 14 NPC shots at each rate. `BodyGuardSentry1` fired first at game tick 9,181 at 30 fps and 9,053 at 120 fps, a 125 ms difference. At four seconds he was already 16 units farther along the auditorium corridor at 120 fps.

With Xbox 360 data and seed 47, M06 gunfire gaps over 100 units fell from two to zero and AI state differences fell from eleven to one. M03 still produced eight gunfire gaps over 100 units. The largest was 1,997 units for `TouristMale3`. Health ended at 158.005 at 30 fps and 162.009 at 120 fps. These measurements compare frame rates in the port using each data set. They do not measure original Xbox hardware.

All six M05 scenarios on both data sets retained the same milestone times and maximum opening separations as `be75fb5`. Steam seed 47 also passed at 43, 44 and 45 fps.

### Per-frame movement and mission timing

Run these checks with the desktop port. Set `GAME` to the executable and `DATA` to the Steam installation directory or Xbox 360 ISO. Each test starts with a 30 fps reference run.

```sh
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --motion --fps 44 --fps 60 --fps 120 --fps 144 --fps 240
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --draw --fps 44 --fps 60 --fps 120 --fps 144 --fps 240
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --requiem --fps 44 --fps 60 --fps 120 --fps 144 --fps 240
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --seed 47 --fps 120
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --mission M03 --mission M08 --extended --fps 120
```

The movement check samples player coordinates and the mission clock in A New Life. It verifies that the first movement step uses the current input and that a one-poll stick press moves 47 exactly once. Across all six rates on both data sets, 47 ran 501.86–501.88 units in the first second. The clock stayed within one tick of the expected time.

The draw check equips the MP7 at 2.5 s in M03 and holsters it at 7 s, after the draw animation finishes. It measures the time from each command to the first frame with the new hand state. Each observed frame interval must overlap its 30 fps reference within one clock tick. Drawing took 0.486–0.500 s with Steam data and 0.521–0.533 s with Xbox 360 data. Holstering took 0.567–0.569 s with both data sets. Before the holster correction it took 0.567 s at 30 fps and 0.517 s at 120 fps.

In the seed 47 hedge replay on both data sets, Vinnie reached the panic room at 22.67 s at 30 and 120 fps. Steam M08's largest idle position difference dropped from 115 to 28 units after stabilizing near-equal path choices.

M03 still shows differences. In Steam seed 47, three idle actors and seven actors under gunfire differed by more than 100 units. The largest gap under gunfire fell from 1,586 to 213 units after correcting the draw timing. Run the opening check with `--mission M03 --seed 23` to reproduce a case where a second guard fired at 120 fps. Use `--strict` to stop on the first different sample, including animation, player or clock differences.

The player animation and holster changes increased the health gap at 12 s in two of four Steam M03 gunfire replays compared with `dbdf4c6`. In seed 23, 47 had 150 health at 30 fps. At 120 fps his health dropped from 106 to 97. In seed 153, health stayed at 98 at 30 fps and rose from 114 to 120 at 120 fps. The gap narrowed from eight to four points in seed 47 and stayed at twelve in seed 8. Steam M06, M10 and M11 retained 190 health at both rates with seed 47.

In that seed 23 replay, `BodyGuardSentry1` began the run animation at clock tick 3993 at 30 fps and 3976 at 120 fps. The initial animation speed was about 320.5 units/s in both runs. Waiting for the first 34 ticks of a path before running aligned the initial steps, but the routes diverged again and the extra damage remained. That experiment is excluded from the port.

Around 5.9 s in seed 23, the tour guide took a different path around a photographer. By 7 s, when the replay issued the holster command, the guide's positions differed by 301 units. This changed which people blocked the guards near the stairs. Steering changes that reduced this gap worsened other seeds and were excluded.

### Interest points and Requiem slow motion

Instrumented three-second openings of M02 and M13 recorded the two active points of interest in each mission. M02 originally ran 16 proximity checks at 30 fps and 138 at 240 fps with Steam data. At 30, 44, 60, 120, 144 and 240 fps, both missions now run 16 checks in the same alternating order on both data sets. The checks landed on the same game ticks at 30, 60, 120 and 240 fps. At 44 and 144 fps the largest differences were 22 and 5 ticks in M02 and 5 and 1 ticks in M13.

The `--requiem` check leaves 47 on the table at one health and samples the clock once a second for seven seconds. Before correcting the slow-motion transition, M13 reached tick 677 at three seconds at 30 fps and tick 651 at 240 fps. The first interval now starts at normal speed even when it spans several render frames. All seven samples matched at all six rates on both data sets. The check allows two ticks of rounding error against the 30 fps run. It covers the opening heartbeat cycle with default settings. It does not exercise revival input or the optional Reprisal heartbeat.

In 12-second idle replays with seed 47 at 30 and 120 fps, M02 and M13 retained the same sampled AI states on both data sets. In M13 the priest had the largest position difference at 0.78 units. In M02 the largest gap was `TargetBunny` at 22.03 units with Steam data and 86.91 with Xbox 360 data. Animation differences remained on five Steam and four Xbox 360 actors in M02 and one Xbox 360 actor in M13.

### Elevator and hatch timing

Instrumented desktop runs with Steam and Xbox 360 data compared 30 and 120 fps. The full NPC elevator countdown in M06, M10 and M11 took 2.000 s at both rates. Previously it took 1.733 s at 30 fps and 1.392 s at 120 fps.

For floor-to-floor travel, the test requested a valid floor through the elevator controller and timed the car from the start of motion to arrival. M10's 3,500-unit climb took 17.9668 s at both rates. M11's 800-unit descent took 8.9326 s at 30 fps and 8.9336 s at 120 fps, one game clock tick apart.

Separate M11 tests triggered the hatch action at tick 1536. The stationary car resumed at tick 5051 at both rates. The moving car resumed at tick 1604 at both rates. Interrupting the climb on the next update released the original car once, including when the player's elevator reference had cleared.

These are deterministic desktop port replays. They do not measure display performance or establish retail parity.

### Scripted falls and timer expiry

Run these deterministic desktop checks with both the Steam directory and Xbox 360 ISO as `$DATA`.

```sh
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --fall --fps 44 --fps 60 --fps 120 --fps 144 --fps 240
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --fall --seed 8 --seed 23 --seed 153
```

In M02 the lounge NPC requests a ten-second sleep at tick 102. In an Xbox 360 replay with seed 8, the timer expired at tick 10342 at both 30 and 120 fps, but the actor waited behind polling scripts until ticks 10444 and 10376. Handling expired timers in order within their priority removed that delay. An independent physics error gave the first step time from before activation. Even with equal particle positions the first actor position could differ vertically by 9.77 units because the full-body action grounded the actor on a skipped step.

The first unconscious pose now appeared at 10.100 s in all 24 runs. All nine sampled positions through the next two seconds matched the corresponding 30 fps replay in all 16 comparisons. The earlier seed 47 comparison at half-second intervals had a maximum gap of 22.03 units with Steam data and 86.91 with Xbox 360 data.

M05, seed 47, at 30 and 120 fps on both data sets produced an alert at 2.067 s and a panic-room entry at 22.667 s. The front guard's maximum separation was 6.2 units. Separate trials at two seconds called `obm.ai.knock_out` and `obm.physics.ragdoll` on the witness. At twelve matched gameplay intervals over the next three seconds the maximum separations were 0.11 and 0.09 units respectively.

A separate 16-second gunfire replay with Steam data and seed 47 still diverges. At 30 and 120 fps, M03 player health first differed in the sample at 9 s and ended at 66.49 and 62.50. The 12-second health traces already differed before the timer queue change. In M06 the delivery guard remained 51.9 units apart at 16 s. In M10 the fire alarm staff member caught up by 16 s, although the gap at 12 s grew from 76 to 99 units with the queue change. In M11 the tank guard was idle at 30 fps and moving at 120 fps at 12 s, a new difference with the queue change. Both were moving by the next sample, with a 12.8-unit gap at 16 s.

### Opening patrols and timer removal

Run the seed 47 M01 arrivals, M02 elevator ride and pier patrol, M04 formation, M08 stairs, M12 tourist queue and M03, M06, M10 and M11 gunfire checks on Steam and Xbox 360 data. In M03 the test records when each of the entrance sentry’s two running starts begins and ends. It allows up to two 30 Hz frames per transition. The CSV reports every actor over 12 seconds, or 22 seconds for the M02 patrol check. The check requires matching behaviour and a maximum position difference of five world units (about one walking step) for M04 targets 2 and 3 and the second bodyguard of target 3, the M10 fire alarm staff member, suitcase mover and civilian running up the stairs, the M11 tank and elevator guards, three M11 dance floor guests and the M06 delivery guard.

```sh
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-patrols --fps 120
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-patrols --fps 44
```

In M11, removing the last expired timer already advanced the queue. A second advance skipped the next polling script. In M06 an inactive guard became visible after grounding and lost his starting speed on an extra update. In M10 a second avoidance decision during the first interval could send staff around a newly active neighbour. At 44 fps, spending the whole render step on one side of an interval boundary also changed the route. The path clock now carries the excess time forward.

At 30 versus 120 fps with Steam data, the peak position gap through 12 seconds fell from 21.75 units to below 0.001 for the M11 guard and from 99.45 to below 0.001 for the M10 staff member. The M06 guard improved from 52.50 to 14.22 units, with the remaining gap growing after ten seconds. The same three actors showed the same final peak gaps with Xbox 360 data. On Steam data at 44 and 144 fps the M10 and M11 patrols stayed within 0.001 units of the 30 fps samples.

The gunfire portion also reports differences outside the checked patrols. Comparing Steam runs immediately before and after carrying over excess time, the count of actors over 100 units apart at 44 fps fell from 15 to 4 in M06 and from 7 to 1 in M11. At 144 fps it fell from 14 to 3 and from 7 to 2 respectively. One M11 guest's peak gap increased from 184 to 294 units at 144 fps.

M03 remains sensitive to movement and firing times. In a Steam trace with seed 47 the entrance guard requested the door at ticks 8772 and 8695 at 30 and 120 fps respectively. The first clear shot was at ticks 9181 and 9088. Of the first eight hits, one more struck the torso at 120 fps. The torso multiplier is four and the shoulder multiplier is two. Player health at 12 seconds was 122.33 and 118.33. Changing the door threshold alone did not align the shots. The four Steam seeds (47, 8, 23 and 153) retained their previous health differences. The number of actors with different behaviour increased from four to seven for seed 8 and decreased from five to four for seed 23. The three additional seed 8 differences each lasted one half-second sample and involved idle versus moving.

### Formation activation in M04

The formation controller first sent `StartToMove` to target 2 at tick 68 at 30 fps and tick 17 at 120 fps. The script issued its movement order at ticks 102 and 42, respectively. A guard took a different detour and finished early. The largest sampled position difference was 28.2 units. Running the controller with the script pass and using its boundary timestamp for follower updates brought the peak down to 0.01 units (rounded) over 12 seconds. All 47 actors matched in sampled behaviour and animation with seeds 47 and 23 on both Steam and Xbox 360 data. The strict comparison still detects floating-point position differences.

```sh
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --mission M04 --check-patrols
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --mission M04 --seed 23
```

### Fast starts and damage timing in M03

Use the MP7 replay to check the timing of return fire. The test samples player health on every render from the first shot at four seconds through twelve seconds. It requires the same number of health drops, no more than two 30 Hz frames of difference for each drop and agreement within 0.01 on each loss and final health. It does not check the body part hit. Health drops within a single render count as one event.

```sh
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --mission M03 --check-patrols
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-damage
```

With Steam data and seed 47 the first guard could start his run animation at tick 3942 at 120 fps, before steering finished at 3959. Both rates now start at 3959. After this first change, final health agreed within 0.01, but the fifth and seventh hits had their damage amounts reversed. The sampled 30 fps traces for Steam seeds 8, 23 and 153 were unchanged, including positions, behaviour, animations and health.

The second run interrupts a stopping animation. The first update requested a quick start, then lost that request while waiting for steering. At 30 fps the guard finished the start at frame 240. At 120 fps he finished at frame 988, seven 30 Hz frames late. Retaining the request moved the finish to frame 959 at 120 fps, within 8.4 ms of the reference. His nine-second position gap fell from 21.5 to 4.9 world units. On Xbox 360 data both starts and finishes matched exactly at 120 fps. At 44 fps the second start was still late on Xbox 360 data (frame 440 versus frame 257 at 30 fps).

The per-hit check still failed after fixing the second start. At 12 seconds the Steam replay had 122.329 health at 30 fps and 126.335 at 120 fps. All eleven damage events were within two frames, but three amounts differed.

The 12-second Steam health gap fell from 12 to 4 for seed 8 and from 53.1 to 48 for seed 23. It grew from 16 to 20.1 for seed 153. More tourists separated by over 100 units in seeds 47, 8 and 153. On Xbox 360 data with seed 47 the first sentry's peak position gap fell from 502.63 to 13.34 units. The first four damage events changed from 1.308 s late to 0.025 s early. At 120 fps he was still moving when he fired his fourth shot and fired a fifth shot in the burst. At 30 fps the fourth shot ended the burst. Final health was 158.005 at 30 fps and 154.008 at 120 fps.

A separate Steam trace with seed 153 showed 372 pairs of hold and recoil animation rolls at 120 fps versus 93 at 30 fps. Reusing the rolls within a gameplay interval restored the tour guide's `Stand_Relaxed_Alt01` and `UB_Headset` pose at 7.5 seconds. The sentry can still sidestep in the opposite direction.

### Room triggers during M11 startup

In the Xbox 360 replay the entrance trigger sent its first message at tick 17, after the guests had initialized at tick 8. At 30 fps both happened at tick 34, with the trigger first. One guest picked a random mood and started walking twice at 120 fps. The extra script work delayed the bar and elevator guard's move order by one script pass, making him miss his first off-screen arrival check.

Checking the timer against the scheduler's deadline restored the order. The guard changed from moving to idle at frame 10 at 30 fps and frame 40 at 120 fps, previously frame 100. The patrol test now compares his position and behaviour every half second for twelve seconds alongside the guard behind the tank.

### Walking in a queue in M12

Two East Wing tourists wait behind a third on the way to the same waypoint. The group is off screen at first. Once visible, the second tourist could choose a detour, cancel it and pick a different one within 17 ms. A brief wait later on the route could trigger a stopping animation before the other walkers had finished their steps.

With seed 47, compare the first twelve seconds of the idle route at 30 and 120 fps. The test allows eight world units, roughly two steps at the tourists' walking speed of 118.52 units/s.

```sh
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-patrols --mission M12 --fps 120
```

On Steam data, the peak sampled separation fell from 95.21 to 6.31 units for `CivilianTouristFemale_02` and from 31.14 to 7.76 for `CivilianTouristFemale_03`. Every 30 fps sample was unchanged. The Xbox 360 tourists had the same final peak gaps. On Xbox 360 data the West Wing guard `BodyguardSecretService_06` previously diverged by 23.81 units at 7.5 seconds. Advancing the first detour to its steering deadline reduced the peak to 0.002 units or less on both data sets. The check allows five units for the guard.

This check is sensitive to uneven intervals. At 44 fps, carrying the time past the steering deadline into the next animation and movement step reduced the first tourist's gap from 73.11 to 19.20 units on Steam data. At 60 fps the gap fell from 79.84 to 8.28. Both still exceed the limit.

### Walking stops and first arrivals in M01

The arriving tourists share part of their route. The male tourist began his stopping clip with 62.98 units left at both rates. At 120 fps, the decision replaced the last three parts of a walking step with slower animation motion. He reached the endpoint late, changing which side the other tourist took to pass him. Recording the distance at the start of the step and making the decision after movement reduced her maximum separation from 54.42 to 5.09 units on Steam and from 16.59 to 6.20 on Xbox 360 data, before the ground-probe change.

An off-screen hangar worker had only 4.47 units to walk on Xbox 360 data. His first update moved him for 8 ticks at 120 fps. After the remaining 26 ticks he was within the 0.5-unit arrival radius, but his next full animation update was still pending. Checking arrival at the end of that initial step removed the half-second delay. His peak gap fell from 49.59 units to less than 0.001. The patrol test checks this worker and both tourists for twelve seconds.

Before the ground-probe change, in the same Xbox 360 replay, two cellar tourists finished waiting for animation on the same script pass. Their scripts resumed in opposite orders, even though the recorded random rolls matched. One tourist received a different destination, producing a 160-unit gap. Forcing all yielding scripts to sleep until the next pass changed other routes at 30 fps and was discarded.


### Stair speed and door timing

In M10 the first fleeing civilian in `NewlyArrivedOldLadies` slowed from 296 to 89 units/s on the stairs. Testing for ground contact every time a partial step crossed the 14-unit travel threshold put her on the stairs early and kept her there longer. Keeping the ordinary distance check at the movement deadline brought the peak gap across all 129 actors down from 28.83 to 1.48 units on Steam and from 28.63 to 1.40 on Xbox 360 data.

A visible actor could also open a door and switch path segments between the script's line-of-sight checks. Matching the handoff to the script pass keeps the approach moving until the check. Forced handoffs, actors waiting on the door and off-screen updates retain their original handling.

The seed 47 M06 delivery guard now stays within 1.08 units on both data sets over twelve seconds. The check covers the full window. The M01 cellar tourist also picked the same route at both rates in the latest Xbox 360 replay. The order of simultaneous script polls remains sensitive to other actors' work.

Before the camera change below, all recorded 30 fps samples in the seed 47 Steam sweep (eleven idle and four gunfire replays) matched the runs before the changes to queues, stopping, arrival, ground contact and doors. These are twelve-second tests with half-second sampling. The M03 per-hit test still fails. On Steam the seventh and eighth damage events at 120 fps cost 8 and 2 health versus 4 and 8 at 30 fps, leaving 124.331 versus 122.329. On Xbox 360 data the fifth hit came early and the seventh did twice the damage, leaving 154.005 versus 158.005. Results depend on the seed. In Steam trials with seeds 8, 23 and 153, the absolute health differences were about 12, 56 and 12 respectively. The first two were larger than before the stair and door changes.

### Stair movement at the edge of the camera in M08

The sailor on the second deck moved in and out of view three times while walking downstairs. Leaving the camera view switched from 72 to 127 units/s mid-stride. Entering the view restarted the distance between ground probes even while he was on the same stair surface. That shifted the point where he picked up speed at the landing by six 30 Hz frames.

Finishing the current stride at stair speed and reusing a nearby ground contact on re-entry reduced the peak position gap from 13.55 to 1.61 units on Steam data. The Xbox 360 replay also peaked at 1.61. Of the 15 Steam replays, only M08 changed at 30 fps, with a maximum shift of 2.20 units and no sampled change to behaviour or clips.

### Boarding the M02 elevator

The pier guest could ask for the elevator between script passes, then pass through the stopped and arrived states in two renders. At 120 fps this started boarding about 150 ms early. The visible approach now runs up to the script decision. The car still moves and the doors animate on elapsed time.

After leaving the camera view the same guest kept walking but sometimes got another half-second of already consumed movement on a single update. This happened at both rates. Custom locomotion now uses the same elapsed step for off-screen animation and movement. The patrol test runs M02 for 22 seconds and checks horizontal distance between rates, distance walked during each half-second of boarding at each rate, and vertical distance during departure. The car moves at 300 units/s, so two 30 Hz frames allow 20 vertical units. The measured peak separation was 10.31 units with both sets of data.

The longer Steam replay exposed a different issue. The pier guard chose a different detour past two guests, reaching 74.58 units of separation at 14 seconds.

### M11 guests on the dance floor

The Xbox 360 opening exposed a second problem with the first off-screen step. A guest already had a path at startup. At 120 fps, steering advanced his navigation point through tick 34 at tick 8. When locomotion took control it set the same destination again, clearing the record of those 26 ticks. The actor walked for the right amount of time, but the point used to predict collisions advanced for an extra 26 ticks. A guest crossing his path picked a different detour at tick 136.

Preserving that time through the initial path assignment reduced the maximum separation in the 12-second Xbox 360 gunfire replay from 101.21 to 2.03 units. The regression checks both crossing walkers and the guest with the largest previous separation. The engine test also covers two consecutive target assignments before the first movement deadline.

### Passing stationary guests in M02

The guard repeatedly chose between opposite detours around two stationary guests. Reconsidering the detour on each partial stride changed which direction he took when skipping an intermediate waypoint. The navigation point now considers the two guests together over the steering interval. Walking and collision response still use the elapsed movement step.

The largest horizontal separation during 22 seconds fell to 4.37 units on Steam data and stayed below 0.43 on Xbox 360 data. The guard steps down from −3940 to −4000 near the edge of the camera view. The patrol test times this transition on every render between 12 and 15 seconds. On Steam it happened at frame 391 at 30 fps and 1560 at 120 fps. On Xbox 360 it happened at 433 and 1728. Both differ by one 30 Hz frame. The raw three-dimensional peak in the Steam CSV still includes the 60-unit height difference at 13 seconds.

### M03 gunfire and arrival at the doorway

The seed 47 sentry enters and leaves both running starts within one 120 Hz frame on Steam data and on the same elapsed ticks on Xbox 360 data. His later firing decisions still differ. The measurements below use the 1024 Hz game clock and the same five player shots.

On Xbox 360 data, at tick 10308 the sentry had 0.34 units left at 30 fps and 1.17 at 120 fps. Only the first value satisfied the 0.5-unit arrival test. At the next script pass the first sentry switched to stationary fire. The other fired once more while moving, with a different accuracy setting, then began stationary fire. This explains the fifth hit at frame 1221 instead of around 1284 at 120 fps.

On Steam data the door started moving at tick 8806 at 30 fps and 8755 at 120 fps. The first clear line to the player was at 9181 versus 9122. Delaying the first partial movement until after the door request's script interval removed one 30 Hz frame of lead, but did not make individual hits agree.

The outgoing stride speed now applies to the last interval of a running start with a moving exit. The Xbox 360 sentry reached 0.49 units at tick 10308. On Steam data, planning the final approach to the steering deadline changed which turn animation played after the sentry rounded a corner. The last two shots were 60 ticks early, down from 94. A closed door requested by an NPC also waits for the end of the script interval before it moves.

The M03 patrol check compares all `actor_fired` timestamps by shooter, including misses. The seed 47 replays measured the following over 12 seconds.

| Data | Shots at both rates | Largest difference at 120 fps | Health at 30 fps | Health at 120 fps |
| --- | ---: | ---: | ---: | ---: |
| Steam | 14 | 60 ticks (58.6 ms) | 122.329 | 124.331 |
| Xbox 360 | 7 | 26 ticks (25.4 ms) | 158.005 | 154.005 |

The strict `--check-damage` test still fails. On Xbox 360 the fourth hit dealt 4 at 30 fps and 8 at 120 fps. The bullet hit the surface of the torso box. When damage looked up the body part again from the point, rounding put the point just outside the box at 30 fps and the nearest bone belonged to an arm. Using the original trace's bone changed 30 fps damage in both data sets. The build retains the original point lookup.

The guard timing result is specific to seed 47 at 120 fps. At 44 fps the Steam guards fired 24 shots and the Xbox 360 guard started his second run late. On Steam seed 153 at 30 fps the guard's line of sight at tick 7543 hit the tour guide. At 120 fps it reached the doorway behind him at tick 7517. The guard then stepped in the opposite direction. Delaying all running stop clips reduced the tour guide's position difference from five units to half a unit but still missed the guide and lost all seven Xbox 360 shots in seed 47. That experiment was discarded.

Comparing the builds immediately before and after the doorway and running changes at 30 fps, all 25 half-second snapshots matched for all 79 actors and the player on Steam seeds 8, 23, 47 and 153 and Xbox 360 seed 47.

### Disguise inspection after resuming M03

Run the Professional route with either data set.

```sh
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-disguise
```

The test pauses, resumes, changes into a bodyguard disguise and runs toward the lobby. It records each observer, mission timestamp and positive loss of disguise quality through the suspicion hook. It compares all timestamps within two 30 Hz frames and total loss within 3% to allow small differences in viewing distance. The clock test separately verifies the exact countdown and multiplier over a minute.

The inspection timer used to count down every render, then charge only the delta of the render that expired it. On the original 120 fps replay the tour guide accumulated 0.0022265 loss across 22 checks. The 30 fps replay accumulated 0.0063644 across 17. Recovery used the same multiplier.

Two other differences affected the test. The Lua walker could briefly select an intermediate corner skipped at 30 fps. This moved the stopping point along the wall by 7.75 units. Choosing the next leg on the steering pass reduced the gap to 0.19. Also, a camera update after resume restarted the tour guide's ground probe at tick 2568 instead of 2594. He switched to the stair surface at 4198 instead of 4232. That changed when he left the visibility cell and gave him one more inspection. A partial stride now reuses the nearby ground contact.

Both Steam and Xbox 360 data produced 17 checks at each rate. The first and last occurred at ticks 8465 and 10513 at 30 fps and 8439 and 10487 at 120 fps. Total loss at 120 fps was 0.0063142, about 0.8% below the reference. This check covers the guard's inspection. Other tourists still take different paths and the separate gunfire damage test still fails.

An experiment with a separate random stream for standing poses changed the Xbox 360 guard's second running start at 30 fps from frame 257 to 300. That change was discarded. Head angles can affect which actors use the five line checks available in a visibility pass.

### M05 handling and M03 combat after the recoil change

Reproduce the handling comparison with either set of assets.

```sh
python3 tools/port/tests/mission_timing_test.py "$GAME" "$DATA" --handling --fps 60 --fps 120 --fps 144
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-disguise
python3 tools/port/tests/mission_openings.py "$GAME" "$DATA" --check-damage --seed 47
```

With seed 47 on both Steam and Xbox 360 data, the 30 fps syringe reached a peak horizontal distance of 315.45 units in the first second after the key was released. At 120 fps it reached 470.12 units before the fix and 317.44 afterwards. The item left the hand 25 ms earlier than at 30 fps. This test measures release and range. The individual bounces still vary. After one MP7 shot the final camera directions differed by less than 0.01 degrees between 30 and 120 fps on each data set.

Freezing the clock during pause had left the previous script or vision event visible to the engine on subsequent paused frames. Hiding those events during pause restored the 17 inspections at both rates without advancing the clock.

The strict M03 damage comparison still fails. On Steam, hit eight dealt 8 at 30 fps and 4 at 120 fps. Final health was 122.329 and 126.331. On Xbox 360, hits six and seven exchanged damage values and health ended at 158.005 at both rates. The original point-to-bone calculation remains in use.

Steam seed 23 also diverges before the guard fires. The guide and photographer take different paths near the foot of the stairs. At tick 7142 the 120 fps sentry's line of sight hit the guide. At the corresponding tick 7168 at 30 fps it reached the doorway. The first shot was at tick 10043 versus 10376. Applying the end-of-stride acceleration to every partial step disrupted the Xbox 360 sentry's run, so that experiment was discarded.

Additional Steam runs with `--check-damage --seed <seed>` counted frames in which health fell. Simultaneous hits count as a single loss in this test.

| Seed | Losses at 30 fps | Losses at 120 fps | Health at 30 fps | Health at 120 fps |
| --- | ---: | ---: | ---: | ---: |
| 8 | 3 | 1 | 174.013 | 186.013 |
| 23 | 6 | 12 | 150.000 | 114.003 |
| 153 | 14 | 11 | 98.005 | 122.000 |
