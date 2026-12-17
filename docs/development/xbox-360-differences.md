# Xbox 360 Differences

The desktop, iOS, Android and Web ports can use the [English retail Xbox 360 ISO](../guide/launcher.md#game-files-and-storage)
as their only game data. The comparison below uses the demo for the detailed M00
measurements. The retail image supplied the full set of scenes for the disc reader tests.

For [issue #29](https://github.com/RobiasTheTieper/open-blood-money/issues/29), the
port can now use [HD fonts](../guide/enhancements.md#hd-fonts) at every aspect ratio.
The English retail ISO supplies the widescreen loading sequences. With PC data,
the optional demo supplies the fonts. Loading screens still use the PC art in that mode.

## What matches in Death of a Showman

The comparison uses English Steam data and the [free 2006 Xbox Live demo](https://news.xbox.com/en-us/2006/05/24/hitman-blood-money-demo/)
preserved by [Digiex](https://digiex.net/threads/hitman-blood-money-xbox-360-demo-download.1916/).
The demo is a [LIVE package](https://github.com/xenia-project/xenia/blob/master/src/xenia/vfs/devices/stfs_container_device.cc)
with title ID `534387DC` and SHA-256
`bc82196031df711b9a63e5c5f06db1677531857d2fad494f88fa4d933913f60a`
for the unzipped package. It contains M00, the front end and support scenes.
The [retail title](https://github.com/HHCHunter/Hitman-BloodMoney/blob/master/docs/releases.md)
has ID `534307DB`. The table compares only the two `M00_Main.ZIP` archives.

| What was compared | Steam | 360 demo | Matching |
| --- | ---: | ---: | ---: |
| Standard objects, rooms, actors and player by class, name, position and rotation | 4,458 | 4,524 | 4,458 |
| Model groups by triangle positions | 1,722 | 1,722 | 1,719 |
| Named textures outside `Fonts/` and `UserInterface/` by name, format and dimensions | 987 | 987 | 987 |
| Same textures by full-size image bytes | 987 | 987 | 958 |
| Same textures including every mip level | 987 | 987 | 953 |
| Animation names | 891 | 891 | 891 |

- **Level layout.** The 66 extra standard objects in the demo have pathfinding names.
  The two archives also have different UI objects. Only 74 of the 4,458 matching
  placements retain the same numeric object ID. The comparison uses the packed
  [GMS transforms](../internals/formats/gms.md). Runtime properties, navigation and
  collision still need separate checks.
- **Models.** For each type 7 [PRM header](../internals/formats/prm.md#object-header-type-7-0x40-bytes)
  containing type 8 meshes, compare the first frame's triangles in object space.
  Sort the three positions in each triangle and the triangles within each group.
  This ignores vertex order, winding, mesh splits, UVs, shading and bone weights.
  The three exceptions are two sun-shadow chunks and `OverLayBlack`. Water patches
  are outside this count.
- **Textures.** The comparison preserves duplicate names, excludes unnamed tiles and
  compares SHA-256 hashes after normalising byte order. Swap 16-bit words in DXT1,
  DXT3 and U8V8, 32-bit words in RGBA, and leave I8 as stored. Of the 29 differing
  base images, 23 are U8V8. A byte difference alone says little about visible quality.
  Both builds have 99 named character textures, with 96 matching base images.
- **Animation and game rules.** The animation, bone and pose name lists agree in
  order. The animation payloads differ. `difficultysettings.xml`, `money.xml` and
  `notoriety.xml` are byte-identical. This leaves mission script behaviour untested.

Run [the read-only comparison](../../tools/port/compare_xbox360.py) with a Steam ZIP
or a single PC mission ZIP first and the matching 360 mission ZIP second. It prints
counts in JSON. The 360 input is the inner scene archive from a local game directory.
The tool does not open a disc image or LIVE package.

```sh
python3 tools/port/compare_xbox360.py "Hitman Blood Money.zip" "/path/to/360/Scenes/M00/M00_Main.ZIP"
```

## What the PC version adds

- **Desktop controls and menus.** All 45 localisation paths present only on PC in M00
  are interface entries for graphics settings, key bindings and mouse buttons. The PC
  scene also contains the software cursor, its camera, keycap text, extra buttons and
  sliders. The port already uses the system cursor and has a fallback for
  [keyboard prompts without PC keycaps](port/enhancements.md#pc-hud-and-menu-layout).
  Retain keyboard and mouse controls when using 360 data and supply the missing menu
  text through the port.
- **More font characters.** The three PC HUD fonts have 209, 257 and 257 glyphs. The
  English 360 demo has 162 each, including controller symbols. Missing characters
  include the PC bullet and some accented letters. Switching fonts globally would
  lose characters even in a PC installation.
- **PC rendering files.** The PC game packages 32 shader source files with each scene.
  The 360 demo puts shader sources and cache files in `preloaded.zip`. The port has
  [its own renderer](port/pc-rendering.md). It needs material and texture bindings
  from the scene. The PC graphics options can stay available with either data source.

## Using a retail Xbox 360 disc instead of Steam

The [disc reader](../../port/engine/system/_sdl/xboxdisc.cpp) opens the ISO
read-only, checks the XDVDFS partition and game signatures, and indexes file offsets
in memory. The port runs its own [mission scripts](port/native-scripts.md).

- The World retail image contains 70 scene archives and `preloaded.zip`. The
  [ZIP reader](../../port/engine/system/_sdl/pczip.cpp) reads each archive within
  its bounds on disc. The [scene decoder](../../port/engine/system/_sdl/xboxscene.cpp)
  handles members on demand in memory and keeps geometry, property, material
  and texture references together. Packed animation streams, text and some offsets
  retain their original byte order. The [mesh converter](../../port/engine/system/_sdl/pcdata/pcprims.cpp)
  accepts up to 64 bone slots per batch.
- [Quick Play](../../port/hitman3/hitman3/_sdl/launcherartsdl.cpp) builds each
  1280×720 mission image from a five-by-three grid of 256×256 tiles per layer.
  The last row contains 208 visible lines. The PC images use four tiles per layer.
- The [disc reader](../../port/engine/system/_sdl/disc.cpp) reads the ten audio
  segments as a single stream. The [audio decoder](../../port/engine/audio/soundengine/_sdl/pcstreamsdl.cpp)
  separates lip-sync blocks and interleaved tracks, then decodes big-endian
  16-bit PCM at each track's original sample rate. SDL mixes the three 5.1
  cutscene tracks down to stereo. The [movie player](../../port/engine/rendervideo/_sdl/videosdl.cpp)
  reads WMV video and audio through separate, seekable streams over the same ISO.
- Profiles and saves are kept separate from PC saves. The port uses its own
  controls and renderer. Xbox Live services and console achievements are unavailable.

On Linux, reads from all 71 archives matched the reference sizes and checksums for
1,602 files. Selecting the World ISO in the desktop file picker, creating a profile
and starting a new game reached the M00 tutorial. Both opening mission movies
started from the ISO. Audio decoding ran with SDL's dummy output.

All 13 main mission scenes and the hideout ran for 12 frames each with both the ISO
and the PC ZIP. In M01, quickloads restored the player's position, health and map
markers across process restarts with each source. The pause menu's Save Game and
Load Game also worked with the ISO. These tests cover the opening of the campaign
and individual scenes. Later mission transitions and other disc releases still
need playtesting.

## What survives in the PC files

IO Interactive used **Xenon** for the Xbox 360. The PC files distinguish it from the
original Xbox (`XBOX`). The following counts are from a read-only scan of the English Steam files.

- **54 localisation files** in 68 scene archives. There are 80 distinct resource paths
  containing `Xenon`. Of these, 39 are in `M00/Tutorials` and 41 cover the interface,
  including career management, storage devices and sign-in.
- **39 tutorial variants** ending in `_XENON`. Each has `_PC`, `_PS2` and `_XBOX`
  counterparts. Eight differ from the original Xbox text. In 21 of the 39, a total of 29
  face-button tokens appear. Other instructions name sticks, triggers or bumpers in prose.
- **127 menu platform tags** with `XENON="True"` across nine distinct menu XML files,
  after removing comments and repeated scene copies. Of these, 125 also enable the original
  Xbox. The two Xenon-only blocks concern a statistics entry in `frontend.xml` and
  navigation in `postmiss.xml`.
- **27,669 texture records** across 68 `.TEX` files, counting shared resources each time
  they appear. No texture name contained `xenon`, `xbox` or `_360` ignoring case.
  The demo has `Symbols_xenon.tga`, `ui_compass_360` and other platform artwork.

To repeat the scan, walk the scene ZIPs, parse their `.LOC` members with
[the localisation reader](../../tools/port/scene/loc.py) and count unique full paths.
For menus, group by member path and comment-stripped contents. For textures, follow each
nonzero entry in the [texture index](../internals/formats/tex.md). The language and release
matter. Check a resource exists before selecting it on another installation.

## HUD and tutorial layout

The [pier screenshot](https://github.com/user-attachments/assets/5347e491-eac2-46ec-ab17-787331120e16)
and [tutorial screenshot](https://github.com/user-attachments/assets/e642cd2e-f232-4ebc-b723-55f6b198a2b0)
in #29 show Death of a Showman (M00). [Gamersyde's June 2006 recording](https://www.gamersyde.com/news_the_first_10_minutes_hitman_blood_money-3089_en.html)
provides an independent [720p frame from A Vintage Year](https://images.gamersyde.com/image_stream-3527-690_0002.jpg)
(M01). These are approximate pixel measurements from the top left. The issue images have
one extra column and are treated as 1920 × 1080. Capture dimensions tell us the output
size only.

| Element | M00 at 1080p | M01 at 720p | Proposed 640 × 360 layout |
| --- | --- | --- | --- |
| Y, B, A centres | (216, 123), (297, 204), (216, 285) | (141, 82), (195, 136), (141, 190) | (72, 41), (99, 68), (72, 95) |
| Button diameter | 48 | 32 | 16 |
| Meter frame origin and height | (192, 777), 192 | (125, 518), 128 | (64, 259), 64 |
| Filled health bar | 18 × 114 | — | 6 × 38 |
| Tutorial origin and size | (270, 180), 1380 × 720 | — | (90, 60), 460 × 240 |
| Compass | Absent | Upper right | Use the mission's console visibility rule |

A 640 × 360 coordinate system fits both captures within a few pixels. The console's
internal resolution remains unknown. Fit the layout uniformly inside
the viewport, respect the user's HUD scale and keep the prompt group together on ultrawide
displays. Leave the 3D camera alone.

The [HUD layout override](../../port/hitman3/gui/_sdl/hudlayoutoverridesdl.cpp) already
has 6 × 38 console bars, 8 × 38 PC bars and a console-only M00 compass rule. Add the new
positions there and in the [action menu](../../port/hitman3/gui/_sdl/ingamemenusoverridesdl.cpp).
Keep the existing meter values, popups and visibility rules. Check the separate
[PC compass tutorial](../../port/hitman3/gui/_sdl/pctuningguioverridesdl.cpp) before changing
the page sequence. One screenshot cannot establish the order of every tutorial.

The tutorial has a dark translucent panel over a blurred scene, a white heading, square
bullets, rules near the top and bottom, a Back prompt on the left and page controls on the
right. The PC archive's `menu/briefing.xml` specifies **520 × 220** for the shared
Xbox/Xenon training window, **640 × 240** for PC and **460 × 240** for PS2. Only the last
ratio matches the screenshot directly. Start with the measured panel and check text
wrapping in [the briefing menu](../../src/hitman3/gui/menu/elements/briefingmenu.cpp).
The [XML reader](../../port/engine/zwindows/xmlinterface/readers/_sdl/guixmlreaderoverridesdl.cpp)
already combines selected PC and PS2 blocks. Enabling every Xenon block could bring in
console storage screens and would still leave the panel dimensions unresolved.

## Icons, input and tutorial text

The [360 manual, printed pages 2–3](https://www.gamesdatabase.org/Media/SYSTEM/Microsoft_Xbox_360/Manual/formated/Hitman-_Blood_Money_-_2010_-_Eidos.pdf#page=3)
and [RARusk's Xbox controls table](https://gamefaqs.gamespot.com/pc/919985-hitman-blood-money/faqs/62584)
place the map on LB and crouch on LT. Classic on a default Xbox pad has these reversed.
The right bumper and trigger also trade places. A confirms or interacts, B picks up,
X handles inventory and Y drops an item. The manual lists Y for Cancel. In the demo
`hmbgpad.cfg` binds `ZW_CANCEL` to B and `DropItem` to Y. This agrees with the Back
prompt in #29. Treat menu and gameplay actions separately.

1. **Keep the layout and bindings independent.** Offer an opt-in preset based on
   [Classic bindings](../../port/engine/system/_sdl/pcdata/pcpadbindings.cpp) with
   `left1 → LT`, `left2 → LB`, `right1 → RT` and `right2 → RB`. Follow the
   [slot mapping](../../port/engine/system/_sdl/sysinputsdl.cpp) used by input and prompts.
   Selecting a visual style should leave custom bindings and Modern controls intact.
2. **Generate the four icons.** The port already draws PlayStation symbols into a
   [512 × 64 texture](../../port/engine/system/_sdl/pcdata/pcpadglyphs.cpp). Five of
   eight cells are occupied. A second row at 512 × 128 would fit the four coloured
   lettered circles. Update both rows' UVs, keep the four mip levels, respect the signed
   UV limit of 127 and leave the square bullet at U+E008 alone. Use the existing
   [untinted icon glyph path](../../port/engine/zwindows/_sdl/zttfontoverridesdl.cpp).
3. **Handle both prompt paths.** With `controls.button_icons=xbox`, the
   [input code](../../port/engine/system/_sdl/inputpromptsdl.cpp) can return a text
   label such as `[A]`. [GetIcon](../../port/engine/enginedata/_sdl/gamedataoverridesdl.cpp)
   returns this before glyph lookup. The action menu can also draw it as a keycap.
   Resolve the current physical button first, then use a glyph in both places when
   available. Keep text for other renderers, keyboard prompts and missing glyphs.
4. **Select text per binding and locale.** [Training](../../port/hitman3/levelcontrol/_sdl/levelcontrolm00overridesdl.cpp)
   currently chooses `_PC` or `_PS2` with a common fallback. Update the
   [message history's sound lookup](../../port/hitman3/gui/_sdl/infodisplayoverridesdl.cpp) too. Resolve
   `{a}`, `{b}`, `{x}` and `{y}` and check literal names such as the left bumper in
   `49_CheckMap_XENON`. Use the 360 words only when the bindings agree. Otherwise insert
   the active action labels or use a compatible fallback. The Action Menu page in #29
   is already present as the shared `56_Splash_02`. Changing the suffix alone leaves
   that page visually unchanged.

## Sharper text

Both versions use 128 × 128 RGBA bitmap pages. M00 uses nine on PC and 19 in the
360 demo. Square 721 goes from size 14 to 28 and Square 721 Bold Condensed goes from
16 and 20 to 32 and 40. The `.ttf` in a page name refers to the font used to bake the
bitmap. The page contains no scalable outlines.

The [font reader](../../port/engine/system/_sdl/pcdata/pchdfonts.cpp) reads the demo's
front-end scene into memory. The supported LIVE package has CRC-32 `e9398315`.
Its front-end ZIP starts at STFS data block 169757 and occupies 37,698,129 bytes.
The reader skips hash blocks and checks the scene CRC-32 (`929eb329`) before
opening the inner archive. Its font pages match M00. No game files are written.

The reader takes 155 visible characters from each of the three PRM font records.
It skips the space and six controller icons. The [texture converter](../../port/engine/system/_sdl/pcdata/pctexture.cpp)
adds the 16 RGBA pages in slots 2000 through 2015 if all are free. The renderer
matches Square 721 by face, size and height, then changes only the texture reference
and UVs of matching characters. For example, the size 32 capital A uses a 17 × 24
pixel rectangle and draws in the PC size 16 box of 9 × 12 with an advance of 8.
Characters without a match keep their PC page and rectangle. A texture ID conflict
leaves the scene on PC fonts.

For a PC-only installation, try [Barlow Condensed Bold](../../port/launcher/assets/BarlowCondensed-Bold.ttf) and
[Barlow Medium](../../port/launcher/assets/Barlow-Medium.ttf), both
[bundled with the port](../../port/launcher/assets/Barlow-OFL.txt). Start with a 512 × 512
replacement for each 128 × 128 page. Rasterise into the same logical cells at four times
the density. [SGlyph](../../src/engine/zwindows/zttfont.h) stores UVs in 1/128 units and
[the text renderer](../../src/engine/zwindows/interface.cpp) uses them as normalised
coordinates. This allows higher resolution while retaining advances, kerning and baselines.

Compare line breaks, accents and descenders on the tutorial and subtitles. Keep the
original glyphs where coverage or fitting fails. Leave the separate
[newspaper renderer](../../src/engine/zwindows/zsimplehtml.cpp) alone until it has its own
comparison. Barlow will change letter shapes. A user with licensed outlines could supply
them locally for a closer match.

## Widescreen loading screens

The [M00 loading screen in #29](https://github.com/user-attachments/assets/8ce49bc0-1c61-452b-9f5f-94042f1793ab)
is a useful test case. All 14 PC `Loader_Sequence.ZIP` files, including the hideout, use
a 1024 × 768 script. The script orders and animates separate tiled pictures. M00 starts
with `WhiteBar`, `Red_Bar` and `Background`, then draws `00_Kill`, `02_Rimlight`,
`SwingKingMain` and `JoeText`.

The demo's M00 loader script specifies **1280 × 720** and adds an eighth picture,
`XBoxLoading`. Its 69 paletted tiles are 256 × 256. The PC loader uses 28 tiles of
512 × 512 or 512 × 256. All 15 loader archives on the retail disc, including
AllLevels and the hideout, specify 1280 × 720. The port displays the full sequence
on a 16:9 canvas and adds bars on other aspect ratios. Each tile uses the occupied
part of its texture, including the last 208 rows of an image split into 256-pixel tiles.

**The progress bar moves behind the background.** Every PC background has a narrow
opening at rows 627–630 inclusive, measured at alpha below 128. Cropping or stretching
the background independently can hide the bar. Removing the 4:3 clip alone can expose
parts of moving tiles that start outside the frame.

| M00 feature | PC source rows | Centred at 1080/768 scale | Issue capture |
| --- | --- | --- | --- |
| Name, pixels with alpha ≥ 128 | 520–541 | 731–762 | White text at 731–761 |
| Progress opening | 627–630 | 882–887 | Visible bar at 882–885 |
| Red loading label | No separate picture | — | 938–959 |

The portrait also favours scaling by height. Luminance correlation with the capture was
**0.976** for a centred 1440 × 1080 image and **0.773** for a 1920 × 1080 stretch.
For this check, sample the PC `SwingKingMain` layer every five pixels in the rectangles
from (454, 128) to (569, 342) and (409, 375) to (598, 487), excluding the far edges.
Map the 1,863 pixel centres to the capture about (960, 540) and compare the two sets of
luminances with Pearson's correlation. A slightly narrower portrait fits even better.
The background matched poorly, so the portrait result says little about the side art.

The [SDL loader](../../port/engine/drawing/_sdl/loadersequencesdl.cpp) already decodes
the pictures, advances the clock and animates brightness, opacity and movement. The main
changes would be in picture setup and drawing.

1. Retain the picture's role when `Install` looks up its name. Names vary by mission.
   Keep the script's draw order, including empty pictures.
2. In `Draw`, draw a full-width dark field with a faint grid and a fade into the
   background edges. Keep the centre stack at a uniform scale inside its original
   clip. At 1080p this leaves 240 pixels on each side to fill. Keep the new sides in
   step with the background fade and leave the portrait, name and slot aligned.
3. Draw a red loading label centred near 88% of screen height. Cache the localised
   `AllLevels/Interface/SaveLoad/LoadingGame` text before the scene unloads. Check the
   label against multiple frames before deciding when to fade it. If switching from
   point to linear filtering, pad tile edges to prevent seams.
4. Preserve the existing loader as a fallback. A higher resolution source image could
   be supported as a local override later. The loader calls `UploadLoaderTexture`
   directly, so a [normal texture pack](port/textures.md) alone cannot change this path.

The PC-only version would fill the screen and retain the animation. Portrait detail is
limited by the original PC pixels. An optional pack of independently made or licensed
artwork could follow the [Reprisal minimap artwork](../guide/enhancements.md#optional-reprisal-minimap-artwork)
installation model. The default installation would need no extra download.

## Other differences

### Achievements

The [Xbox 360 achievement list](https://www.trueachievements.com/game/Hitman-Blood-Money/achievements)
has 24 entries worth 1,000 Gamerscore. The [full list including secret goals](https://hitman.fandom.com/wiki/Hitman%3A_Blood_Money_achievements)
breaks down into four groups. The port could track these goals locally with
its own names and artwork. This would give each career a completion record without
requiring Xbox Live.

| Goals | Count | Where to check |
| --- | --- | --- |
| First mission and campaign completion on each difficulty | 5 | Mission completion and the career's difficulty flags |
| One Silent Assassin rating and five on each of Normal, Expert and Professional | 4 | Final rating, mission ID and difficulty |
| Three shop tiers, five completed upgrade sets and one collection | 9 | Committed purchases, tier changes and career inventory |
| Accident, 47 kills in a mission, 100 notoriety, $5 million, special rating and Redemption | 6 | Mission statistics, career balance, notoriety and the ending |

Use the result stored by [`MissionCompleted2`](../../src/hitman3/levelcontrol/levelcontrolbase.cpp#L223)
through `SetLastCompletedLevelStats`. A replay can leave the career's best statistics
unchanged even when the new run meets a goal. Check the [career data](../../src/hitman3/levelcontrol/levellinking.h)
after purchases and handle the ending separately. Keep earned goals alongside the
[profile](../../port/hitman3/gui/_sdl/profilejson.cpp), outside rewindable saves. Verify
repeat missions, difficulty stacking and when the balance and special rating count
before claiming the same behaviour as the 360.

### Sound and movies

[The Japanese 360 release specifications](https://www.4gamer.net/news/history/2007.05/20070501151636detail.html)
list Dolby Digital 5.1. The [SDL mixer](../../port/engine/audio/soundengine/_sdl/soundsdl.cpp)
opens two output channels. A surround option could mix positional sources from the PC
files into multichannel PCM on supported devices. Panning, room reverb, music, menu
audio and the stereo fallback all need testing. Changing the device channel count alone
would leave the stereo mixing assumptions in place. The original console mix is unknown.

Of the 34 PC Bink movies, 31 are 800 × 600. The others are 640 × 480, 768 × 576 and
720 × 480. All four 360 demo movies use WMV3 at 1280 × 720. The two M00 movies
and intro have six-channel WMA Pro audio, and the trailer has stereo WMA v2
([codec tags](https://ffmpeg.org/doxygen/trunk/riff_8c_source.html)). The retail disc has 33 WMV movies.
The [movie lookup](../../port/engine/rendervideo/_sdl/videosdl.cpp) selects WMV files for
the ISO. The [bundled FFmpeg build](../../tools/port/setup_port.py) enables ASF, WMV3,
WMA Pro and WMA v2. The retail intro decoded with six-channel 48 kHz audio.

### Careers, saves and online features

The PC localisation files provide 360 wording for careers, profiles and storage prompts.
The port can reuse career labels where they describe a real action and keep local
save handling. The normal in-mission limits already match the
[360 manual](https://www.gamesdatabase.org/Media/SYSTEM/Microsoft_Xbox_360/Manual/formated/Hitman-_Blood_Money_-_2010_-_Eidos.pdf)
in [the game's save code](../../src/hitman3/levelcontrol/levellinking.cpp#L802).
Rookie is unlimited, Normal allows seven saves, Expert three and Professional none.
The port's [quick saves](../guide/enhancements.md#gameplay) bypass those limits.

The [original Xbox manual](https://www.gamesdatabase.org/Media/SYSTEM/Microsoft_Xbox/manual/Formated/Hitman-_Blood_Money_-_Eidos_Interactive.pdf#page=4)
describes online statistics. The shared `online.xml` and a Xenon menu entry are
insufficient evidence that the same service shipped on 360. Leave sign-in, storage
device selection and network menus out. The [Xbox Marketplace theme and picture packs](https://news.xbox.com/en-us/2006/06/30/hitmanblood-money/)
were dashboard extras.

### Missions, graphics and gameplay

[GameSpot's 2006 comparison](https://www.gamespot.com/reviews/hitman-blood-money-review/1900-6152030/)
reports the same content and structure across all four releases, with comparable
visuals on a fast PC. Its [360 preview](https://www.gamespot.com/articles/e3-06-hitman-blood-money-on-the-xbox-360-preshow-first-look/1100-6148682/)
highlights crowds and picture-in-picture. The port already has [crowd simulation](port/README.md),
[picture-in-picture and rumble](../guide/enhancements.md), a [widescreen camera](../guide/resolution-and-widescreen.md)
and [PC rendering features](port/pc-rendering.md) including normal maps, reflections,
bloom and shadows.

The sources do not establish additional 360 missions, new AI rules, higher crowd
counts, different physics or a separate set of higher detail models. Those questions
require matched comparisons. Good starting points are the pier reflections in M00,
the Mardi Gras crowd in M06 and the lighting in M11. Match the camera, game state,
display aspect and PC settings before attributing a difference to the console.

## Further verification

1. The English M00 Action Menu tutorial retained its four lines at 4:3 and 16:9 with
   HD fonts. Check long translated strings and mod text in other installations.
2. M00 showed the full 360 loading screen at 16:9 and a letterboxed image at 4:3.
   Check the other missions and ultrawide output.
3. Run all 14 PC loaders with `OPENBLOOD_LOADER_LOG=1` and `game.fast_loads=false` to see
   each sequence finish. Include M02's unused picture, M06's three portraits, the empty
   `04AlexTxt` in M13 and the hideout's four layers. Check zero, partial and full
   progress at 4:3, 16:9 and ultrawide. Compare the original and widescreen modes on a
   PC-only installation, then check that fast loads still skip the remaining animation.
4. Check mission transitions, manual saves, reloads and newspaper
   screens during a full playthrough using only the ISO. Open the map after each
   reload and compare the markers with the ones present before saving.
   Keep game data out of reports.
