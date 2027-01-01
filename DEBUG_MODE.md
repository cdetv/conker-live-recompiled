# Debug mode

Debug mode (from 0.3.0) opens up the game for testing, exploring and messing around: a
**Debug menu**, a **console** for typed commands, every **cheat** without its code, and a few
extra choices in the settings menu.

> **It's a testing tool.** Level warps, Edit Save and some of the tools put the game in
> states the story never does. Before you experiment, copy your `userdata\saves` folder
> somewhere safe. Found a bug? Say in the report that debug mode was on (the F10 report
> notes it too).

> **Online games:** in a System Link or online game debug mode counts as off (no Debug menu,
> console, debug settings or cheats by debug mode alone) unless the host allows it. A host
> running debug mode has a **Debug** row in X Configure: None (the default), Host (only the
> host's own game) or All (every player's).

## Turning it on

- **Launcher:** the **Debug** tab, tick **Debug Mode**. It stays ticked until you untick it;
  **Play** then starts the game in debug mode.
- **Without the launcher:** start `conker.exe --debug` (for example from a shortcut whose
  target ends in `--debug`).

## What's different in debug mode

| | Key | Controller |
|---|---|---|
| Debug menu | F8 | Back + Start, then **Debug** |
| Console | `~` (the key left of 1, on any keyboard layout) | |
| Noclip on / off | Z | RB + A |
| Freecam on, from gameplay | | Back + X |
| Freecam: control the camera or Conker | G | Back + X |
| Mark (a numbered note in the log + a screenshot) | F7 | |

The controller's button pairs are the defaults: F3 > Slots > Chords changes them (in debug mode
No-clip, Free Camera and the freecam swap are listed there too).

- Every cheat is available without its code (the Debug menu's **Cheats** row).
- The settings menu (F2) gets a few extra choices, marked "(debug)": see
  [Extra settings](#extra-settings).
- The multiplayer menu shows Xbox Live and System Link again, as on the Xbox. They still
  don't work.

## The Debug menu (F8)

A small window over the game, which keeps running under it. It remembers where you put it.

- **Cheats**: the cheat menu with every cheat. **Unlock cheats** unlocks the cheat menu for
  the normal game too, as finding its code would; once unlocked the button becomes **Reset
  cheats** (locked and hidden again, every cheat off).
- **Boss rush**: **Boss Rush unlocked (this run)** unlocks the Boss Rush board (Menu Layout
  Updated, F2 > Extras) without finishing the story, until the game is closed (off at every
  start).
- **Level warp**: pick a level, then its first checkpoint, any checkpoint, or **Soak**
  (the level as the game's soak test loads it). Nothing is saved until you go back to the
  main menu; a small note on screen says so (it can be turned off under Options).
  **MainMenu** is the main menu's own pub as a place to walk: Conker starts just inside, as
  big as the menu's characters, with the camera close behind him. Quit from the pause menu to
  go back to the real main menu.
- **Cutscene viewer**: pick a level and one of its scenes and watch it. Afterwards you are
  back where you were; the story doesn't move on and nothing is saved. Hold the skip button
  to skip any scene.
- **Tools**: noclip (fly through walls and floors; nothing can kill Conker), freecam (a free
  camera while the world keeps running), wireframe (characters and objects, or the whole
  scene, drawn as lines) and timescale (the game's speed, 0 to 300 %).
- **Edit Save**: moves Game 1, 2 or 3 to the start of a chapter's part, exactly as picking it
  from the Chapters list would. A copy of the old save goes to `edit_save_backups\` first.
  Not for the save being played: go back to the main menu first. Not in Pub Crawl's pub
  either: turn Pub Crawl off (F2 Extras) and use the main menu.
- **Jukebox**: the game's sounds by name, and its music tunes. A tune from another level
  loads its music first (about 2 seconds). Tunes that can't play where you are are greyed out;
  hover one to see where it plays.
- **Rare's debug pages**: the developers' own pages printed over the picture (memory,
  performance, positions, camera, character, effects, ...). Previous / Next, or LB / RB on the
  controller. A page stays up when the menu closes.
- **Soak test**: the game's own test that visits every map in turn (about 8 seconds each),
  then the chapters, over and over. From the main menu; close the game to stop it.
- **Options**: the note after a level warp, and the old P pause (holds the last picture
  instead of freezing the game).

Also in debug mode: `warp FrontendTable` (or the cutscene viewer's FrontendTable 1) plays the
game's unused N64-style intro all the way through, then goes on to the main menu. Some parts are
missing on the Xbox disc: it has no speech, and Conker holds one pose where he had four moves.

## The console (`~`)

- **Open / close:** `~`. Esc also closes it while you type.
- **Typing:** Enter runs the line, Tab completes a command's name (Tab after a name and a
  space shows how to use it), Up / Down bring back earlier lines, Page Up / Page Down scroll.
- **Copy and paste:** drag over lines with the mouse to select them, then Ctrl+C or right
  click, Copy. Ctrl+V pastes.
- **The game keeps running** and keeps the controller; the keyboard belongs to the console.
  A left click outside the console gives the keyboard and mouse back to the game with the
  console still showing; `~` takes them back.
- **Not case sensitive** (`WARP`, `warp` and `Warp` all work). Numbers can be decimal or hex
  (`0x7A1`).
- `help` lists every command; `help <command>` shows one.

How the usage is written: `<word>` = you must give it, `[word]` = optional, `a|b` = one of
these.

### Getting around

| Command | What it does |
|---|---|
| `warp list` | Lists the levels you can warp to, by number and name. |
| `warp <level>` | Goes to the level's first checkpoint. The level is its number or the start of its name (`warp Windmill`). |
| `warp soak <level>` | Loads the level as the soak test does: progress wiped, nothing started yet. Its exits don't work. |
| `warp cp list [level]` | Lists the checkpoints, all or one level's. |
| `warp cp <number>` | Starts a new game at that checkpoint, with only the progress before it. |
| `warp scene <level> <scene>` | Starts at the level's first checkpoint and plays that cutscene; the story carries on from there. |
| `cutscene list [level]` | Lists the levels with cutscenes and their scene numbers. |
| `cutscene <level> <scene>` | Plays that scene, then brings you back where you were. Nothing is saved. |
| `cutscene seek <seconds>` | Jumps the cutscene playing to that time (`+5` / `-3`: from now). Sounds and subtitles in between are skipped (or played again going back), and the voice plays on from where it was. |
| `noclip [on\|off]` | Fly through walls and floors (left stick, A up, B or RT down; keyboard W, Space, Ctrl). Nothing can kill Conker; turning it off in the air lands him safely. Stays on across warps. Also in a multiplayer match on this PC (bots or split screen; not online). |
| `firstperson [on\|off]`, `firstperson bob on\|off` | The story from Conker's eyes (unfinished): walk, look around and aim a weapon; `bob` makes the view move with his steps (off). Cutscenes, water and vehicles show the game's own view meanwhile. |
| `freecam [on\|off]` | Photo mode's fly camera while the world keeps running. G (Back + X) swaps between the camera and Conker; Back + X also turns it on from gameplay. |
| `freecam at <x> <y> <z> <yaw> <pitch>` | Puts the freecam there, looking that way (degrees; yaw 0 = along +z, 90 = along +x). `freecam at` alone says where it is. |
| `photo on\|off`, `photo take`, `photo size <1-4>`, `photo look <0-6> [strength]`, `photo grain <0-100>`, `photo fringe <0-100>`, `photo tilt off\|[place] [width]` | Photo mode and its panel by typing: on and off, a photo, its size (1 to 4 times the picture's; saved), the colour look (0 off, 1 black and white, 2 sepia, 3 warm, 4 cool, 5 faded, 6 high contrast), film grain, colour fringing, tilt-shift (the sharp band's place and width in percent of the picture's height). |
| `mpstart <map 0-8> [bots] [minutes] [alone] [shc] [class=<k>]` | A bot match on that map with no menus, from the multiplayer menus or a match (0 Beach Dead, 1 Fortress Deux, 2 Castle von Tedistein, 3 A Bridge Too Narrow, 4 Three Towers, 5 Doon, 6 T.M.S. Spamono, 7 The Ditch, 8 The Windmill). `alone` puts every bot on the other side; `shc` puts you on the SHC side instead of the Tediz. `class=<k>` at the end: your class is the k-th (0-7) of your side's classes instead of the first (Tediz on Beach Dead: 0 Demolisher, 1 Long Ranger, 2 Sky Jockey, 3 Grunt, 4 Thermophile, 5 Sneeker). |
| `roomcode` | While you host a System Link game for the internet (`system_link_upnp = 1`): your room code to the clipboard, for friends to join with. |
| `replycode` | After joining by a room code with no answer from the host: your reply code to the clipboard (as the Join page's Copy), for the host to paste. |
| `reply <code>` | While you host: takes a friend's reply code, as pasting it in the lobby does (Ctrl+V or Paste Reply), so their join gets through your router. |
| `servers [pick <n>]` | While the Servers page is up (Online > Servers): its games as text (with each one's ping, version, region, lobby / match, favourite and played), the number of active players; `pick <n>` joins row n (0 the first) as A would. |
| `follow` | In a multiplayer match: whether the follow cam is on for each local player (after a death: waiting for A, or out of lives), whom it follows, who killed the player and how far the camera is turned and tilted. |
| `mpdetail [all\|<n>\|off\|auto]` | Detailed multiplayer characters (F2 Graphics) for this run: `all` everyone, a number one character (see `chars`), `off` nobody, `auto` as F2 says. The finer models load with a match only when it's on as the match starts. Alone, it says what is loaded and drawn. Also: `mpdetail headshot <n>` takes a character's head off the game's way (to see the look after a headshot), `mpdetail head 1` shows the original model after a headshot instead, `mpdetail helmet 0` the Tediz Thermophile's original model. |
| `netforge leave\|rules\|table\|bots\|awards\|drop all\|nothost\|<peer>` | For testing online play's safety: your game sends one of the host's orders (leave the game, the host's rules, the player list, the bots, block a player for the session) the way a modified game would. The other players' games take it only from their host and ignore it from anyone else, as they should. |
| `preset [list\|save <name>\|load <name>\|delete <name>]` | Configure Game's saved presets, in the multiplayer menus: the list with what each holds, or save, load or delete one. |
| `vote [map\|pick <0-3>\|skip\|kick <n>\|yes\|no]` | Votes in an online game: which ones the host allows, how the running one stands and the players by number; ask for one, answer it, or (the host) start a map vote. |
| `gamemode [map\|tdm\|ffa\|gg\|infection\|juggernaut] [limit <0-50>] [teamlimit <0-100>] [order normal\|reverse] [abilities on\|off] [start one\|quarter\|third\|half] [instant on\|off] [points <0-50>] [mutators off\|all\|bigheads,lowgravity,oneshot,vampire] [set normal\|snipers\|melee\|explosives\|pistols\|automatics]` | The game mode for the matches you host or play against bots: `ffa` = Free for All (no teams, everyone against everyone), `gg` = Gun Game, `tdm` = Team Deathmatch, `map` = the map's own game; `limit` = Free for All's Kill Limit (0 = Off); `order` and `abilities` = Gun Game's Weapon Order and Abilities; `start` and `instant` = Infection's first Tediz and one-hit Dagger; `points` = Juggernaut's Points to Win; `mutators` = Big Heads, Low Gravity, One Shot, Vampire; `set` = the weapon set. Alone, says which mode is set. |
| `memory` | The game's own graphics memory: free, the largest gap, blocks in use (also in F1's "what limits" and the Debug menu). |
| `standing [top\|corner]` | Free for All and Gun Game: the score line's numbers; where the line stands. |
| `awards` | The numbers behind the match awards: kills, deaths, streaks and lives of every player, and the awards once the match is over. |
| `ggstage [<player> <stage>]` | Gun Game: put a player (0-15) on a stage (1-10 = a weapon, 10 = the Dagger alone, 11 = the win), on the copy that owns that player (the host owns the bots). Alone, lists every player's stage and kills. |
| `ffaspots [list\|go <n> [heading]\|redo]` | Free for All's spawn spots on this multiplayer map (16; T.M.S. Spamono 14): lists them, puts you at one (`go 0` to `go 15`) facing the way a player who spawns there does (or the heading you give, 0-359), or works them out again. |
| `spawns [map <0-7>\|<n>\|next\|prev\|back\|turn <degrees>\|mark [note]\|marks\|list\|off]` | Steps through every spawn spot of a multiplayer map, ours for Free for All / Gun Game and the map's own, with noclip on and a panel that names each (its place, the way it faces and the way you look). `spawns turn <degrees>` looks another way there. `spawns map <n>` loads a map by itself (numbers as in `mpstart`). Arrow keys or D-pad: left / right = previous / next, down = mark as broken, up = back to it; Page Up / Page Down = another map. The marked ones are kept in `spawn_marks.txt` in the save folder. |
| `netrules [unlocks on\|off] [debug none\|host\|all]` | When you host an online game: your game's Allow MP Unlocks and Debug, as in X Configure, and which rules are in force in the game you are in. |
| `namefilter <text>` | Shows how the name filter would show a player called that: slurs and hateful words as `*`, swearing left alone. |
| `voice [mute\|unmute <n>]` | Voice chat in an online game: whether your microphone is open and to whom, the other players by number, who is talking and who is muted. `mute <n>` turns that player's voice and text off on this PC until you close the game, as F2 > Sound does. |
| `chat [list \| [all\|team] <text>]` | Text chat in an online game: the counts, the lines kept, or a line written as the box does. What you list or write here ends up in the log file. |
| `netclaim stats\|team\|death\|steal\|event\|hit\|flood\|end\|assign\|level ...` | For testing online play's safety: your game sends scores, kills, hits, objective events, the match's end or the host's map pick that no real game could send, the way a modified game would. The other players' games ignore them, and the host puts your game out of its session after a few. |
| `aimassist [on\|off\|auto]` | The multiplayer aim assist: `on` / `off` for every player, `auto` back to each player's own setting (and the host's Allow Aim Assist online). Alone, says what each local player has now and why. `aimassist keys on` / `aimassist pad off` (and so on): player 1's profile setting for keyboard and mouse / the controller, saved in the profile. |
| `hudcolour [<rrggbb>\|default\|open]` | The multiplayer HUD's colour: six hex digits, `default` for the game's blue, `open` for the HUD Colour screen. |
| `type <text>` | Types into the online Join's keypad, the server browser's name and password boxes (or the game's on-screen keyboard for a profile name) as if typed on your keyboard; `type enter` joins (keypad), is Done (name / password) or presses Create, `type esc` Cancel. |
| `pos` | Says where Conker is (x y z) and in which level (on a multiplayer map: the player's class and team, e.g. `Player-Grunt[S]`). |
| `tp <x> <y> <z>` | Puts Conker at those coordinates. A drop from there does no damage. |
| `tp <number>` | Puts Conker beside a character (numbers from `chars`). |
| `tp cam` | Puts Conker where the freecam is. |
| `spot save <name>` | Saves where Conker stands under a name (one word), per level. |
| `spot go <name>` / `spot delete <name>` / `spot list` | Goes there, removes it, lists this level's spots. |
| `pubtitle [<board> [<x> <y> <z> [size]]]` | Pub Crawl's titles in the room (boards `mp`, `options`, `chapters`, `game1`, `game2`, `game3`): lists them, or moves and sizes one for this run. |
| `pubtitle show <board>\|off` | Shows that board's title wherever Conker is, or back to showing them as he walks. |
| `chars [count]` | Lists the level's characters, nearest first: number, type, distance and energy. |

Warp and the cutscene viewer don't work in a multiplayer match, with the pause menu open, during
the first-time setup or while a level loads. No value after `on|off` switches a tool on or off.

### Conker and saves

| Command | What it does |
|---|---|
| `set energy <1-6>` | Conker's energy. |
| `set lives <0-100>` | His lives. |
| `set cash <0-1000000>` | His money. |
| `set oxygen <0-72>` | His air, in seconds. |
| `kill` | Conker dies on the spot: a life is lost and the checkpoint reloads. In a multiplayer match player 1 dies instead: the respawn countdown, then the follow cam. |
| `editSave list` | Lists the chapter words for Edit Save: `hung`, `windy`, `bat`, `barn`, `slop`, `uga`, `spooky`, `war`, `heist`. |
| `editSave <1\|2\|3> <word><number>` | Moves Game 1, 2 or 3 to that part (`editSave 1 slop2` = Sloprano part 2). A backup is made first. |

`set` works in story levels only; `kill` in story levels and multiplayer matches.

### Cheats

Every cheat as a command: `<command> [on|off]` (no value switches it). They work in the story
only, except Multiplayer unlocks.

| Command | Cheat | What it does |
|---|---|---|
| `godmode` | God mode | Energy never drops; falls and drowning don't hurt. Pits and scripted kills still reload, no life lost. |
| `reloading` | No reload | Story guns never need reloading. |
| `rosebud` | $1,000,000 | The game being played holds 1,000,000; off = the old amount back. |
| `inftail` | Infinite tail spin | Hold A to hover with the tail spinning; let go to glide down; crouch to sink faster. |
| `allchapters` | Unlock all chapters | The Chapters list shows all 62 parts; off puts the list back. |
| `infoxygen` | Infinite oxygen | Conker never runs out of air. |
| `inflives` | Infinite lives | Losing a life doesn't lower the count. |
| `mpunlocks` | Multiplayer unlocks | Potty Mouth, Flame Fire and Purple Streak available; your real profile is not changed. |
| `glass` | Glass Squirrel | One hit and Conker dies. God mode wins if both are on. |
| `bullettime` | Bullet time | Then T (or its controller chord, both sticks clicked by default) switches slow motion on and off. |
| `moonjump` | Moon Jump | A third of the gravity in the air: jumps go about 2.5 times as high and float down; falls don't hurt. |
| `superspeed` | Super Speed | Conker covers twice the distance walking, running and in the air. |
| `bighead` | Big Head | Conker's head drawn twice as big. |
| `ironboots` | Iron Boots | Conker doesn't swim: he sinks and walks on the bottom. His air still runs out. |
| `holysquirrel` | Holy Squirrel | Conker walks on water. Wins over Iron Boots when both are on. |
| `diveanywhere` | Dive Anywhere | Conker can dive in any water, also before he has learnt to dive. |
| `mouse` | Conker the Mouse | Conker at half his size, his voice higher; turns Conker the Bear off. |
| `bear` | Conker the Bear | Conker at twice his size, his voice lower; turns Conker the Mouse off. |
| `batmode` | Vampire Rat | Then B (or its controller chord, Back + Y by default) turns Conker into the bat from Count Batula and back, in any level; the bat flies with Count Batula's controls. Turning back in mid-air drops Conker from there. Conker again for cutscenes, and at once (in mid-air too) when it goes off. |
| `weaponwheel` | Weapon Selector | Then D-pad left or Tab held shows a wheel of the story's weapons: point with the right stick or the mouse, let go and Conker takes it out, in any level. `weapon <name>` picks one from the console (`weapon` alone says what is picked); `weapon model <name>` tunes a slot's spinning model. Not while the Vault suit is his outfit. |
| `mirror` | Mirror mode | The story's world flipped left to right, the sticks and the mouse turned round to match; the HUD and menus stay as they are. |
| `helium` | Helium | Every line of dialogue in the story higher, each as long as before. Nitrous goes off. |
| `nitrous` | Nitrous | Every line of dialogue in the story lower, each as long as before. Helium goes off. |
| `hangover` | Hangover | Conker hungover in every level of the story, with the game's own slow, swaying walk; not while a weapon is out or a scene plays. Jumps are the normal ones, with a hiccup; with the walk key held or by clicking the left stick, only a small hop. |

### The game and the picture

| Command | What it does |
|---|---|
| `outfit [everyday\|hunter\|soldier\|theone\|suit\|off]` | Conker drawn in that outfit (looks only): his own clothes (`default` works too), Spooky's Vampire Hunter, It's War's soldier, Heist's The One; `off` = the one the game gives him. Any outfit in any level (from the prepared game assets). `suit` puts him in the Vault suit as in the Heist's last fight (B punches, no context pads). Not saved (the Outfits menu's pick is). |
| `outfit head\|body\|legs <outfit>`, `outfit mix <head> <body> <legs>` | Conker's head, body and legs from different outfits (as the Outfits menu's Head / Body / Legs; the body takes a long coat); `story` = the chapter's for that part. Not saved. |
| `outfit hide <word>...\|none`, `outfit parts` | For the curious: leaves out the parts of his model whose name holds a word (`_PART_HEAD`, `_PART_LOWER` ...), until `outfit hide none`; `outfit parts` lists the parts of the models drawn on him. |
| `outfit unlock <outfit>\|all`, `outfit lock <outfit>\|all`, `outfit menu` | The Outfits menu's unlocks, shared by every save (one he wears in the story, or a save already past, unlocks again by itself); also an accessory's name (`gasmask`, `minershelmet`, `wolfhat`, `armyhelmet`, `cigar`, `sunglasses`, `crown`); `all` = outfits and accessories; `menu` opens the Outfits menu (O, or Back + Start's Outfits). |
| `outfit hat <hat>\|none`, `outfit acc [<accessory> on\|off]` | The Accessories page's choices, saved as the page's: the hat (`minershelmet`, `wolfhat`, `armyhelmet`, `crown`), the `cigar` (the Soldier's own while he wears that outfit), `gasmask`, `sunglasses` (`off`, `1` = The One's head, `2` = the sunglasses over his eyes). `outfit acc` alone says what is chosen and drawn. |
| `outfit glasses <x> <y> <z> [size [rx ry rz [px py pz]]]` | Tries another place for the Sunglasses accessory for this run: along his head (x sideways, y up, z forward; built in `0 -12 3`), a size, turns in degrees and the point they turn about. |
| `timescale [0-300]` | The game's speed in percent (100 = normal), in the menus too. No value swaps with the last speed. `0` freezes the game (P resumes at 100). Sound stays at normal speed. |
| `id [last]` | What is in the middle of the picture: the character (number, energy, distance), object or piece of the level, and its texture's name, which is also copied to the clipboard (name a replacement texture with it). `last` says it again. Tip: `bind <key> id`. |
| `idtool [on\|off]` | The ID Tool: a cross in the middle of the picture and a box that says what is there, all the time (also in the Debug menu's Options). |
| `wireframe [models\|all\|off]` | `models`: characters, what they hold and placed objects as lines; `all`: the whole scene as lines on black. |
| `wireframe collide\|triggers\|on` | Over the picture: the level's collision (the ground and walls you stand on and bump into, coloured by surface), its trigger zones (the invisible areas that start cutscenes, music, enemies and so on, labelled with their names), or both. `wireframe off` ends them. |
| `hud [stretched\|4:3]`, `hud area <0-100>`, `hud bubbles stretched\|4:3`, `hud pause stretched\|4:3` | The shapes on a wide picture for this run (not saved; F2 Display's HUD Shape, HUD Placement, Bubble Shape and Pause Screen keep yours): the HUD stretched or each piece in its 4:3 shape as the original (`4:3` = Correct in F2), the side pieces from the 4:3 area in the middle (0) to the screen edges (100); speech bubbles stretched or 4:3; the pause screen's frame stretched or the whole screen in 4:3. Changes a paused picture too. The `hud mp...` commands are tests (see `help hud`). |
| `ao [off\|on\|alone]`, `ao strength <0-100>`, `ao radius <10-100>` | Ambient occlusion for this run (not saved): off, on, or `alone` (only the occlusion, as grey), and its two sliders. Changes a photo-mode picture too. `ao span`, `ao luma`, `ao floor` tune the effect itself (see `help ao`). |
| `shadows depth <0-200>`, `shadows smooth on\|off` | The shadows baked into the levels (under trees, along walls) for this run (not saved): how dark they are in percent (100 = the original), and read smoothly or not. No value: says them. |
| `mblur [off\|on\|view]`, `mblur strength <0-100>` | Camera motion blur for this run (not saved): off, on, or `view` (the camera's motion as colour instead of the blur), and how long the smear is. `mblur ramp`, `mblur max`, `mblur middle` tune when it starts, its longest smear and the sharp middle (see `help mblur`). |
| `water [original\|clear\|ultra]`, `water mask [on\|off]` | Better water for this run (not saved; `ultra` = Ultra Clear), and a view that tints every water surface by its kind: blue = clear water, orange = coloured fluid, magenta = left as the game draws it. |
| `water detail half\|full`, `water depth <10-10000>\|0`, `water shore <0-100>`, `water view off\|share\|leak\|flow\|rings` | Clear water's settings for this run: the picture of the bed at half or full size; how deep the water must be before it shows most of its colour (0 = the choice's own: 600 for Clear, 1500 for Ultra Clear); the least colour anywhere in percent (default 0); and views of how much colour each spot keeps (`share`, grey; sewage, slime and juice too), where the bed is read straight (`leak`, red) or the ripples (`flow`: their slope in red / green, the current's speed in blue), or a checker of 100 world units laid on the water (`rings`: red round Conker; it should stay put on the world as the camera moves). |
| `water flow [on\|off]`, `water flow strength\|strength2\|size\|size2\|sparkle\|speed\|shade <value\|auto>` | Clear water's ripples for this run: on (fine ripples drifting along the current, with Clear and Ultra Clear) or off, and their values: the two layers' strength (percent of the game's own swirl), wave lengths (world units), sparkle (percent), speed (percent of the game's own swirl) and shade (percent lighter / darker on their slopes); `auto` = the choice's own. No value: says them. |
| `water ripples [on\|off]`, `water ripples bend\|shade\|sparkle\|fade\|speed\|size <value\|auto>` | The rings on the water for this run (F2 Ripples): on (rings round Conker and other characters as they swim, wade or jump in, and where drops land, with Clear and Ultra Clear) or off, and their values: how much they bend the bed (percent), the shade and sparkle on them (percent), how long a ring takes to die away (seconds), how fast rings spread (world units a second) and the size of every ring (percent); `auto` = the choice's own. No value: says them. |
| `water light [<0-100>]`, `water light size\|speed\|reach\|indoor <value\|auto>`, `water view light` | The light ripples on the ground under clear water for this run (F2 Light ripples): their strength in percent (0 = off), the pattern's size (world units), speed (percent), how far they reach under water (world units) and the share indoor pools get (percent); the view shows them alone, in grey. |
| `water under [on\|off]` | The water seen from below with photo mode's or the free camera under its surface, for this run: on (the default: the game's own look there) or off (better water from below too, for comparing). The `share`, `leak` and `flow` views show those spots blue. No value: says it. |
| `water fluid [on\|off]`, `water fluid depth\|least <value\|auto>` | Sewage, slime, prune juice and pools for this run: on (clearer where shallow, deep parts as the game draws them) or as the game draws them, and this level's values, as clear water's `depth` (world units) and `shore` (percent); `auto` = the level's own. No value: says them. |
| `wet [on\|off]`, `wet <0-100>`, `wet hold <0-100>\|off`, `wet flat on\|off`, `wet dark\|shine\|sharp\|time\|flatby <value\|auto>` | Wet fur for this run: on or off; a number makes everybody that wet now (percent), then they dry; `hold` keeps them so; `flat` lays wet fur flatter too; and the values: percent darker, shine (percent), how small the highlight is, seconds to dry, percent shorter fur when flat. No value: says them. |
| `lit [off\|on]`, `lit rim <0-100>`, `lit view <name>` | Per-pixel character lighting for this run (not saved), and how strong the rim light round characters is (percent, 0 = off; the view `edge` shows where it can appear). Views show one part of the lighting on characters alone: `key`, `ambient`, `blobs` (the shadows characters cast on each other), `term`, `face`; `vertex` = worked out at the corners only; `off` = the normal picture. `lit soft <ramp> [knee]` tunes how soft the edges of those shadows are (`0 0` = the original's hard edges; see `help lit`). |
| `prompts [xbox \| playstation \| switch \| generic \| keyboard \| off \| auto]` | The button pictures' set: one controller kind's buttons (or the keyboard's keys) whatever is plugged in, `off` for the game's own, `auto` for the device used last. No word says which set shows. |
| `pad3d [<name> \| auto \| off \| key <keys>]` | The context pads' letter (the B pads of the story levels; only with the context pads installed, the launcher's Files tab): a name such as `E`, `SHIFT`, `M4`, `TRIANGLE` or `BULB` shows it whatever your bind, `off` the game's own B, `auto` your bind again, `key <keys>` sets the context action's keys. No value: what they show. |
| `texpacks [<pack>\|<pack>... \| off]` | Texture packs for this run (not saved): the folders in `textures\packs` to turn on, the top one first (it wins when two packs change the same texture), or `off`. Switches while you play, with a short hitch. No value: which are on, and which folders there are. |
| `soak` | Starts the game's soak test (from the main menu; close the game to stop it). |
| `debugpage [<number>\|next\|prev\|off]` | Rare's debug pages over the picture; no value lists them. |
| `metrics [0\|1\|2\|3]` | The F1 counter: off, fps, fps with frame times and memory, or also what limits the frame rate. |
| `gamepage demo` / `gamepage close` | A test page drawn in the game's menu style (for testing; work in progress); B / Esc closes it. |
| `cheatmenu` / `cheatmenu close` | Opens or closes the cheat menu. |
| `padmenu` | Opens the Back + Start list of menus. |
| `saves list` / `saves play <n>` / `saves new` / `saves delete <n>` | Story saves: lists them, plays one, starts a New Game, or deletes one (a copy goes to `backups\` first). On the main menu only. |
| `spawn <name>` / `spawn list` / `spawn place` / `spawn clear` / `spawn menu` | Puts one of the level's own characters in front of Conker (or at `x y z`), lists them, moves the last one to Conker, takes them all away, or opens the Spawn page (also in the cheat menu). Story only; gone after a death or a level change. `spawn max <1-32>`: how many at once (8), from the next load. `spawn try <type>`: any type the level holds, at your own risk. |
| `bossrush start [<1-8>]` / `bossrush stop` / `bossrush` | The boss rush: the eight bosses back to back with Conker's health carried over, from boss 1 (or the one you name); nothing is saved, and a death ends it. `stop` goes back to the main menu; no word says where it stands. |
| `setup` / `setup again` | The first-time setup: `setup` opens its page now; `setup again` runs it at the next start (as the launcher's Set Up Wizard box). `setup apply updated\|original` sets a preset's settings, `setup state` says where it stands. |

### Sounds

| Command | What it does |
|---|---|
| `cue <number>` | Plays one of the game's sounds (1 to `0xDD9`). The Debug menu's Jukebox lists them by name. |
| `tune list [part of a name]` | Lists the game's music tunes with their numbers. |
| `tune <number\|name>` | Plays a tune in place of the music playing (a tune from another level loads its music first). One that can't play where you are says where it plays. |
| `tune stop` | Brings the replaced music back. |
| `processing [standard\|full\|swap]` | How the sound is made: Standard (as before) or Full DSP (the console's own sound effects); swap = the other one. Switches at once and is remembered. No value: which one plays. |
| `output [stereo\|headphones\|surround\|mono]` | Where the sound goes: stereo, headphones (Full DSP without the speaker crosstalk), 5.1 surround (Full DSP; from the next start) or mono (both sides the same). Remembered. No value: which one is set. |
| `subwoofer [on\|off\|<dB>]` | The game's subwoofer channel, cut to bass, mixed into both sides (F2 Sound's "Subwoofer channel", for stereo speakers with a subwoofer or more bass in headphones). On / off is remembered; a number from -30 to 12 is its level in dB for this run (default +4) and turns it on. 5.1 surround plays the subwoofer on its own channel. No value: whether it plays. |
| `speakertest [left\|right\|both\|fl\|c\|fr\|bl\|br\|sub\|all\|off]` | The game's cash register on one speaker, or `all` of them in turn, the game's sound faded out meanwhile (as F2 Sound's speaker test). No value: what plays. |
| `reverb [off\|auto\|<0-25>\|<name>]` | Enhanced room reverb: `auto` turns it on (each level's room sound, and under water whenever Conker is), `off` turns it off; both are remembered. A preset's number or name (`cave`, `stone room`, `sewer pipe`, `underwater`, `none` ...) plays everywhere until `auto` or `off`. No value: what plays and why. |

### Scripts, screenshots and marks

| Command | What it does |
|---|---|
| `exec <file>` | Runs a script: a text file of console commands (a full path, or a file in your save folder; `.txt` may be left out), one line at a time. `wait`, `waitload` and `shot` wait until they are done; the first error stops it. Lines starting with `#` or `;` are comments. |
| `exec` / `exec stop` | Which script runs, at which line / stops it. |
| `wait <seconds>` | In a script: waits that long (0.5 works). |
| `waitload [most seconds]` | In a script: waits until a level has loaded (a load starting within 10 s, then finished; at most 120 s unless you say). |
| `pad <press> ...` | Presses buttons on the game's controller: `a`, `a:100` (held 100 ms), `lup:2000` (left stick up for 2 s), `lt+rt:500` (together), `&rt:300` (on top of one still held), `p2-start` (controller 2). Buttons: up down left right start back lthumb rthumb a b x y black white lt rt; sticks lleft lright lup ldown rleft rright rup rdown. |
| `key <name> [ms \| down \| up]` | A key as if typed, also when the game window is not in front: `key g` (150 ms), `key ctrl 1300`, `key w down` ... `key w up`. Key names as in settings.ini. The game's keys only, not the window's own (F1, F2, ...); needs "Use keyboard and mouse". |
| `key <key>[:ms] ...` | Presses keys of the keyboard and mouse as if held, all at once: `mouse1` (150 ms), `ctrl:1500` (held 1.5 s), `mouse2:2500`. Key names as in settings.ini (`mouse1`, `ctrl`, `space`, `q`, `f5` ...). |
| `wheel <notches>` | Mouse wheel notches as if turned (+ up, - down): the multiplayer Next / Previous weapon, the Unlocked Camera's zoom and any key bound to the wheel. |
| `menulist <row> [a]` | The multiplayer list on screen (the menus, the pause menu, the respawn points after a death) moves to that row (counted from 0), and with `a` presses A on it, as the mouse would. |
| `shot [name]` | Saves the picture as you see it, without the console or any menu, as `shots\<name>.png` in your save folder (no name: the date and time). |
| `mark [note]` | Writes a numbered `[MARK]` line in the log with where you are, and saves a screenshot. The **F7** key does the same: press it the moment something looks wrong, then send the log and the picture. |
| `waitscene [most seconds]` | In a script: waits until the cutscene playing has ended (with none playing, one starting within 10 s; at most 600 s unless you say). |
| `state` | Where the game is: level, checkpoint, the furthest story part, Conker's place, the cutscene playing, what he is doing, the weapon out and what B does where he stands (by name), vehicle, camera, frame rate, loading, timescale, noclip, freecam / photo mode, cheats on. |
| `echo <text>` | Prints the text (notes in a script). |

### Story flags, logs and memory

| Command | What it does |
|---|---|
| `flag list [text\|on\|off]` | The story's flags (the game's 238 tasks, as a save names them), each on or off; `text` keeps the names holding it. |
| `flag <name> on\|off` | Marks one done or not. The level sees it from its next load (a warp, or a death's reload). Try a story state without a save made for it; back up your saves first. |
| `task` | The level scripts loaded now (the game's tasks): id, name, running / waiting / done. |
| `task <id\|name> [code [0-6\|+offset] [lines]]` | One script: its variables, and its bytecode from an event or offset. Reads only. |
| `log list` / `log <name> on\|off` | Switches a log on or off while the game runs (`audio`, `char`, `skip`, `volume`, `dof` ...; the list says what each prints). The lines go to the game's log. |
| `peek <address> [bytes \| type [count]]` | Reads the game's memory (hex address; types u8 u16 u32 s8 s16 s32 f32; `[0x008470DC]+0x3E0` reads the pointer there first). |
| `poke <address> <value> [type]` | Writes it. Easy to crash the game with: for people who know what the address is. |
| `watch <address>` / `watch off` | Logs which game code changes a value (`[WATCH]` lines). One at a time; slows the game while on. A watch on the heap is switched off when a level loads (it would break the load). |

```
# warp to the windmill, skip its scene, walk, take a picture
warp cp 10
waitload
pad lt:4000
wait 4
pad lup:2000
wait 2.5
shot windmill_walk
```

**Commands from other programs:** in debug mode the game also listens on the named pipe
`\\.\pipe\conker-console` (this PC only). A program writes a command line and reads back
what the console printed, then a line `= ok` or `= error`. Handy for macro tools. If two games
run in debug mode, the second one's log names its own pipe.

### Key binds and autoexec

| Command | What it does |
|---|---|
| `bind <key> <command>` | That key runs the command (`bind f5 warp Windmill`, `bind f6 noclip`). Key names are the F3 menu's. Saved in `settings.ini`. |
| `bind list` | Lists the bound keys. |
| `bind reset` | Removes every bind. |
| `unbind <key>` / `unbind all` | Removes one bind, or all. |

Binds work in debug mode whenever no menu is taking the keys.

**`autoexec.txt`:** put a file with this name in your save folder (`userdata`), one command per
line. It runs once, 2 seconds after the main menu first appears. Lines starting with `#` or
`;` are comments.

```
# my test setup
godmode on
bind f5 warp cp 193
metrics 1
```

### The console itself

| Command | What it does |
|---|---|
| `help [command]` | Lists every command, or shows one. |
| `clear` | Empties the console. |
| `con_out [simple\|detailed\|full]` | What the console shows: only command replies, also the game's tagged log lines, or the whole log. |

## The launcher's Debug tab

- **Debug Mode**: on, **Play** starts the game in debug mode (remembered).
- **Edit Save**: pick a game (1, 2 or 3), a chapter and a part, then **Edit Save**. The save
  then starts at the beginning of that part, as the Chapters list would start it. It asks
  first, and doesn't work while the game is running. The same as the Debug menu's Edit Save.
- **Automatic save backups**: the last five states of each save, which the game keeps by
  itself (with or without debug mode). **Restore** puts the chosen one back; it asks first,
  copies the save as it is now to `backups\`, and doesn't work while the game is running.

## Extra settings

In debug mode the settings menu (F2) also offers:

- **Render scale** up to 10x (normally up to 4x).
- **Frame rate** uncapped (normally up to 240).
- **Keep speed in slowdowns** (Display, at 30 fps; on by default): untick it to bring back
  the original game's speed-up when it slows down.
- **HDR: "On, HUD mask in red"** (Display): HDR as On, with everything kept at normal
  brightness (the HUD, speech bubbles, menus, the pause screen) tinted red, so you can see
  what gets the bright highlights and what doesn't. `RECOMP_HDR=mask` shows it on an SDR
  monitor too.
- **Physics at 30 Hz** (Fixes; on by default): above 30 fps, tails, ragdolls and cloth move
  at the original 30 Hz.
- **Tail-shaped ring** (Fixes, under Cutscenes): the hold-to-skip ring drawn as Conker's
  curled-up tail.
- **Sound**: a **Solo** box per sound channel; **Mix** (how Standard processing mixes to
  stereo, with two more speaker mixes for testing) and **3D sound (HRTF)**, which only matter
  with Processing set to Standard.
- **Challenge** (Extras): **Hard** (an enemy's hit costs twice the chocolate) and **No Chocolate** (none
  anywhere), for the story. They only work in debug mode.
- **F1** at level 2 also shows memory and video card use.
