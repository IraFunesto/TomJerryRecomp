# Hidden and unused content

What the PAL disc of Tom and Jerry in House Trap (SLES-03181) holds beyond what
the game shows. None of the game's files are in this repository: the tools
below read the folder the game extracts from your own disc (`tj_data`).

## Cheat codes

The level book (FRONTEND.OVL, function `0x8004A194`) checks the pad once as it
opens:

| Code | Buttons held |
|---|---|
| CHEAT CODE 1 | L2 + R2 |
| CHEAT CODE 2 | Left + L1 + R2 + Circle |

Either one sets a flag (`0x80032618`) that

- opens every level in the book (the highest level reached, `0x8003262C`,
  becomes 14), and
- adds three entries to the in-game pause menu: **LEVELNUM**, **PYR 1 HEALTH**
  and **PYR 2 HEALTH** (GAME.OVL).

The book clears the pad and reads it back a few instructions later, so the code
is only seen when a VBlank interrupt falls in between. In the recompilation it
never does, so both are launcher options instead (Mods > Game):

- **All levels open** (on by default): what the cheat does to the book, at the
  same point, so the book still opens on the page you reached.
- **Hidden pause menu** (off by default): sets the cheat flag itself.

## Unused level: ALLROOMS (playable)

`LEVELS\ALLROOMS.WEC` is in RESOURCE.RES but in no pack the game loads, and no
level number points at it. It is a pre-release test level: one of each of the
15 room kinds in a single house, linked by doors, with a few pieces of
furniture in each room. It uses an older version of the level format (objects
are 10 bytes, the final format has 12) and pre-release model names
(`kitchen`, `living`, `fridge`, `bedroom`...).

The **ALLROOMS test level** option (launcher, Mods > Game, off by default)
makes level 1 in the book play it. On first start it is converted to the final
format and written as `tj_data/RESOURCE/LEVELS/ALLROOMS.txt` (editable like
the other levels):

- each room shell becomes the final shell of the same kind and size whose
  doors match best (most match exactly; the alley, garden, game room, hall
  and landing have a door or two the final shell does not show);
- renamed furniture gets its final model (`fridge` -> `frimain`,
  `matress` -> `kmatress`, `longunit` -> `units01`, `trunkc` -> `trunkclo`,
  `studydsk` -> `studydes`);
- the item spots of the matching final room are added, since the test level
  has none.

The rooms, doors and furniture placement are the level's own. The same
conversion is in `tools/res/allrooms.py`.

### Every door open

ALLROOMS is also the plan of the whole house: which door of which room leads
where. The final levels use 5 to 11 of the 15 rooms and keep the doors to the
others closed (the room model shows a wall there and the floor grid has no
door). The **Every door open** option (off by default) plays any level in the
whole house on that plan:

- the level's own rooms keep their furniture, items and paths, with the room
  model that has all the doors and the doors of the plan;
- the other rooms come from the final level whose version of the room matches
  the plan best, with that level's furniture and item spots.

The whole house needs about 200 KB of furniture models, more than any final
level (the largest needs about 150 KB) and more than the memory left while the
level pack is loaded. So, with the level files read from text, the game gets a
level pack holding only the level it is about to play (the 15 levels' files are
the last 225 KB of the pack), which leaves the room. The same construction is
in `tools/res/openhouse.py`.

## Unused images

Images in RESOURCE.RES (resources 44 to 48) that no loader in the executable
or the overlays is called with, and that the game never read in a run through
the menus, the demo and the level book (PNG via
`tools/res/export_unused.py`):

- `MOCKUP1.TIM`, `MOCKUP2.TIM`: pre-release screenshots with a different HUD.
- `TJLOGO16.TIM`, `TJLOGO24.TIM`: the game logo in 16- and 24-bit colour.
- `COPYRITE.TIM`: a 640x480 copyright screen.

(`CREDITS.TIM` and `CREDITS.TXT` are used, by the Credits screen.)

## Unused models

`PIANO.S3D` (an upright piano), `FIRE01.S3D` (a fireplace other than the one
the levels use) and `HEARTH.S3D` are not placed by any level and not in the
model packs.

## Items: none unused

Every weapon and power-up in the item pack (`CONGAME.BIN`) is reachable in some
level: the level tables list the weapons, the five power-ups (dog bell, steak,
invisible ink, speed, strength) appear from level 6 on, and what no table lists is
what others turn into (a bag of marbles thrown down, spilt oil, sheets of paper) or
a goal of a special level (the instruments, the presents for Toodles). The numbers
missing from the tables are these. The pack also holds four flat pieces (two
strips, two squares) that no table points at.

## Other unused files

- `DEMOLOOP\DEMO1.TXT`: despite the name, a binary pad recording for the demo.

(`AUDIO\GAME\LEVEL141.*` and `LEVEL142.*` look unused but are level 14's sound
banks: there is no `LEVEL14.SGD`.)

## Levels as text

Each level is written once as text next to its file
(`tj_data/RESOURCE/LEVELS/LEVELn/LEVELn.txt`) and read back each time the
level starts. Change a line and the game plays your version. The level is
put in the level pack in place of the other levels' files (only one level is
played at a time): the pack never grows, as the game has no memory to spare
past it. The
format is described at the top of each file and in `plugins/tomjerry_levels.c`.

## Tools

- `tools/res/export_unused.py`: writes the unused textures (PNG), models
  (`.obj`, plus every model of the game) and ALLROOMS as text to
  `tools/res/out/unused/`.
- `tools/res/s3d2obj.py`: any `.S3D` model to `.obj` (geometry only).
- `tools/res/tim2png.py`: TIM images to PNG.
- `tools/res/wec.py`: level files to text and back.
- `tools/res/allrooms.py`: ALLROOMS in the final format, as text.
- `tools/res/openhouse.py`: a final level in the whole house, as text.
