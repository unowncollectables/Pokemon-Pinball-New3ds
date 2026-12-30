# Pokémon Pinball: Ruby & Sapphire — New 3DS port

A native New 3DS port built on the [pret/pokepinballrs](https://github.com/pret/pokepinballrs)
decompilation. This repository contains **only original port code**: a GBA
hardware layer for the 3DS, build tooling and a script that adapts the
decomp tree at build time. It contains no game code, graphics, music
or other Nintendo material. You need your own dump of the US ROM
(SHA-1 `9fec81ce2c5df589e0371a0bf2f92a5fe8db730b`) to build.

## How it fits together

| Path | What |
| --- | --- |
| `scripts/build.sh`, `upstream.lock` | One-command build from your ROM; the pinned decomp commits |
| `tools/prepare.py` | Copies a built pret tree to `build/game` and applies the port's exact-match patches |
| `port/src/gba_core.c` | GBA memory regions, BIOS calls, DMA, interrupts, frame loop |
| `port/src/gba_ppu.c` | Software picture unit (text backgrounds, sprites, blending), including the tall 240x480 renderer |
| `port/src/layout.c` | Arranges the tall picture on the two screens: side panels (1:1) or zoomed view that follows the ball; the wordmark is drawn in code |
| `port/src/tall.c` | Tall-table support: wide sprite Y tracking and the OAM snapshot |
| `port/src/audio.c` | Audio output: picks up the engine's samples, synthesises the Game Boy tone channels |
| `port/src/save.c`, `files.c`, `crash.c` | Save file with its backups, background file writing, crash logger |
| `port/src/panel.c`, `config.c`, `input.c`, `stats.c` | The settings panel, the settings file, the control schemes, the player's statistics |
| `port/game/port_play.c` | Our own code that is compiled with the game: restart, quit, extras, Pokédex list, save checks |
| `platform/ctr.c` | 3DS front end (libctru) |
| `cia/` | HOME Menu installer settings and our own banner |
| `platform/headless.c` | Test front end: scripted input, frame and audio dumps |

## Building

You need Linux or WSL with devkitARM and libctru (`/opt/devkitpro`), `git`,
`make`, `gcc`, `g++`, `python3`, `jq` and `libpng-dev`, plus your own ROM.

    scripts/build.sh /path/to/your/pinball.gba     # -> build/pinball-rs.3dsx
    scripts/make_cia.sh /path/to/cia-tools/bin     # -> build/pinball-rs.cia (optional; needs makerom and bannertool)

`scripts/build.sh` fetches pret/pokepinballrs and pret/agbcc at the commits in
`upstream.lock`, rebuilds the game, stops unless the result is byte for byte
your ROM, then adapts that tree and compiles it with the port. The
[Pokémon 3DS Builder](https://github.com/unowncollectables/patch-builder)
does all of this, tools included, from one window.

After running the build script, build the headless runner with
`make -C build/game -f ../../game.mk PRET_TOOLS=../upstream/pokepinballrs/tools`
(requires `gcc-arm-linux-gnueabihf`). Run `python3 scripts/check_gameplay.py` with
`qemu-arm` installed, or pass `--qemu qemu-arm-static`. The check plays both tables
in both layouts, triggers the game's bonus entry and return routines in the
headless build, and checks screen dumps and follow-camera movement. It also saves and
continues a game, recovers one from a backup, changes settings, restarts a table from the
settings panel and plays a long automatic game with every extra on.

## Build numbers

`BUILD` holds the build number. Every change that reaches `main` raises it by one.
It shows in `log.txt`, `crash.txt` and the title of the installed app, as `N` or `N-commit`.

## The two-screen table

On the Ruby and Sapphire tables the whole board is drawn 1:1 across both
screens: the top half on the upper screen, the lower half (flippers) on the
touch screen. Layout and physics are unchanged; `tools/prepare.py` only moves
where the game places things on screen and keeps every object active.
Both screens are filled: our own code-drawn panels (Ruby red, Sapphire blue) sit beside the table. In the whole-table view the panels on both screens have a chrome rail, a neon tube and a column of bulbs that chase up the cabinet and blink together for a second when a ball is lost or won. They also put on a short show of their own: gold lights running down the cabinet on a catch, all colours on an evolution, and the two sides flashing in turn on the way back from a bonus stage. The score shows on an orange dot-matrix display, in its own box in the whole-table view and in the score window of the following view. The gray band under the table (the bottom 32 rows of the board, where the original shows only the backdrop) carries our own apron: a dark plate with chrome posts on the lane rails, the outhole between them, and two plaques with the table's name. In the following view the readout sits in small display windows set into the margins. All of our own lettering is smoothed at 2x and 3x (the inside corners of diagonal strokes are filled in) and casts a soft shadow, and the big numbers fade from white into the table's colour. Move the 3D slider for stereo depth: the board, the overlay layers and the sprites sit at different depths on the top screen (slider at zero is the flat picture). Press Y to switch to a zoomed 4:3 view that follows the ball; the screens dim out and back in for a fifth of a second, and the choice is saved. The following view is smoothed and its window only moves when the ball leaves the middle band. Menus and bonus stages are scaled by 1.5 to fill the top screen's height, or shown pixel for pixel in a frame (the MENUS button on the bottom screen switches between the two and is saved; bonus stages always fill the height), with our own controls panel on the bottom screen. With the 3D slider up, the menu and bonus-stage picture sits back behind its frame. The bonus stages keep the original single-screen view. Test switches for the
headless build: `PORT_NOTALL=1` draws the original 240x160 picture,
`PORT_DEPTH=0..256` simulates the 3D slider (the right eye is dumped as `_topR.ppm`), `PORT_VIEW=1` and `PORT_LAYOUTDUMP=1` dump the two panel images, `PORT_NOTHREAD=1` draws on one thread, `PORT_NOCACHE=1` skips the background layer cache, `PORT_MENU_SHARP=1` shows menus pixel for pixel, `PORT_TEST_VIEWSWITCH=n` presses Y at frame n.

## Controls

| | New 3DS controls (default) | Original controls |
| --- | --- | --- |
| Flippers | L / ZL and R / ZR (D-pad left and A work too) | as set in the game's own options |
| Launch the ball | hold and release R, ZR or A | A |
| Push the table | Circle Pad left, right, up | L, R (as in the game's options) |
| Pause | START | START |
| Switch the table view | Y | Y |
| Settings | X in the menus or while paused | the same |

Touch flippers can be switched on: the left and right side of the touch screen flip, and holding and
letting go launches the ball.

## Settings

Press X in a menu, or START and then X during a game. L and R change the page, and everything works by
touch as well. The game stands still while the panel is open.

- **Play**: start the table again without going through the menus, quit to the title, skip or play the opening movie.
- **Keys**: control scheme, Circle Pad, touch flippers.
- **Screen**: table view, how many table rows hide behind the hinge in the following view, menu size, strength of
  the 3D effect, battery sign (when low, always, never), frame rate, and what draws the picture.
- **Stats**: games, time, balls, longest ball, catches, eggs, evolutions and bonus stages, counted by the port.
- **Dex**: every entry with where to find it on each table, or only the missing or caught ones. Names appear once seen.
- **Extras**: what the game's e-Reader cards unlocked (special guests, more encounters, DX mode, the ruin area), for the
  next new game, and any bonus stage straight from the title screen. The game keeps no scores for DX mode and the ruin area.
- **Saves**: the last five sessions that changed the save, each can be loaded from the title screen.

## On the console

Files live in `sdmc:/3ds/pinball-rs/`: `pinball.sav`, `pinball.sav.bak` (the previous complete save),
`pinball.sav.bak1` to `.bak5` (one per session that changed the save, newest first), `settings.cfg`,
`stats.dat`, `gpu.cfg`, `log.txt`, and `crash.txt` if something goes wrong. If the main save is missing or damaged,
the port loads the newest good backup and says so in `log.txt`. A save from the original cartridge (`.sav`, 32 KB or larger)
works when copied there as `pinball.sav`. Files are written in the background, so saving does not stall the game.

Pressing HOME, closing the lid or quitting writes any pending save and view setting to the SD card
first. Coming back from the HOME Menu or sleep, a table in play (or a bonus stage) is paused the way a
player would pause it, with one press of START, so the ball never drains while you find the buttons;
`log.txt` shows `system: table paused`.

The sound safety net stops any music or effect track whose read pointer leaves the game's memory. If
that was the music, the same song starts again from its beginning (at most once every 2 seconds, and
it gives up after 3 restarts in 10 seconds). `log.txt` gets an `audio: bad track pointer` line, the
broken track's bytes once per session, and `audio: restarted music`.

Other switches of the headless build: `PORT_TEST_BOT=<n>` plays by itself (each number is another game), `PORT_TEST_TRACE=1` logs ball and score every
frame, `PORT_EXTRAS=<bits>`, `PORT_CONTROLS`, `PORT_CIRCLE`, `PORT_TOUCH`, `PORT_FPS`, `PORT_BATTERY` and `PORT_SKIP_INTRO` set what the settings panel sets.
The key script accepts touches as `T<x>.<y>`.

The menu's bottom screen shows each table's best score and its name (each beside a small ruby or sapphire), the Pokédex (caught, list length,
seen, with a bar: caught filled in, seen shown dimmer) and the controls. During a bonus stage the bottom screen shows that stage instead: its name, the running
score, balls and coins, the best score of the table it belongs to, and the controls (the settings buttons are not
touchable there, so a stray tap cannot change them mid-stage). In the 1:1 table view the right-hand panel shows the current table's best score,
who holds it, and the Pokédex counts with the same bar. Test switches for the headless build: `PORT_TEST_SUSPEND=<frame>`
acts as a visit to the HOME Menu at that frame, `PORT_TEST_BREAKBGM=<frame>` breaks the music's tracks;
`scripts/check_gameplay.py` uses both.

The table screens (both views, with or without 3D) are put on the screens by the GPU:
the CPU still composes the 240x480 table picture, the right-eye picture and our margin art,
and `platform/gpu3ds.c` uploads them as textures and draws a few textured rectangles with citro3d
(vertex shader `platform/shaders/blit.v.pica`, assembled by `picasso` at build time and embedded).
The zoom, the camera and the margin art stay in `layout.c`. If citro3d cannot start the port falls
back to the CPU presenter in `platform/ctr.c`; to force that, choose CPU under Settings, Screen, Drawn by (or put a `0` in `sdmc:/3ds/pinball-rs/gpu.cfg`).
A boot guard (`gpu.pending`, removed after 600 good GPU frames, on a clean exit, or on a trip to the HOME Menu or sleep
after at least 60 good frames) means a GPU path that hangs or
crashes on a console cannot lock the game out: the next boot logs `gpu: SAFE BOOT` and uses the CPU presenter once.
`log.txt` shows `gpu: citro3d presenter ready` (or why not) and a `gpu` column in the perf lines.

**GPU compositor (experimental, off by default).** `platform/gpucomp3ds.c` draws the table itself on the GPU, SoulSilver style:
the three cached background layers become RGBA5551 textures that are re-uploaded only for the rows that changed, sprite tiles go
through an atlas keyed by (VRAM tile, palette bank) and are drawn as quads in priority order, the fixed UI band is a small texture,
and each eye is the same scene shifted per layer. Frames outside the simple subset (blending or fades, mosaic, windows,
affine or 8bpp sprites, per-line register changes other than BG0 scroll, semi sprites with blend weights other than 0:16, or a
semi sprite over a sprite of a lower priority level) are drawn by the CPU as before. `gpu.cfg`: `3` = GPU compositor shown,
`2` = compare mode (the CPU picture is shown and the GPU picture is checked against it, with `cmpN_cpu.bin`/`cmpN_gpu.bin` dumps
of the worst frames and a `gpuc: compare` line in the log), `1` = presenter only (default). The `gc` column in the perf lines is
the compose time. `gpuc.dbg` holds one debug character (`1` clear colour only, `2`-`4` leave out BG1-BG3, `5` no sprites, `8` sprites only).
Menus and bonus stages still use the CPU presenter, and the headless build always does.

## What comes from where

Everything game-derived is produced on your machine at build time from the
decomp tree, which itself must rebuild your ROM byte for byte. That includes
the game's sound engine: its original ARM code is assembled from that tree
and runs as it is on the 3DS CPU. This repository only holds code written
for the port.
