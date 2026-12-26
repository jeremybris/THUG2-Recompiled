# Tony Hawk's Underground 2 - XBE Recomp

An unofficial native Windows and Linux port of the original Xbox version of Tony Hawk's Underground 2 (title 4156003C, XDK 5849),
made by statically recompiling the game's `default.xbe` with [Xbox XBE Recomp](https://github.com/TGP482/XboxXBERecomp)
(copied into `sdk/`, upstream commit in `sdk/UPSTREAM_COMMIT`).

> This project contains no game code or assets. You need your own copy of the game: its disc image (`.iso`) or the
> extracted files. `assets/`, `generated/` and build output are ignored by git and must never be committed.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Status

Boots, plays the intro movies, reaches the main menu, loads the Training level and gets in-game with keyboard or
controller input. Text, HUD and the pause menu draw correctly.

The publisher and studio logos and the intro film are skipped at boot; `skip_intros = false` in `settings.toml`
beside the exe plays them again.

**Recomp Settings** is a page in the game's own options menus: main menu -> Game Options -> Recomp Settings, and
pause -> Game Options -> Recomp Settings. A (Space) steps a row to its next value; changes apply at once and are
saved to `settings.toml`. The page scrolls; below the rows, **Default** puts every row back to its value on a
first run, and **Done** leaves the page.

| Row | Values |
| --- | --- |
| Window | Fullscreen, Borderless, Windowed |
| Resolution | Desktop, or any mode of the monitor from 640x480 up |
| Render Scale | 50% to 200% of the output height (the game's 640x480 frame is drawn at this size) |
| Aspect Ratio | Auto (16:9 on a 3:2 or wider output, else 4:3), 4:3, 16:9; the game widens its view for 16:9 |
| Frame Limit | 30, 60, 120, Display (the monitor's refresh rate), Off |
| VSync, Filtering, Audio, Skip Intros | on/off, anisotropy, speaker layout, boot films |
| Language | English, Chinese, Hindi, Spanish, Arabic, French, Bengali, Portuguese, Russian, Indonesian, German (left/right, or A). See below |
| HDR | Off, On. HDR10 output; needs Windows HDR switched on for the display and the Direct3D 12 renderer |
| Paper White | 80 to 500 nits (left/right): how bright SDR white is drawn |
| Peak Brightness | 400 to 4000 nits (left/right): how bright the strongest highlights get |

**Language** is the console's language setting. An Xbox game asks the console for its language as it starts and
plays in it when it has it; this game has English, French and German (its `.prx`, `.prf` and `.prd` files), so those
three work, and the row shows "(Restart)" until the game is started again. The other entries are placeholders and play
in English: the console itself had numbers for Spanish, Chinese and Portuguese, which are passed on to the game, and
none for Hindi, Arabic, Bengali, Russian or Indonesian. The list is the ten most spoken languages plus German, which
the game has. On a first start (a `settings.toml` without `language`) the game takes the computer's language: the
Windows display language, or `LANGUAGE`, `LC_ALL`, `LC_MESSAGES`, `LANG` on Linux; after that only the row, or
**Default**, changes it.

Below Recomp Settings, in the same two options menus (main menu and pause menu), **Quit Game** closes the game at
once, without a confirmation.

### Cheats

**Cheat Codes** in the main menu's Game Options no longer asks for a code: it opens a page with a switch for each
cheat of the Xbox game's code table, all off at first. The pause menu's Game Options has the same page.

| Switch | While it is on |
|---|---|
| All Levels | every level can be chosen |
| All Movies | every film in Game Movies can be played |
| Always Special, Perfect Rail, Perfect Skitch, Perfect Manual, Moon Gravity | the gameplay cheat is active |
| Natas Kaupas, Nigel Beaverhausen, Paulie Ryan, Phil Margera, Shrek, Soldier, The Hand, Steve-O, Jesse James, THPS Tony Hawk | the skater can be picked |
| Story Skaters | the six skaters met in Story Mode can be picked |
| Pedestrians 1 to 8 | that group of pedestrians can be picked as skaters |

A code used to write its unlocks into the career, and so into the next save, for good. A switch writes nothing:
while it is on the game is told that the cheat's flags are set, and turning it off gives back exactly what the
career had earned. The switches are kept in `settings.toml` (`cheat_...`), and **Default** in Recomp Settings turns
them all off. All Levels does not open Story Mode's chapters, which the code did by rewriting the story's progress.
The names of the cheats are in English in the French and German game.

Known problems:
- The game was made to run at 60 fps. Above that its frame timer is corrected so it plays at normal speed
  (measured at 120 fps), but physics and animation at the smaller time steps have had little play testing.
  The SPECIAL meter, which the game empties by one point a frame, is corrected to empty by one point each 1/60 second
  (measured at 60, 120 and about 1000 fps). Other things the game counts in frames may still run fast: please
  report them.
- Only main menu -> Story -> Training and Free Skate -> Training have been run, and one save made. Everything else
  is untested: other levels, loading a save, create-a-skater, music playback, split screen, System Link.

## Linux

The Linux build is the same game and runtime with an SDL3 window, Vulkan for the picture and SDL for sound and
controllers. It needs an x86-64 PC, glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 and later), a graphics
driver with Vulkan 1.3, and `clang` with `lld` installed
(`sudo apt install clang lld`, `sudo dnf install clang lld`, `sudo pacman -S clang lld`): the first start compiles the
game's code on your PC into `libTHUG2.so`, with the system's clang, behind a small progress window (or as
`progress` lines with `--prepare`). Later starts go straight to the game.

```
./THUG2 --game=/path/to/game.iso
```

or put the `.iso` (or the extracted game) in an `assets` folder beside `THUG2`, as on Windows. Settings, saves
(`hdd/`), logs and caches are written beside the program, or in the folder `--data=<folder>` names.

Differences from Windows: Vulkan is the only renderer; there is no HDR (the HDR rows do nothing); texture
replacement reads DDS files only, and dumps textures as DDS; replacement folders are read once at start instead of
being watched; no boot splash.

Tested on Ubuntu 26.04 under WSL2 with Mesa's software Vulkan (llvmpipe) only: first-run build, main menu, Recomp
Settings (a live resolution change), Quit Game, saving, and the Training level in Free Skate, with the keyboard.
Not tested: a real GPU driver (NVIDIA, AMD, Intel), controllers, fullscreen on a real desktop, 5.1 sound, System
Link, Steam Deck.

## RecompLauncher

A release carries `recomplauncher.json`, so [RecompLauncher](https://recomplauncher.com) can set the game up: you
pick your disc image (`.iso`) or the folder it was extracted to, the launcher runs the one-time build of the game's
code without a window, and Play starts the game. The settings above also show on the game's page there. Under the
launcher everything the game writes goes into `recompdata` in the game's folder. This has been tested by running the
game the way the launcher does, not in RecompLauncher itself, and not on Linux through Proton.

`recomplauncher.json` lists two known copies. The whole disc (7,825,162,240 bytes, CRC-32 `5a583b51`) is Redump's
"USA, Europe" entry. The trimmed XISO (3,575,709,696 bytes, CRC-32 `da7678dd`) was measured from the image this port
was made with, which holds the game partition only; it is not a Redump value, and an image trimmed with another tool
can differ and still work.

The options it uses work by hand too. Without them nothing changes: the game is looked for in `assets` and
everything is written beside the exe.

| Option | What it does |
| --- | --- |
| `--game <path>` | The game's disc image or extracted folder, instead of the `assets` folder |
| `--data <folder>` | Where the game writes, instead of beside the exe: `settings.toml`, saves (`hdd`), `logs`, `CrashDumps`, `textures`, the shader cache (`cache/shader_cache`) and the game code built on this PC (`build`). The `RECOMPLAUNCHER_DATA` environment variable does the same |
| `--prepare` | Builds the game's code without a window, printing `progress <0 to 1> <text>` lines, then exits with 0 once it is built. Needs the game: `--game`, or the `assets` folder |

`--game=<path>` and `--data=<folder>` are read too.

## Building

Needs Visual Studio 2022 Build Tools (C++), Clang/LLD, CMake, Ninja, Python 3 and Git.

1. Put `default.xbe` in `assets/` (`python tools/xiso.py extract <game.iso> assets default.xbe`).
2. Run `build.bat`, or by hand:
   ```
   tools\dev.cmd cmake -S . -B <build dir> -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2
   tools\dev.cmd cmake --build <build dir>
   ```
   Keep the project and build paths short: the dependencies have deep trees and overflow 260 characters otherwise.
   `-DCMAKE_BUILD_TYPE=Debug` gives a build with verbose logs (`logs/thug2_NNN.log`).
3. Put the game where the exe finds it: an `assets` folder beside `THUG2.exe` (or up to five folders above) holding
   either the `.iso` alone, or `default.xbe` with all of the disc's folders. An `assets` folder with only
   `default.xbe` in it is taken for an incomplete extracted game.

`config/game.toml` is already written; `build.bat` only runs `xbe_symbols` when it is missing.

On Linux: clang, lld, CMake, Ninja, Git and the development packages SDL3 builds against (X11, Wayland, PipeWire or
PulseAudio, ALSA, udev; `build.sh` lists them for Ubuntu). Put `default.xbe` in `assets/`, then run `./build.sh`, or
`cmake --preset linux && cmake --build out/build/linux`. The program is `out/build/linux/THUG2`.
`./release.sh v1.0.0` packs `THUG2-v1.0.0-Linux-x64.tar.gz`; a build runs on the glibc of the system that made it and
newer ones, so releases are made on Ubuntu 22.04 (glibc 2.35); `OUT=<build folder> ./release.sh` packs a build made
elsewhere.

The Linux pieces of the runtime are in `sdk/runtime/linux/` (window and main loop, audio, first-run build, DXC
loader, and small stand-ins for the Windows headers the shared code includes); the Windows-only files are left out
of the Linux build by `sdk/cmake/XbeRecomp.cmake`.

`release.bat v1.0.0` packs `THUG2-v1.0.0-Windows-x64.zip` (without a version, `THUG2-Windows-x64.zip`): the exe, the
compiler folder and `recomplauncher.json`, and no game code.

## Controls

Any SDL3 controller, or the keyboard (`src/common/keyboard.cpp`):

| Keys | Pad | Keys | Pad |
| --- | --- | --- | --- |
| Arrows | D-pad | W A S D | Left stick |
| Space / Num2 | A | I J K L | Right stick |
| E / Num6 | B | Q / Num4 | X |
| R / Num8 | Y | Enter / Backspace | Start / Back |
| Z / Num1, C / Num3 | Triggers | 1 / Num7, 2 / Num9 | White, Black |
| F, G | Stick clicks | F9 | Log every guest thread's stack |

## What was changed for this game

- `config/game.toml`: `xbe_symbols` found 149 of 243 XDK functions. Added by hand, each with its reason in the file:
  `BinkWait`, `BinkNextFrame` (the movie hook called a missing symbol), `D3DDevice_BeginPush`, `D3DDevice_EndPush`
  (the renderer writes raw push buffer commands; unhooked, the library's own code ran against a device the host never
  filled in), `D3DDevice_SetPalette` (the SDK has no 5849 signature for it; unhooked, P8 textures - fonts and 2D
  sprites - were decoded without their colours).
- `src/game/hooks.cpp`: the frame timer (0x1BF8C0) averages the vertical blanks of the last four frames into the
  frame ratio that scales all movement and clamps it to at least 1.0. Above 60 fps the hook writes the measured
  frame time instead (float 0x3A0AA8, double 0x3A0AB0); without it the game ran 2x fast at 120 fps.
- `src/game/hooks.cpp`: `BinkOpen` (0x233EF0) fails once for each boot film while `skip_intros` is on; the game's
  movie player treats that as a film that has ended.
- `src/game/recomp_menu.cpp`: the Recomp Settings page. The script file parser (0x3AE00) is hooked; as
  `gamemenu_options.qb` and `mainmenu_options.qb` go through it, a menu item is added to each and three new scripts
  are appended, built from the game's own menu scripts. The scripts read and step the values through the script
  function `PrintMemInfo` (0xA07A0), which the host answers when it is called with `recomp_get`, `recomp_step` or
  `recomp_ask`. Nothing on the disc is changed. The values are in `src/common/recomp_menu.cpp`.
- `sdk/runtime/gpu` (local patch to the SDK, all three renderers): nothing outside the skater's shadow map casts
  a shadow. A shadow sampler's border is the cleared depth, and a pixel at or past the light's far plane stops one
  depth step short of it (`ShaderHooks::Shadow`). Read literally, the game's border colours and its GREATER test
  shadowed all ground outside the map (a lit square around the skater) and all ground past the far plane (a long
  straight edge that followed the skater). What the console does at these limits is inferred from the game looking
  right there, not measured.
- `sdk/runtime/gpu/d3d12.cpp`, `pass_hlsl.h`, `sdk/runtime/app` (local patch to the SDK): HDR10 output. With the
  `hdr` setting on and Windows HDR on, the swap chain is 10-bit BT.2020 PQ; the frame is composed as SDR and one
  pass (`kHdrOutHlsl`) puts SDR white at `hdr_paper_white` nits and stretches luminance above half of white so that
  full white reaches `hdr_peak`. The game renders SDR, so this is an expansion, not native HDR; the HUD is part of
  the frame and is expanded with it. Direct3D 11 and Vulkan ignore the setting.
- `sdk/runtime/gpu/d3d12.cpp` (local patch to the SDK): compiled shaders are kept in `shader_cache/` beside the
  exe. The renderer compiles each shader when a draw first needs it (120 shaders, 1.5 s in all, on the way into
  Training), which stalled frames in every run; now only in the first. Deleting the folder is safe.
  A shader's first compile skips optimization, which halves that stall (about 5 ms a shader). A frame well over
  the usual pace is logged as `slow frame` with what the renderer created in it, so stutters leave a trace in
  `logs/thug2.log`.
- `sdk/runtime/app` (local patch to the SDK): an `aspect` setting that overrides the automatic 4:3 or 16:9 choice.
- `sdk/runtime/app`, `sdk/runtime/gpu` (local patch to the SDK): `--game`, `--data` / `RECOMPLAUNCHER_DATA` and
  `--prepare`, for launchers (see RecompLauncher above). `app::DataDir()` is where the game writes; a build made
  under a data folder goes to its `build` folder, and its stamp is removed before a build starts, so one cut short
  never looks finished.
- `sdk/runtime/kernel/files.cpp` (local patch to the SDK): a transfer that succeeds on a handle opened without
  `FILE_SYNCHRONOUS_IO_*` now returns `STATUS_PENDING`, with the status block and event already set. The game's
  music streamer treats an overlapped `ReadFile` that returns TRUE as the end of the file, which hung every cutscene.
- `src/common`: keyboard pad, F9 thread dump.

## Tools

- `tools/xiso.py` lists and extracts Xbox disc images.
- `tools/dev.cmd <command>` runs a command with the toolchain on PATH.
- `tools/pre.py` lists and extracts the game's `.pre`/`.prx` archives, `tools/qbdump.py` prints a `.qb` script file
  as text, `tools/cfuncs.py` lists the script functions in `default.xbe` with their addresses.
- `tools/runtest.ps1` starts a build, plays a timeline of key presses and screenshots, and prints the log.
- `python sdk/tools/symbols/xbe2pe.py config/game.toml analysis/thug2_flat.exe` writes a flat PE of the game with
  every known function exported, for a disassembler or decompiler.
