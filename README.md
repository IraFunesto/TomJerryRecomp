## ☕ Support my work

If you enjoy my work, consider supporting me on Ko-fi!

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/irafunesto)

---

# TomJerry Recompiled

<!-- retcomm-readme-metrics -->
[![GitHub downloads (all assets, all releases)](https://img.shields.io/github/downloads/IraFunesto/TomJerryRecomp/total)](https://github.com/IraFunesto/TomJerryRecomp/releases)
[![GitHub downloads (latest release)](https://img.shields.io/github/downloads/IraFunesto/TomJerryRecomp/latest/total)](https://github.com/IraFunesto/TomJerryRecomp/releases/latest)
[![GitHub release](https://img.shields.io/github/v/release/IraFunesto/TomJerryRecomp)](https://github.com/IraFunesto/TomJerryRecomp/releases/latest)
<!-- /retcomm-readme-metrics -->

<p align="center">
  <img src="docs/screenshot-ultrawide.png" alt="Tom and Jerry in House Trap running ultrawide in split screen" width="900">
</p>

Static recompilation of **Tom and Jerry in House Trap** (PlayStation, PAL
SLES-03181) built on [psxrecomp](https://github.com/mstan/psxrecomp) and
[recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui). The game runs
as native code on your PC, compiled from your own disc, with a widescreen mod
and quality-of-life fixes on top.

<img src="docs/cover.png" alt="Tom and Jerry in House Trap PAL cover" width="200" align="right">

| | |
|---|---|
| Players | 1 to 4 (split screen, online) |
| Region | PAL (Europe) |
| Publisher | Ubi Soft / NewKidCo |
| Year | 2000 |

## What this adds

All enhancements live in the bundled **Tom & Jerry Widescreen** mod package
(launcher → Mods) and can be switched off.

The full list of changes is in [CHANGELOG.md](CHANGELOG.md).

**Widescreen** (fit to window, 4:3, 16:9, 21:9 or 32:9) — a real wider field of
view, not a stretched picture:
- the whole room is drawn at the screen edges: props, walls and the full
  floor, which the original only built for a 4:3 window around the camera;
- the HUD (portraits, health bars, button prompts) is anchored to the corners
  of the wide screen, in both split-screen views;
- the menus, the opening pictures, the film, LOADING and the level book fill the
  window too, up to 32:9: their drawings go on past the original edges.

**HUD size** — 100 / 85 / 75 / 65 % (default 75 %): the low-resolution HUD art
is drawn smaller so it looks sharper next to the high-resolution game. Where
there already is black round the picture, the HUD can stand there instead.
Options add the health as a percentage, a power-up message that stands still and
the button icons of PlayStation, Xbox or Nintendo Switch.

**3 and 4 players** — on one PC in split screen, or online. Free for all or in
teams, in every level. On the TWO PLAYER page L1/R1 change the number of
players, L2/R2 the rule, Cross picks a character and Square its costume.

**Other characters** — Quackers, Spike, Toodles, Uncle Pecos, Peep and Tiny are
playable, with their own bodies, and there are 19 costumes besides.

**House and objects in high detail** — the *detailed rooms* download of the release
page goes into `tj_data` (you get `tj_data/ROOMS`): new models, with light and
shadows, for the rooms, the furniture, the traps and what one throws. The option
"House and objects" goes back to the originals at any time.

**Language** — the launcher's *Language* option starts the game in one of its seven
languages and leaves the language page out.

**High-definition textures** — the *HD textures* download of the
[release page](https://github.com/IraFunesto/TomJerryRecomp/releases/latest) goes
into `tj_data` (you get `tj_data/HD`). It needs a graphics card with BC7
textures (any of the last ten years). `tools/hd/make_hd.py` makes the pack from
your own files.

**Emotes** — the right stick opens a wheel, its click is the character's voice.

**Combos and a new trap** — two quick blows and a third at the right moment; X in
front of Spike's kennel sets it as a trap.

**Settings inside the game** — the launcher's settings are also in the game's own
OPTIONS and pause menus, together with a choice of the music.

**Frame rate** — 30 fps on NTSC timing (default), the speed the game was
designed for; the PAL release runs at 25 fps and never compensated. Music is
unchanged. 25 fps PAL remains available.

**60 fps** (off by default, Mods → Display) — two pictures for every step of
the game, so movement is smoother at the same speed. The original shows one
picture every two screen refreshes on purpose; forcing it to 60 would only
make it run twice as fast.

**Online play** — for 2 to 4 players. *Online* in the game's own main menu: host a match, or join
one found on the local network or by address. The host can hide the rival's
view: each player then sees only their own, in the middle of the screen, and
has to find the other. Who is knocked out watches the others, or the whole level
from above. If a player leaves or the connection drops, the other
one goes back to the menu with a message. All need the same version, frame rate
and level files; everything else is each PC's own. Over the internet the host's port 27470 (TCP and UDP) must
be reachable.

**VSync on high-refresh monitors** — no tearing on 120/144/165 Hz screens
without G-SYNC or driver tweaks, game speed unchanged.

**Fixes**
- LOADING screens are centred (no black band, no cut-off bottom).
- Italian text fix: "SI" in the pause and options menus was an orange block
  (the font has no accented I); it now reads correctly.
- Netplay disc check fixed for the standard Redump dump.

**Game data as files** — on first start the game extracts your disc into a
`tj_data` folder and plays from it: every file of the disc as a plain file,
and the game's big `RESOURCE.RES` archive split into its 239 original files
(textures, models, levels, music, films) under their own names.
- **Instant loading**: menus, levels and graphics load from those files at
  once instead of at CD speed. Music and videos still stream in real time.
- **Levels as text**: each level is also written as readable text
  (`tj_data/RESOURCE/LEVELS/LEVELn/LEVELn.txt`) and the game reads it back:
  move, add or remove furniture and play your version (option "Levels from
  text files", on by default).

**All levels open** (on by default) — every level can be picked in the level
book from the start, what the game's own cheat does.

**ALLROOMS test level** (off by default) — an unused pre-release level found
on the disc, all 15 rooms of the house in one level, made playable as level 1.

**Every door open** (off by default) — every level is played in the whole
house: the doors a level keeps closed open, and the rooms behind them come
from the other levels.

**Random weapons** (off by default) — every level start puts a random item,
out of all those found in the game, on each weapon spot of the house.

**Your own levels** — a level is a folder `tj_data/RESOURCE/LEVELS/NAME` with
`NAME.txt` (plus `ITEMS.txt` and `PIECES.txt`). The level book shows them after
its 15 original pages: L1 jumps to them, R1 back. `PAGE.txt` in the folder has
the page's name and the original level it takes opponent and music from,
`PREVIEW.png` (or `.jpg`, `.bmp`) its picture. `LEVELS/BOOK.txt` sets their
order, hides one, or puts one in place of an original. In the editor: type a
name, *From nothing*, *New room*, link the rooms with *Doors*, drag the
furniture in, *Cover*, *Save*. The vacuum cleaner and the mower get a route
round the furniture by themselves; *Route* changes it by hand. *Pieces* builds
walls (bent ones too), floors, ramps, stairs, blocks and water, which nobody
can walk through.
`tools/levels/villa.py` builds a complete 12-room example, and
`tools/levels/manor.py` a 15-room one out of both games (it needs the Tiny Toon
import below): its rooms go round in a circle and each has two ways out or more.
Run the script with Python, then `tjedit --bake NAME`.

*Start: Jerry / Tom* in the editor sets where the two begin (`start jerry|tom
ROOM X Z` in `PIECES.txt`). With several places for each, every match picks one
of them, Tom's in Jerry's room or the next one.

To give a level to someone, give them its folder: it goes into their own
`tj_data/RESOURCE/LEVELS`. The editor alone is not enough, it needs the
`tj_data` folder the game makes from your disc at its first start.

**Doorways** — with the native renderer the real next room is drawn through
every doorway, at any aspect ratio, instead of the painted backdrop.

**Vulkan** — the renderer is built when the free [Vulkan SDK](https://vulkan.lunarg.com/)
is installed on the PC that compiles the game; otherwise use OpenGL.

**Level editor** — `tjedit.exe`, next to the game in the release (from source, in `tools/editor`: `gcc -O2 -o tjedit.exe
tjedit.c -mwindows -lopengl32 -lglu32 -lgdi32 -lcomctl32 -lcomdlg32`) edits the level
files of `tj_data` and shows the rooms as the game does: the game's own
models and textures, the checkerboard floors, the weapons on their spots.
Furniture and weapons are added by dragging them from the palette into the
room and deleted by dragging them onto the red bar; furniture moves by
dragging it (blocking furniture takes its floor cells along) and turns with
Q/E. Its random generator builds a new level: rooms swapped for compatible
versions from the other levels, furniture moved around while every door and
weapon spot stays reachable, random weapons. It speaks English, Italian,
French, German, Spanish, Dutch and Danish. Saved levels are played with the
option "Levels from text files"; delete a level's `LEVELn.txt` and
`ITEMS.txt` to get the original back.

**Rooms and objects of Tiny Toon** - *Tiny Toon Adventures: Plucky's Big
Adventure* runs on the same engine. With a disc image of your own, the editor's
**Tiny Toon...** button (or `tjedit --import-tiny IMAGE.bin`) brings its models
and rooms in: the objects get a category of their own, **Add a room...** offers
the whole rooms, and its ladder, dropped on a room, stands against the back wall
and works as a door (Link from here / Link here). Nothing of it is distributed.

**No end credits** (on by default) — winning the last level goes straight back
to the level book instead of starting the long credits, which cannot be
skipped. CREDITS in the main menu still plays them.

**Hidden pause menu** (off by default) — the game's cheat flag: the pause menu
gains LEVELNUM, PYR 1 HEALTH and PYR 2 HEALTH.

The cheat codes, the unused pre-release level, images and models found on the
disc, and tools to export them are described in
[docs/HIDDEN_CONTENT.md](docs/HIDDEN_CONTENT.md).

Plus everything psxrecomp provides: high internal resolution, texture
filtering, save states, controller rumble.

## How to play

1. Download the latest zip from
   [Releases](https://github.com/IraFunesto/TomJerryRecomp/releases/latest)
   and extract it into a new folder.
2. Run `TomJerry_Recompiled.exe` (Python 3 required).
3. Select your own disc (.cue/.bin) and follow the **Generate & rebuild**
   wizard: the game is compiled on your PC.
4. Play. The launcher's Mods page, or OPTIONS in the game, has the settings.
5. If you like, add the downloads of the release page: the HD textures and the
   detailed rooms into `tj_data`, the level *The Villa* into `tj_data/RESOURCE/LEVELS`.

The download contains no game data and no Sony BIOS; OpenBIOS (MIT-licensed)
is used when you do not provide your own.

## Legal

You must own the original game. Disc images under `disc/` are gitignored and
must never be committed. Retail BIOS dumps are not redistributed; OpenBIOS is
used for Generate unless you supply your own SCPH locally.

App icon: Tom, cropped from the PAL cover (`assets/psxrecomp.ico` / `.png`). Windows builds embed it via `APP_ICON`.

Optional box art under `launcher_assets/img/` may come from
[libretro-thumbnails](https://github.com/libretro-thumbnails/libretro-thumbnails)
(`Named_Boxarts`); see `BOXART_SOURCE.txt` when present.

## Quick start (dev)

```bash
git submodule update --init --recursive
git -C psxrecomp apply ../patches/psxrecomp-tomjerry.patch   # disc folder, archive split, mod API
git -C recomp-ui apply ../patches/recomp-ui-tomjerry.patch
./psxrecomp/tools/ci/build_emitters.sh
python3 psxrecomp/psxrecomp_cli.py generate \
  --config game.toml --project-root . --disc disc/<your>.cue
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target psx-runtime
```

Zip prefix for CI artifacts: `tomjerry`.

## Symbols

Progressive map: `symbols.toml` → `python3 tools/sync_symbols.py` →
`psx_symbols.h` (`PSX_FN_*`). See `psxrecomp/docs/SYMBOLS.md`.

## Framework pins

Submodule gitlinks (`psxrecomp`, optional `recomp-ui`, nested `recomp-net`)
are authoritative. `framework_pins.txt` is an optional scaffold snapshot;
release CI logs SHAs with `record_pins.sh` but builds whatever the gitlinks
resolve to. Bump submodules deliberately — do not float on `main`/`master`
in release CI.

<!-- retcomm-readme-raid -->
---

<p align="center">
  <sub><b>R.A.I.D. — Retro AI Development</b> · a Discord for AI-assisted retro reverse-engineering, decomp &amp; recomp</sub>
</p>

<p align="center">
  <a href="https://discord.gg/Ad9BwSzctP"><img src=".github/raid-discord.png" alt="Join the Retro AI Development (R.A.I.D.) Discord" width="200"></a>
</p>
<!-- /retcomm-readme-raid -->
