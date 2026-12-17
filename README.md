# Open Blood Money

<p align="center">
  <img src="docs/images/header.jpg" alt="The Open Blood Money launcher menu beside a pair of Silverballers" width="830">
</p>

<p align="center">
  <a href="https://robiasthetieper.github.io/open-blood-money/"><b>Documentation</b></a>
  &nbsp;&nbsp;·&nbsp;&nbsp;
  <a href="https://github.com/RobiasTheTieper/open-blood-money/releases"><b>Download Releases</b></a>
</p>

**Open Blood Money** is a decompilation of Hitman: Blood Money and a native port of the game for Windows, macOS, Linux, Android and iOS built from it. It aims to:

- **Match the original game exactly**: We are first and foremost an exact decompilation of the game into human readable code. We aim to provide a way to play the game on every possible platform with its exact PC version behaviour.
- **Give you the best of every version all in one**: We aim to support all features from every version of the game: the controller support from consoles, high framerate and resolution, the minimap and instrinct mode from reprisal etc.
- **Enhancments & Modding**: We have a modding API and tools that lets you change anything about the game, create new levels and distribute them easily.

The decomp works by:

- Byte matching decompile the PS2 version of the game and all its scripts into human readable C/C++. (It shipped with debug symbols so is the best version suited to decompilation)
- Create a SDL3 based multi-platform port on top of the decomp with it's own renderer, modding api and audio system.
- Diff the PS2 version with the PC version and impliment all the PC features in our port.

> **No game data files are included.** This repository contains no models, textures, audio, video, level archives or original executables. Use your own PC installation of Hitman: Blood Money or, on desktop, an English Xbox 360 retail disc image.

## Quick Start

- Download the latest release from the releases page.
- For PC data, the launcher detects Steam installations. To use the files on another machine, zip the game folder and choose the ZIP in the launcher.
- For Xbox 360 data on desktop, choose your English retail ISO in **Settings → Files → Game data location**. The port reads game data directly from the ISO. [First launch and storage](docs/guide/launcher.md#game-files-and-storage)

## Legal

Open Blood Money is not affiliated with, endorsed by or sponsored by IO Interactive, Eidos, Square Enix, Feral Interactive or Sony. "Hitman" and "Hitman: Blood Money" are trademarks of their owner.

This repository and its release packages contain no game data. You need your own copy of Hitman: Blood Money to play.

The clean-room reimplementation and port codebase (`src/`, `port/`, `tools/`, build files and code samples in `docs/`) is licensed under the [MIT License](LICENSE), and documentation prose under `docs/` is licensed under CC BY 4.0. No licence is granted by this project over the game-derived renders and screenshots. Every release package carries `LICENSE`, `LICENSE-SCOPE.md`, `THIRD-PARTY-NOTICES.md` and the licences of SDL3 (zlib), Dear ImGui (MIT), Lua (MIT), zlib and minizip (zlib), the Barlow and Inter fonts (OFL) and FFmpeg (LGPL 2.1, with its source published beside each release so you can relink it) in `licences/` (`assets/licences/` in the APK, `OpenBloodMoney.app/licences/` in the IPA). See [LICENSE-SCOPE.md](LICENSE-SCOPE.md), [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) and [Legal and Licensing](docs/legal.md) for the full terms, FFmpeg relinking details and contribution rules.
