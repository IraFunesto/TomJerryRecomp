# Changelog

## 0.5.0

### New

**Menus without black bands**
- The menu pictures, the opening pictures, the film, LOADING and the level book fill the whole window at any shape, up to 32:9. The drawings go on past the edges of the original ones.
- The level book is drawn in perspective with its pages going on at the sides; its pages turn more smoothly.
- With the HD textures: the logos, the boar's film at the start and the word LOADING are in high definition too, and the pale fringe along the outlines of the menu pictures is gone.

**Language**
- The launcher has a Language option (Mods, Game): the game starts in that language and leaves its language page out.
- LOADING and the PRESENTS of the first picture are written in the chosen language.

**House and objects in high detail**
- All 15 rooms, the furniture, the traps and the things one throws have new models with light and shadows, on Vulkan and OpenGL. They are a download of their own; the option "House and objects" goes back to the originals at any time, and online each PC chooses for itself.
- Antialiasing of the edges.

**Characters**
- Three more playable characters, inside the program: Uncle Pecos and Peep on Jerry's side, Tiny the bulldog on Tom's, each with a second set of colours. Their wide or small bodies count for the blows.
- Choosing a character: left and right change the character and the costume, down goes to the health bar. Every player has their own row, with 3 and 4 players too.

**Controls**
- One button to throw, and one to put a trap down, instead of two (options "Throwing" and "Putting traps down"). Every PC has its own choice.
- A trap can be put down anywhere, doorways too, exactly where the player stands. It works at once, but spares whoever stands on it until they step off. A new press of tiptoe right after takes it up again.
- "Restart the level" in the pause menu.

**Online**
- Who is knocked out watches the others: L1/R1 for the next player, Triangle for the whole level from above, L2/R2 to zoom.
- A match waits on the LOADING picture until every PC has loaded: each nickname has its percentage, and the host starts it with X. The same at the choice of the characters.
- The OPTIONS of the main menu work during an online session.
- `tj_online.log` says for every player how many pictures a second they make and who is waiting for whom.

### Faster
- OpenGL no longer draws every scene twice.
- Vulkan prepares two pictures at a time, no longer waits for the whole card when the memory for the models is full, clears the screen on the card and keeps the rooms there.
- The views of the other players, when hidden, are no longer built and drawn.
- Replayed frames take fewer snapshots.
- The pictures at the sides of the menus send only the rows that changed.

### Fixed

**Crashes and hangs**
- A thing in flight could be freed twice, a defect of the original game: the memory broke and the game crashed minutes later.
- The report written when the game stops for two seconds could stop it for good.
- An unknown graphics command is left out and written to the log instead of ending the game.

**Online**
- PCs parted by some frames after RESTART: a replayed frame now is the same as the first, to the processor cycle.
- PCs that had played before differed from freshly started ones, with endless reloads.
- The accented A of "AUMENTO VELOCITA" read random memory and made the PCs differ.
- The margin for late buttons fell too low and the match slowed down; a faster PC now gives way to a slower one.

**Match**
- An invisible or protected player could be hurt at every step by a sprung trap (knocked out at once).
- The milk puddle, the kennel's ring and the traps act where they are seen. Spike's kennel stays set when everybody leaves the room.
- The close-up at the end, the previews of the rooms beyond the doors, and the furniture behind them.
- The one-button throw no longer starts by itself after a blow.
- The countdown and the music start when everybody is ready.

**Menus**
- The level book: no squares on the covers, no steps where the page bends, no light triangles when it lands, both pages in the same perspective from the first opening.
- The menu music comes back when leaving the level book.
- "VELOCITA" with its accent is written right in Italian.

## 0.4.0

### New

**3 and 4 players**
- 3 or 4 players on one PC: 2x2 split screen with four, two above and one below with three.
- Free for all, or teams (Jerry's side against Tom's), chosen on the TWO PLAYER page: L1/R1 the number of players, L2/R2 the rule. The same character may be picked more than once.
- Works in all 15 levels and in own levels, the special levels 5, 10 and 15 included (three things brought win, per player or per team).
- Teams have arrows over the heads. WIN and LOSE, the winner's cheer and the last blow count for the whole group.
- Who is knocked out lies down, flashes and vanishes with the shadow, and is never in the way.
- Everybody starts in a free place: not inside furniture, not hidden behind it, not on a door.

**Online**
- 3 and 4 players online.
- Nicknames, over the head or by the health bar, coloured by team.
- Everybody keeps their own settings: screen shape, renderer, HUD, button icons, volumes, stereo, vibration, language. Only the frame rate, the level files, the match's rules and the music track are shared.
- A choice of connection, delay or rollback; the delay follows the real ping.
- If two PCs ever differ, the match is put together again from the host's game instead of ending. The option "If the games differ" can turn that off during a match.
- With the opponent's view hidden, the opponent's portrait and health are shown in the own view.
- The pause has the settings of the own PC; the others only read PAUSED BY and who it was.

**Characters and costumes**
- Three new playable characters with their own bodies: Quackers the duckling, Spike the dog and Toodles the cat.
- 19 costumes: Jerry 6, Tom 6, Quackers 2, Spike 2, Toodles 3.
- The TWO PLAYER page picks the character with its picture (Cross) and the costume (Square). All of them have drawn portraits for the menu and the health bar, with the expressions of the original ones.

**High-definition textures**
- Support for a texture pack for the menus, the HUD, the icons, the characters and the levels, made by an AI upscaling model from the game's own pictures. The pack is a download of its own; the option Textures goes back to the originals.
- `tools/hd/make_hd.py` makes the pack from your own disc files.
- Textures are loaded at the start, with a percentage on the screen.

**In the match**
- Emotes: the right stick opens a wheel (rejoice, dance, bored, scared); its click is the character's voice.
- A new trap: Spike's kennel. Set it with X in front of it; whoever passes is bitten. On tiptoe (R1) it is safe and shows the stars, as the other traps do.
- Combos of three blows: two quick ones, then a third at the right moment.
- A second of protection after a hit, the same for every character.
- Timers of the power-ups in use, beside the portrait.
- Health as a percentage (option).
- The power-up message can cross the screen or stand still (option).

**Menus and display**
- The launcher's settings (controllers, picture and sound, game options) are now inside the game's own OPTIONS and pause menus, in the original frame and font. Many count at once.
- MUSIC in the main menu and in the pause: listen to the 15 tracks or change the one playing.
- Button icons of PlayStation, Xbox or Nintendo Switch, or automatic from the controller. They change at once.
- The HUD can stand in the black round the picture, where there already is some.
- 4:3 is a choice of the aspect ratio. 32:9 checked with 1 to 4 players.
- The demo of the main menu no longer starts by itself (option).

### Changed
- Widescreen is always on; its option picks the shape.
- The native 3D renderer is on by default.
- The page CENTER SCREEN is gone from OPTIONS: it was for televisions, and past a point it shook the picture and could not be undone.
- The launcher has no NETPLAY button: online play is in the game's main menu.
- The attacker is no longer turned and pushed toward the opponent by the game when a person plays (no auto-aim). The computer still aims as in the original.
- Weapons and power-ups are heard in every level: the sound bank now holds the sounds of all, where the original left some silent outside their own level.
- The countdown, WIN, LOSE, DRAW and the power-up message follow the HUD size.
- A level that names a model which is not installed is left out of the book.

### Fixes: crashes and freezes
- Own levels crashed while loading with the native renderer off, or when they used Tiny Toon models that had not been imported.
- A crash on entering a room at 60 fps.
- A crash online when a rollback came in the middle of a drawing.
- A memory error at the start of 3 and 4 player matches.
- The special levels froze when they needed a character's face from a pack already freed.
- A clean installation wrote a one-track disc list: "1 track of 2", online refused, disc not extracted.

### Fixes: online
- Reloads in the middle of a match that were false alarms: the check compared memory only used for drawing or timing.
- An endless reload loop at 60 fps with a wide screen.
- The music and the voices slowed down in the character selection.
- The HUD jumped for one picture after a rollback.
- Black pictures with the opponent's view hidden.
- The save state used by online play showed "Loaded slot 1" and took a slot of the player.
- The power-up message could scroll and stand still at the same time.

### Fixes: speed
- 60 fps with 4 players, in full rooms too: far fewer render passes in Vulkan and OpenGL, and polygons beside a view are dropped early (about a third less processor work).
- A hitch of about 50 ms every 6 seconds, one of about 40 ms when compiled code was scanned again, and one when a menu or a match with the new characters opened.
- The second own level (Manor) runs at 60 fps with 4 players.
- Vulkan: video memory is no longer moved back and forth after every batch (about a fifth less waiting for the graphics card).
- Vulkan on 120, 144 and 165 Hz screens: no tearing, steady 60 fps.

### Fixes: picture
- Faces of furniture and walls were put in order by an average depth, as on the console: each pixel now has its own (cooker, tables, cupboards).
- Wrong or missing pieces of the original, in all the levels that have them: kitchen cupboards and their doors, the bin's lid, the oven door in its opening, bookcase shelves that stepped at the joints, the brown ends of the walls, the billiard room's window sill, the hole and the dark line in the hammock, the right side of the pile of clothes in the laundry.
- Doorways: the next room now meets the opening, with its sofa and furniture, floor, sky and window sills; pale and lilac lines and slits in the openings are gone.
- Windows no longer show black; lines at the garden's fence, at the edges of the floors and under the hammock are gone.
- Black strips at the sides of floors, blue strips at the edges at the end of a match.
- Rays of an explosion came back on the screen for some 20 seconds in widescreen.
- LOADING after a match showed a blue picture with a black hole for a moment.
- The opening logos had an old strip at the left with Vulkan.
- Two pictures of garbage before a match.
- The preview pictures of the level book were missing with OpenGL.
- Counters of levels 5, 10 and 15, Spike's Zs and the wake-up sign stand at their right place and follow the HUD size.
- An invisible character's shadow is hidden too.

### Fixes: the match
- Blows missed who stood very close, most of all in depth.
- The second blow of a combo passed through Jerry and Quackers.
- Thrown things flew through somebody when fast, or went to the wrong one with more than two players.
- Traps: who set one and who sprang one are now told apart, the reactions are shown whole, and the bed strikes who sprang it.
- The spring animation is complete for Tom, Spike and Toodles, with their own heads.
- The line of the level book that leads to the own levels reads L1, away from the text at its left.

### For developers
- `patches/psxrecomp-tomjerry.patch` refreshed; new `patches/recomp-ui-tomjerry.patch`.
- `docs/HIDDEN_CONTENT.md`: no weapon or power-up of the disc is unused.
