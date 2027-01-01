<p align="center">
  <img src="images/logo.png" alt="Conker: Live & Recompiled" width="640">
</p>

<h1 align="center">Conker: Live & Recompiled</h1>

<p align="center">
  A native PC version of <i>Conker: Live & Reloaded</i> (Xbox, 2005) for Windows and Linux,<br>
  made by recompiling the original game's code. Higher resolutions, up to 240 fps,<br>
  keyboard and mouse, button prompts for your controller, online multiplayer with<br>
  new game modes and a new map, an unlocked camera, photo mode and more.<br>
  Also runs on the Steam Deck.
</p>

<p align="center">
  <a href="../../releases/latest"><b>⬇ Download the latest release</b></a>
</p>

> **No game files are included.** You need your own copy of *Conker: Live &
> Reloaded*: the original Xbox disc (PAL or USA) or the Xbox Store version.
> The launcher imports it from your disc image or the installed Store copy.

<p align="center">
  <img src="images/hero.png" alt="Conker: Live & Recompiled in game">
</p>

---

## What is this?

*Conker: Live & Reloaded* was never released natively on PC. This project translates
("statically recompiles") the game's original Xbox program into C, which is
then built as a normal Windows or Linux program. It is **not an emulator**:
the game's own logic runs natively, while a small runtime stands in for the
Xbox's operating system, graphics chip (now Direct3D 11; on Linux through
DXVK on Vulkan), sound chip and controllers.

The whole single-player story plays from start to finish, multiplayer works
online, on a home network and against bots, and saving and loading work. It
was checked frame by frame against the real game running in xemu, and on top
of that comes a long list of PC upgrades.

### Made with AI tools

This port was made with the help of AI coding tools (such as Anthropic's
Claude Code). Most of the code was written by AI under the author's
direction; changes were tested by playing the game and by comparing it with
the real game running in xemu and various gameplay footage from Xbox, Xbox
360, and Xbox One.

## Getting started

1. Download the latest `conker-live-recompiled-<version>.zip` from
   [Releases](../../releases/latest) and unzip it anywhere (not inside
   `C:\Program Files`).
2. Start **`conker-launcher.exe`**. Windows may say *"Windows protected your
   PC"* because the programs aren't signed: click **More info → Run anyway**.
3. On the **Files** tab click **Import Files** and pick your game: a disc
   image (`.iso`, Redump or XISO), the disc's `default.xbe`, or a `.zip`,
   `.7z` or `.rar` holding either. The launcher checks it is the PAL or USA
   release and copies it in (about 4.5 GB).
   Got the **Xbox Store version**? Install it from the Xbox app; the launcher
   finds it by itself: click **Import Xbox Store version**.
4. Click **Play**.

The launcher also asks once whether you want the [context pads](#button-prompts-and-context-pads),
an extra download.

Playing through Steam? **Add to Steam** on the **Files** tab adds the launcher
to your Steam library as a non-Steam game, with artwork from
[SteamGridDB](https://www.steamgriddb.com/) (Steam closes for a moment if it
is open, then starts again).

On Linux or a Steam Deck, see [Linux and Steam Deck](#linux-and-steam-deck) below.

<p align="center">
  <img src="images/launcher-files.png" alt="The launcher's Files tab"><br>
  <i>The launcher's Files tab</i>
</p>

## Linux and Steam Deck

The game runs **natively on Linux and the Steam Deck**: no Wine or Proton
needed. It was tested on a Steam Deck LCD, in Desktop Mode and Gaming Mode.
Other Linux PCs should work the same way: tell us how it goes in an
[issue](../../issues).

There are two Linux downloads on the [Releases](../../releases/latest) page,
with the same game and launcher:

- **`conker-lr-recomp-linux-x64.AppImage`**: one file to start, the easiest
  way.
- `conker-lr-recomp-linux-x64-<version>.tar.gz`: a folder to unpack, like
  the Windows zip.

**What you need**: a 64-bit Linux PC or a Steam Deck with a Vulkan graphics
driver new enough for the included DXVK: Mesa 24.3 or newer for AMD (the
Steam Deck's SteamOS 3.7 has it), Mesa 25.1 or newer for Intel, or NVIDIA's
driver 575 or newer. Ubuntu 22.04 or newer, Debian 12 or newer, and current
Fedora, Arch and SteamOS are new enough otherwise. The AppImage also needs
FUSE (the `fuse3` package; most desktops and SteamOS have it). The online
**Servers** list and **Quick Match** use the system's own libcurl, which nearly
every desktop has.

**Setting it up** (on a Steam Deck in Desktop Mode: Steam button → Power →
Switch to Desktop):

1. Download `conker-lr-recomp-linux-x64.AppImage` into a folder you can
   write to, for example `~/Games` (the internal drive or a microSD card),
   and copy your disc image onto the PC or Deck.
2. Make it executable: right-click it → **Properties** → tick **Allow
   executing file as program** (or **Is executable**), or in a terminal:
   `chmod +x conker-lr-recomp-linux-x64.AppImage`.
3. Double-click it: the launcher opens. A folder `conker-lr-recomp-data`
   appears next to the file; it holds the imported game, your saves,
   settings, photos and logs.
4. On the **Files** tab click **Import Files** and pick your game, as on
   Windows (the Xbox Store version installs only on Windows: import it there
   and copy the whole folder over). Then click **Play**.
5. **Add to Steam** on the **Files** tab adds it to your Steam library as a
   non-Steam game, natively (no Proton), with its artwork from SteamGridDB
   (Steam closes for a moment, then starts again). From then on it starts
   from your Steam library like any game, in Gaming Mode too: the launcher
   first, then **Play**. **Back + Start → Close Game** takes you back to
   Steam.

The tarball works the same way: unpack it anywhere you can write to (`tar
xzf conker-lr-recomp-linux-x64-<version>.tar.gz`) and start
**`conker-launcher`** in its folder; it keeps the game and your files in that
folder (`userdata`). If the folder can't be written to, both downloads use
`~/.local/share/conker-lr-recomp` instead.

**Updates**: the launcher's **Update** replaces the `.AppImage` file itself
(or the tarball's folder) and keeps its name, so the Steam shortcut still
finds it.

**Moving over from the Proton version**: start the native version once and
import your game, then close it. Copy `saves`, `TitleData` and
`settings.ini` from the `userdata` folder next to the old `conker.exe` into
the new `userdata` folder (the AppImage's is `conker-lr-recomp-data/userdata`;
replace what is there). Run **Precompile Shaders** again: the native version
makes its own. **Add to Steam** asks whether to replace the old Proton
shortcut.

<details><summary>Or play the Windows version through Proton</summary>

The Windows download also runs on Linux and the Steam Deck through Steam's
**Proton 11**. Other ways of running Windows programs (Wine, Lutris, Bottles)
haven't been tested.

1. Unpack `conker-live-recompiled-<version>.zip` into a folder of its own,
   for example `~/Games/Conker` (the internal drive or a microSD card), and
   copy your disc image onto the Deck.
2. **Add it to Steam**: in that folder, double-click **`add-to-steam.sh`** and
   choose **Execute** (or press **F4** in the file manager for a terminal and
   type `bash add-to-steam.sh`). It closes Steam, adds `conker-launcher.exe`
   as *Conker: Live & Recompiled* with **Proton 11.0** forced and its artwork
   from SteamGridDB, then starts Steam again. Running it again updates the
   same entry; after moving the folder, run it from the new place.
   <details><summary>Or add it by hand</summary>

   In Steam: **Games → Add a Non-Steam Game to My Library → Browse**, set the
   file type to **All Files**, pick **`conker-launcher.exe`** in that folder
   and click **Add Selected Programs**. Then right-click it in your library →
   **Properties → Compatibility**: tick **Force the use of a specific Steam
   Play compatibility tool** and choose **Proton 11.0**.
   </details>
3. Start it from Steam and import your game on the **Files** tab, as on
   Windows. In the file browser your home folder is `Z:` → `home` → your user
   name (`deck` on a Steam Deck), and a Deck's microSD card is `D:`. The Xbox
   Store version installs only on Windows: import it there and copy the whole
   folder over.
4. Click **Play**. From now on it starts from your Steam library like any
   game, in Gaming Mode too: the launcher first, then **Play**. **Back +
   Start → Close Game** takes you back to Steam.

To go straight into the game, add `conker.exe` by hand (with Proton 11.0
too); the launcher is still there for settings, Precompile Shaders and
updates.

</details>

**On the Steam Deck:**

- The first start picks the **Medium** quality preset at **60 fps**. For a
  longer battery life set Steam's **Framerate Limit** (Performance menu): at
  40 the Deck's chip uses about half the power it does at 60. Or choose
  **30 fps** in F2 → Display: in busy scenes it uses about a quarter less
  power.
- Run **Precompile Shaders** once (launcher, Files tab; about 8 minutes).
  Without it the first minute or so stutters while the shaders are made;
  after it, only the very first walk into the main menu stutters for a few
  seconds.
- The Deck's controls work as an Xbox controller with Steam's default
  layout, and touch works in the launcher and the game's menus. **Back +
  Start** (the ⧉ and ☰ buttons) opens a menu with settings, controls, photo
  mode, **Report Bug** and **Close Game**; **Back + LB** opens the F2
  settings menu; **Steam + X** shows Steam's keyboard.
- The right trackpad is a mouse only while the Steam button is held; the
  **Gamepad with Mouse Trackpad** layout (the shortcut's controller
  settings) makes it one all the time.
- **Gyro aiming** with a PlayStation controller: in the shortcut's
  **Properties → Controller** choose **Disable Steam Input**.
- In Desktop Mode Steam's keyboard opens *behind* a full-screen game: set F2
  → Display → **Display mode** to **Windowed** before typing a bug report.
  Gaming Mode is fine.

Saves, settings, photos and logs are in the `userdata` folder above (Steam
doesn't back them up). Something wrong? **Back + Start → Report Bug** makes
the same `.zip` as on Windows, with the Linux details included.

## Multiplayer

Play the game's multiplayer with friends **online** or on your **home
network** (System Link), up to 16 players, with bots filling the empty
places. Windows PCs, Linux PCs and Steam Decks play together. Split screen
and matches against bots (Dumbots) work too.

**Joining a public game**: on the main menu pick **Multiplayer**, then
**Online**. **Quick Match** joins one right away: the fullest game with a
good ping. **Servers** lists them all, with their map, game mode, players,
ping, version, status, region, bots and password. LT / RT (Page Up / Page
Down) sorts the list, X (**Filters**) hides full, empty, password or
other-version games, and LB (F) stars a favourite.

**Joining a friend**: pick **Online** → **Join**. Games on your own network
are listed: pick one. For a game over the internet press **X** (**Enter
Code**), type or paste (Ctrl+V) the host's room code, then **Join**. You can
join a match that is already running: you take the place of a bot.

**Hosting**: pick **Online** → **Host**, then the map. **X Configure Game**
sets up the match:

- **Server**: **Public** lists your game on the Servers page (off until you
  turn it on), with a **Server Name** and a **Password** if you want one.
  **Max# Players** (2-16) says how many take part, and the empty places are
  filled with bots (choose them yourself on the **Dumbots** page).
- **Map**: the **Gamemode** and the match's rules.
- **Presets**: save the whole setup under a name and load it again later (up
  to 16; never your password).

The player list shows your **room code** at its top left: click **Copy** (or
press LB or Ctrl+C) and send it to your friends. The pause menu has **Copy
Room Code** too.

**Changing the map or the rules in the middle of a match?** The host's pause
menu has **Quit to Lobby**: the match ends for everyone, and after the results
all players are back in the lobby together. **Quit to Menu** leaves the game.

Everyone needs the same version of the game. The first time you host or join
on Windows, Windows asks whether the game may use the network: choose
**Allow** (private networks are enough at home). Or click **Allow LAN play in
Windows' firewall** on the launcher's **Settings** tab beforehand.

**If nobody can join** (or no room code comes):

- Turn off any VPN while hosting or joining: it sends the game's traffic
  through the VPN's own servers, which usually turn the other player away.
- The host's game asks the router to open its port by itself (UPnP or
  NAT-PMP). If the router doesn't answer, the room code still shows, with an
  orange line under the player list: *"Your router did not open the port by
  itself"*. Then use a **reply code**, no router settings needed: the friend
  enters the room code as usual, and after a few seconds with no answer their
  Join page shows a **Reply code** at the top. They copy it (**Copy**, LB or
  Ctrl+C) and send it to the host, who clicks **Paste Reply** in the player
  list (or presses RB or Ctrl+V): the friend joins by themselves.
- *"No room code: this connection cannot host online"*: the internet
  provider shares one address between many customers (most mobile hotspots
  do too). Let someone else host, or use Tailscale or ZeroTier (below).
- Or forward **UDP port 3074** to the host's PC in the router's settings.
- **Tailscale** or **ZeroTier**: everyone installs it and joins the same
  network; friends then type the host's Tailscale or ZeroTier address in the
  Join box (for example `100.101.102.103:3074`).

The games talk to each other directly. Two other servers help them: a public
STUN server (Cloudflare's) tells a game its own internet address, and this
project's own server (`api.berri.live`) holds the list of public games. Your
game asks it when you open **Servers** or **Quick Match**, and a host's game
tells it about a **Public** game while that is open: the room code and what
the list shows. The list never shows anyone's address; a player who joins a
game learns the host's, as with any room code. In a Public game the players who
join don't get each other's: everything goes through the host. The original
Xbox Live service is long gone: online play here works without it.

**When the host of a Public game leaves**, a player with **Take Over as Host**
on (F2 → Display, or **Options** → **Multiplayer** in the multiplayer menu; off by
default) takes the match over, and it goes on. The game picks one such player
ahead of time: that player's internet address goes to the others in the match,
and theirs to that player, as with a host. If nobody has it on, a match with two
or more players left ends. Afterwards the game is no longer in the Servers list.

**Streaming?** A room code holds the host's address. **Streamer mode** (F2 →
Display, off by default) shows room codes and server passwords as stars on
screen, and with **Hide Server Name** the server's name too; Copy and Paste
still use the real code.

### The Windmill

The first new map: the story's Windmill, rebuilt for 2 to 16 players, with
water to swim and dive in (crouch to go down, jump to come up). In the map
list press **right**, or click **Original >**, to get to it. It plays **Team
Deathmatch**, **Free for All**, **Gun Game**, **Infection** and
**Juggernaut**, online, over System Link and against bots. The original maps
are unchanged.

### New game modes

Four new modes, in **X Configure Game** → **Map** → **Gamemode**, online and
against bots, on every map:

- **Free for All**: no teams, everyone against everyone. The first to the
  **Kill Limit** wins, or whoever has the most kills when the time is up; a
  tie for the lead is fought out, the last one standing wins. A suicide or a
  fall costs a kill. With Number of Lives on, the last player left wins.
- **Gun Game**: everyone starts with the same weapon, and every kill gives
  you the next one: Bazooka, Hogster, Strayfur, Sturm 21, Sinurator, DP 500,
  Krotch 45, Widowmaker, Sabre, then the Dagger alone. The first to get a kill
  with all of them wins. The Dagger is always with you: it kills with one hit
  and sends its victim back a weapon. Killing yourself, or changing class
  while alive, costs you one too. Key **1** takes out the current weapon and
  key **2** the Dagger. **Weapon Order** (Normal or Reverse) and **Abilities**
  (the Med Gun and the Hacker for every class) are yours to set.
- **Infection**: everyone starts as the SHC. After ten seconds some players
  turn into Tediz, with only the Dagger but 15 % faster, and every SHC who
  dies joins them. The SHC win if anyone survives until the time runs out, the
  Tediz if nobody does. **Infected at Start** (one player up to half of them)
  and **Instant Infection** (their Dagger kills with one hit) are yours to
  set. You can change class only in the first ten seconds.
- **Juggernaut**: one player gets the Strayfur, the Bazooka, the Hogster and
  the Dagger, and three times the health, which comes back slowly when nobody
  hits them. Whoever kills the Juggernaut takes their place. A kill as the
  Juggernaut is worth 1 point, killing the Juggernaut 2; the first to the
  **Points to Win** wins. The other players are on the same side.

In all four, doors open for everybody, the force fields are down and the
automatic turrets hold their fire. In Free for All and Gun Game you appear
away from the other players, and the results screen shows the winner. Infection
and Juggernaut have no vehicles and no mounted guns.

### More rules for your matches

All in **X Configure Game** → **Map**, online and against bots:

- **Kill Limit** for Team Deathmatch (5 to 100): the first team to get that
  many kills wins. The scoreboards show each team's kills.
- **Weapon Set**, for Free for All and Team Deathmatch: everyone gets only
  **Snipers**, **Melee**, **Explosives**, **Pistols** or **Automatics**,
  whatever their class.
- **Friendly Fire** (on, as in the original): off, teammates can't hurt each
  other.
- **Timer**: 5 to 60 minutes in steps of 5.
- **Mutators**, in every mode, alone or together: **Big Heads**, **Low
  Gravity** (higher jumps, no fall damage), **One Shot** (every enemy hit
  kills) and **Vampire** (a kill gives you some health back).

### Text chat

In System Link and online games, press **U** to write to the others, in the
lobby too; in a match **Enter** works as well. **Tab** switches between
everyone and your team. Keyboard only. The lines show for ten seconds above
the radar. Names and words go through the **Name filter**, and a mute covers a
player's voice and text. **F2 → Sound → Text chat** turns it off. Messages
can't be faked, but they aren't encrypted.

### Votes

The host can let the players decide (**X Configure Game** → **Server**, all
three off by default): **Map Vote** picks the next map after a match, **Vote
Skip** ends the one you are on as a draw, and **Vote Kick** puts a player out
for 10 minutes (never the host). Ask for a skip or a kick in the pause menu's
**Quick Options**. More than half of the players have to agree, at least two.
Answer with **9** (yes) or **0** (no), or hold **LB** and press the D-pad left
(yes) or right (no).

### Voice chat

In System Link and online games, hold **T** to talk to your team or **Y** to
talk to everyone. On a controller hold RB for your team, or tap it and then
hold it for everyone. In the lobby everyone hears you; in Free for All and
Gun Game only the players near you do. In split screen player one talks.

Only what you say while you hold the key is sent (or between two presses with
**Toggle**), and the microphone is in use only in an online lobby or match. A
small letter beside the radar shows when you are talking: T (team), W
(everyone) or P (the players near you). The names of the others who talk show
above the radar. **F2 → Sound → Voice chat** has push to talk or toggle, the
microphone and its volume, the voices' volume, a mute for each player and the
off switch.

### What's new compared to the Xbox's multiplayer

- **Bots online**: the host's bots fill the empty places, and a player who
  joins takes a bot's place. When the host leaves a match of three or more,
  the match goes on: another player's game takes over, bots, game mode and
  rules included. (In a Public game only a player with **Take Over as Host**
  on.)
- **The host's rules** (X Configure Game → Server): **Allow Aim Assist**,
  **Allow MP Unlocks** (the Multiplayer unlocks cheat counts in System Link
  and online games only when the host allows it) and, for a host in debug
  mode, **Debug** (None, Host or All).
- **Scoreboard**: hold **Tab** (Back on a controller) to see it while you
  play. It shows the game mode and what you have to do, and so does the pause
  menu's.
- **Match awards**: most kills, best streak, longest life and most deaths on
  the results screen, and **Double kill** to **Unstoppable** in the kill list.
- **Score line** in Free for All, Gun Game and Juggernaut: your place and your
  kills, weapon or points at the bottom right, and a word when you take or lose
  the lead (F2 → Display → HUD).
- **Auto Balance** (X Configure Game → Server, off by default): new players
  go to the smaller team, and teams that end up two or more apart are evened
  out when someone respawns, bots first.
- **Unlocks earned by play**, as on the original Xbox Live: each profile
  counts its kills of other players (not bots) in System Link and online
  games: **Flame Fire** at 1,500, **Purple Streak** at 3,000.
- **Safe online games**: room codes and passwords keep strangers out (unless
  you make your game Public); only the host can
  change the map, the rules or the player list, and the host's kick works;
  fake games and fake players are kept out; the host checks the scores and
  kills each player's game reports.
- **X Configure Game**: one set of settings for every map; **Gamemode**
  (**Map**, the map's own game, **Team Deathmatch** or one of the [new
  modes](#new-game-modes)); **Swap After Victory**; Max# Players can be changed again after the
  map pick.
- **Who got you**: while you wait to respawn, a line at the bottom says who
  killed you, with a picture of the weapon.
- **Follow cam**: after a death, once the respawn countdown ends, the
  camera follows a living teammate (RB / LB or the arrow keys for the next
  one; the mouse or the right stick turns it) until you press A (Space, a
  click) for the respawn points or Y (C) to change class. Alone on your team,
  it follows whoever killed you. Out of lives online, it follows the players
  still in the match.
- **Menus**: **Profile** and **Options** in the multiplayer Welcome menu,
  **Quick Options** in the pause menu (Invert Aim, Aim Sensitivity, Aim
  Assist, Kill List Size, Name Tag Size, Vibration, All Options). **Aim
  assist** on or off for each profile, apart for keyboard and mouse and the
  controller.
- **Keyboard and mouse**: keys **1-5** pick your class's weapons and tools,
  the **mouse wheel** steps through them, **G** throws a grenade (hold G for
  the grenade wheel), and the Long Ranger goes prone or kneels on **C** (or
  by holding crouch). Prompts show your keys instead of the controller's
  buttons, and the **Mule 52** flies like the Steed: the mouse holds its nose
  up or down. The mouse works in every multiplayer menu, split screen's class
  select included.
- **HUD Colour** (Options → Multiplayer, or F2 → Display → HUD): your own
  colour for the multiplayer HUD in place of the game's blue, from ten presets
  or a colour picker.
- **Looks**: **Detailed multiplayer characters** (the finer models of the
  class select screen; F2 → Graphics, on by default), **Distant players:
  animate every frame** (the Xbox posed far players only every 2nd to 8th
  frame), **Kill List Size**, **Name Tag Size**, **Hide HUD in multiplayer**
  and **Hide Crosshair** (F2 → Display → HUD), the
  pause menu's scoreboard in its shape on a wide screen, and a **Name
  filter** (on by default) that shows offensive player names as stars.
- **Split screen at your frame rate** (20 fps on the Xbox).
- **Precompile Shaders** prepares the multiplayer maps too.

---

## What's new compared to the Xbox

### Picture

| | Xbox | Live & Recompiled |
|---|---|---|
| Quality preset | — | **Low, Medium, High or Ultra** sets the main picture options in one go; a weaker PC starts on Low |
| Resolution | 640×480 | Any resolution and shape (16:9, 21:9, 4:3, ...); by default your monitor's size, up to 1440p (or native, e.g. 4K) |
| Render scale | — | 0.5x–4x (10x in debug mode): supersampling above 1x, FSR 1 upscaling below; **Automatic resolution** lowers it by itself when your graphics card can't keep up |
| Frame rate | 30 fps | **30, 60, 90, 120, 144, 165 or 240 fps**, or the highest of them your monitor can show, with the game running at its correct speed (30 fps as the original) |
| VSync | — | On, off, or G-Sync / FreeSync (VRR) |
| Display mode | — | Windowed (its size and place remembered), borderless or exclusive full screen at your monitor's refresh rate |
| Texture filtering | Original | Original, or anisotropic up to 16x |
| Character shadows | Original | Up to 16x sharper, with adjustable softness |
| World shadows | Blocky edges | Smooth, also when a lamp swings; **World shadow depth** makes them lighter or darker |
| Character lighting | Worked out at the model's corners: light edges crawl along tails and arms | **Per pixel**: smooth light and shade, and soft edges on the shadows characters cast on each other |
| Rim light | — | A thin line of light round characters when the light is behind them, adjustable |
| Wet fur | — | Characters who swam come out of the water darker and shiny, and dry in about 8 seconds |
| Ambient occlusion | — | Creases and corners in the scenery shaded, adjustable |
| Motion blur | — | Camera motion blur on quick turns, adjustable (off by default) |
| HDR | — | **HDR10** where Windows HDR is on: the sun, lamps and glints brighter than white, the HUD and menus at your paper white |
| Anti-aliasing | — | FXAA or SMAA |
| Sharpening | — | AMD FidelityFX CAS, adjustable |
| Text and buttons | Original | **Sharper**: the game's letters and button pictures cleaned up on your PC from your own game files (on by default) |
| Character & foliage detail | Grass, fur and distant characters thin out or vanish | **Extended**: full detail at any distance (grass and flowers, characters, fur and ambient particles (experimental) can each be turned on or off), and distant characters keep their full model twice as far; **Original** as on the Xbox; **Low** for a weaker PC |
| Cutscene blur (depth of field) | Original | Off, original, updated or cinematic |
| Glow | Always on | Adjustable 0–100 % |
| Water | Original | **Clear** or **Ultra Clear**: you see the bed through shallow water (deep water keeps its colour), and sewage, slime and prune juice get clearer too; rivers, lakes and the sea ripple along their current, and rings spread round anyone swimming, wading or splashing, and where drops land; **Light ripples** move on the ground under clear water |
| Fog | Always on | Distance fog and the murky underwater fog can each be turned off for a clear view |
| Haze | Always on | Can be turned off for a clear view (e.g. the green gas in some levels) |
| Vignette | Always on | Can be turned off |
| Screen drops | Always on | Water and blood drops on the screen can be turned off |
| Screen shake | Always on | Adjustable 0–100 % |
| Picture adjustments | — | Gamma, contrast, saturation, black level |
| Film grain, colour fringing | — | Both adjustable (off by default) |
| Colour-blind filter | — | For protanopia, deuteranopia or tritanopia, with adjustable strength |
| Retro look | — | Scanlines or CRT effect, adjustable, or the **N64** look: its big pixels and fewer colours |
| HUD | 4:3 | **Widescreen HUD**: the HUD and speech bubbles keep their correct 4:3 shape on a wide screen (or stretched, if you prefer), the side pieces at the screen's edges or nearer the middle; the pause screen fills a wide screen, or 4:3 with black bars |
| Movies | 4:3, stretched from their small size | Upscaled with AMD FSR 1; kept 4:3 with black bars on a wide screen, or stretched to fill it |
| Cutscenes | 4:3 | As wide as your screen, or in their original 4:3 with black bars |

<table>
  <tr>
    <th width="50%">Xbox: 640×480</th>
    <th width="50%">Live & Recompiled: 1920×1080, render scale 4x, anisotropic 16x, SMAA, shadows 16x (50 % softness), smooth world shadows</th>
  </tr>
  <tr>
    <td><img src="images/compare-resolution-menu-a.png" alt="The main menu at the Xbox's 640×480"></td>
    <td><img src="images/compare-resolution-menu-b.png" alt="The main menu at 1920×1080 with render scale 4x"></td>
  </tr>
  <tr>
    <td><img src="images/compare-resolution-windy-a.png" alt="Windy at the Xbox's 640×480"></td>
    <td><img src="images/compare-resolution-windy-b.png" alt="Windy at 1920×1080 with render scale 4x and 16x shadows"></td>
  </tr>
</table>

<table>
  <tr>
    <th width="50%">Render scale 0.5x, Bilinear</th>
    <th width="50%">Render scale 0.5x, AMD FSR 1</th>
  </tr>
  <tr>
    <td><img src="images/compare-fsr-a.png" alt="1280×720 drawn at half size and stretched with bilinear filtering"></td>
    <td><img src="images/compare-fsr-b.png" alt="1280×720 drawn at half size and upscaled with AMD FSR 1"></td>
  </tr>
  <tr>
    <td colspan="2" align="center"><i>Both at 1280×720, drawn at 640×360 and upscaled</i></td>
  </tr>
</table>

<table>
  <tr>
    <th width="50%">Character & foliage detail: Original (as on the Xbox)</th>
    <th width="50%">Character & foliage detail: Extended</th>
  </tr>
  <tr>
    <td><img src="images/pop-in-before.png" alt="Grass thinned out in the distance at Original detail"></td>
    <td><img src="images/pop-in-after.png" alt="Full grass and flowers in the distance at Extended detail"></td>
  </tr>
</table>

<table>
  <tr>
    <th width="50%">Shadows: original</th>
    <th width="50%">Shadows: 16x</th>
  </tr>
  <tr>
    <td><img src="images/compare-shadows-char-a.png" alt="Conker's shadow as on the Xbox"></td>
    <td><img src="images/compare-shadows-char-b.png" alt="Conker's shadow at 16x"></td>
  </tr>
  <tr>
    <th>Shadows: original</th>
    <th>Smooth world shadows, shadows 8x</th>
  </tr>
  <tr>
    <td><img src="images/compare-shadows-world-a.png" alt="World and character shadows as on the Xbox"></td>
    <td><img src="images/compare-shadows-world-b.png" alt="Smooth world shadows and an 8x character shadow"></td>
  </tr>
</table>

<table>
  <tr>
    <th width="50%">Ambient occlusion off (as on the Xbox)</th>
    <th width="50%">Ambient occlusion on</th>
  </tr>
  <tr>
    <td><img src="images/compare-ao-a.png" alt="A wooden bridge below a grassy rock, without ambient occlusion"></td>
    <td><img src="images/compare-ao-b.png" alt="The same bridge with ambient occlusion: shade under the bridge's sides and along the foot of the rock"></td>
  </tr>
</table>

<table>
  <tr>
    <th width="50%">Fog on (as on the Xbox)</th>
    <th width="50%">Fog off</th>
  </tr>
  <tr>
    <td><img src="images/compare-fog-a.png" alt="A rocky gorge with the far walls faded into green fog"></td>
    <td><img src="images/compare-fog-b.png" alt="The same gorge with Fog off: the far walls clear"></td>
  </tr>
  <tr>
    <th>Underwater Fog on (as on the Xbox)</th>
    <th>Underwater Fog off</th>
  </tr>
  <tr>
    <td><img src="images/compare-underwater-fog-a.png" alt="Conker swimming in murky green water"></td>
    <td><img src="images/compare-underwater-fog-b.png" alt="The same moment with Underwater Fog off: clear water"></td>
  </tr>
</table>

<table>
  <tr>
    <th width="33%">Water: Original (as on the Xbox)</th>
    <th width="33%">Water: Clear</th>
    <th width="33%">Water: Ultra Clear</th>
  </tr>
  <tr>
    <td><img src="images/compare-water-a.png" alt="Conker swimming in a pond of dark water, as on the Xbox"></td>
    <td><img src="images/compare-water-b.png" alt="The same moment with Clear water: the pond's bed shows where it is shallow, with ripples on the surface"></td>
    <td><img src="images/compare-water-c.png" alt="The same moment with Ultra Clear water: the bed shows further out into the deeper water"></td>
  </tr>
</table>

<p align="center">
  <img src="images/graphics-menu.png" alt="The F2 settings menu's Graphics tab over the game"><br>
  <i>The F2 settings menu (Graphics tab), with the game running under it</i>
</p>

### Controls

- **Keyboard and mouse** with mouse look everywhere: on foot, aiming,
  swimming, flying as the bat and in vehicles. Every gameplay key can be
  changed (F3 menu or the launcher's Controls tab), with up to three keys per
  action and two-key combos such as Shift + E.
- **Controller buttons** can be changed too: every single-player action gets
  the button you choose, with Classic and Modern each keeping their own set
  (F3 menu, the Advanced menu's **Controls** or the launcher's Controls tab).
- **Mouse in menus**: point and click in the game's own menus, from the main
  menu (drag the room around by hand, and a **Back** to click on its pages)
  and the pause screen to every multiplayer menu. Touchscreens work too,
  without the mouse cursor showing
  (F2 → Display → **Show cursor for touch** brings it back).
- Two single-player layouts: **Classic** (the controller one-to-one) and
  **Modern**, chosen apart for the keyboard and the controller. In Modern you
  hold the right mouse button (or LT) to aim, or press **Q** (or B) to take
  the weapon out and put it away; **E** (or B) is for the context pads and
  other actions.
- **PlayStation 4 and 5 controllers** (DualShock 4, DualSense) and **Switch
  controllers** (Pro Controller, a pair of Joy-Cons) work directly, no extra
  programs. Xbox controllers of course too.
- **Gyro aiming** with PlayStation and Switch controllers: turn the
  controller to aim.
- **Flick Stick** (off by default), for gyro aiming in the story: push the
  right stick and the camera turns there at once; the gyro then aims all the
  time.
- **Toggle instead of hold**: Crouch on the controller, and Aim in Modern, on
  a press instead of a hold (F3 → Single player).
- **Rumble** as on the Xbox, and **Controller Options** for each controller:
  rumble strength, stick dead zone, camera speeds and gyro aiming.
- **Light bar** and **Adaptive triggers** (both off by default): a PlayStation
  controller's light shows Conker's energy, or your team's colour in a match,
  and a DualSense's right trigger pushes back with the story's weapons. Not
  tested with a real controller yet: tell us how they work in an
  [issue](../../issues).
- **Slots**: choose which controller, or the keyboard, is which player.
- Multiplayer keyboard and mouse controls: keys 1-5 for your class's
  weapons, the mouse wheel, G for grenades, a zoom key, and T and Y for voice
  chat (see [Multiplayer](#multiplayer)).
- **Back + Start** (M on the keyboard) opens a menu in the game's own look:
  cheats (once unlocked), outfits, photo mode, settings, controls,
  controller options, Report Bug and Close Game.
- **Chords**: the controller's button pairs for these extras (Back + Start,
  Back + LB, Back + RB...) can be changed in F3 > Slots > Chords.
- The [launcher](#the-launcher) works fully with a controller too.

<p align="center">
  <img src="images/controls-menu.png" alt="The F3 controls menu over the game"><br>
  <i>The F3 controls menu</i>
</p>

### Button prompts and context pads

The Xbox game only knows its own controller's buttons. Here the prompts show
what you play with: the buttons of the controller you used last (**Xbox**,
**PlayStation** or **Switch**, or generic ones on the Steam Deck and other
controllers), or, with the keyboard and mouse, **the keys you have set**. That
goes for the pause screen, the speech bubbles, the multiplayer HUD and the
menus. **Button Prompts** (F3 → Slots) keeps one set all the time.

The **context pads**, the B pads in the story's levels, can show your button
or key too: a letter, a number, Space, a mouse button or a controller's button,
each pad in its own wood, metal or stone, some of them in 3D. They are an extra
download, in **full colour** (157 MB) or **256 colours** (37 MB, slightly
rougher shading): the launcher and the first-time setup offer them, and the
launcher's **Files** tab installs or removes them at any time. Without them the
pads keep their B. With Modern, a pad that gives you a weapon to aim shows your
Aim button, every other pad your context button.

### Camera

- **Unlocked Camera** (on by default): tilt the camera from straight down on
  Conker to looking up at what's above him (the Xbox stopped just short of
  level), with the right stick or the mouse. Zoom smoothly with the mouse
  wheel or D-pad up + right stick; the zoom button (right stick click / V)
  puts the camera back behind Conker. The bat, frying pan, Vault suit, SMG and
  shotgun keep their own close view, with a slight zoom of their own.
- **Field of view** from 40° to 75° (50° as on the Xbox); story cutscenes keep
  their own.
- **Over-the-Shoulder Camera** (off by default; called Camera Switch in F2 →
  Extras before 0.8.0): the camera button (right stick click, V) switches
  between the normal camera and over the shoulder, with nothing out or with the
  bat or frying pan out; drawing them never changes the view.

### Menus

- **First-time setup**: at the first start (and once for everyone updating
  from an older version, with "Welcome back"), Berri shows off her moves while
  the game asks "Take a second to configure your game, won't ya?". **Yeah,
  alright** leads to **Gameplay Experience**: **Updated** (this version's
  upgrades, [Extras](#extras) and the modern controls), **Original** (the
  game as on the Xbox) or **Custom** (every choice in a list, with a
  description), then the **Gameplay Look** (the quality preset, fog, water,
  screen shake, cutscene blur, CRT, the colour-blind filter and more). **Bug off** changes nothing. Everything applies at once, no
  restart. The launcher's **Set Up Wizard** box (Settings tab) runs it again
  at the next start.
- **Advanced**: the F2 settings in the game's own menus, in its font and
  look: the main menu's **Options → Advanced**, or **X Advanced** on the
  pause menu's Options page. Display, Graphics, Sound, Fixes and Extras, with
  a description for every row; LT / RT change tabs. **X Cheats** is now on
  the pause screen itself (top left). F2 stays as it is.
- **Controls** in the Advanced menu: Singleplayer, Multiplayer, Other and
  Controller Options pages, with the keyboard and the controller each on
  their own scheme (Classic or Modern). A **Multiplayer** page holds Kill
  List Size, Name Tag Size, Distant Players and the Name Filter.
- The **Back + Start** menu (M on the keyboard) and the **cheat menu** are in
  the game's own look too; the cheat menu's **Enter Cheat** types a code on
  an on-screen keyboard, by controller, keys or mouse.
- **Menu Layout** (Extras → Main menu, **Updated** in the setup's Updated
  choice): the main menu's Game 1-3 boards become **Exit** (the close-game
  question), **Boss Rush** and **Play**: every save in a list (any number,
  not just three; **New Game** at the bottom), the highlighted save's frame
  with its money, chocolate and tails beside it. A plays it at once; Y,
  Delete or a click on the prompt asks before deleting one. Pub Crawl's doors
  follow the new boards.
- **Boss Rush** (the Boss Rush board, unlocked once any save has finished
  the story): the eight bosses back to back, each in its own level, Conker's
  health carried over from fight to fight: Bugger Lugs, the Haybot (both
  phases), the Great Mighty Poo, the Big Big Guy, Buga the Knut, Reagan &
  Poppet, and Heinrich. The Grim Reaper's hand drops Conker in at each fight's start.
  On its start page: a **Name**, the **Difficulty** (**Easy**: the chocolate
  comes back; **Medium**: it doesn't; **Hard**: no chocolate; **One Shot**:
  no chocolate and one hit ends the rush), **Cutscenes** on or off, and the
  **Leaderboard** (the top 10 full clears for each difficulty). A timer runs
  at the bottom right during the fights (not in cutscenes or loads). A death
  ends the rush. Your saves are never touched.

### Outfits

Press **O** (or **Back + Start → Outfits**) for the Outfits menu: Conker
in any outfit he has worn in the story, in any single-player level. **Story**
(the default) is the chapter's own outfit; then his **Everyday** clothes, the
**Vampire Hunter**, the **Soldier**, **The One** and the **Vault suit**. Mix
the **Head**, **Body** and **Legs** of different outfits, and add
**Accessories**: a hat (the miner's helmet, the wolf hat, the army helmet or
the crown), the cigar, the gas mask and sunglasses. Outfits and accessories
join the menu as the story puts Conker in them, for every save. Looks only:
his moves stay his own.

### Extras

Options that change the game itself, in F2 → **Extras** (and the launcher's
Settings tab). All are off by default, as the original, and none is kept in
your saves, so you can switch them on and off at any time. Single player only.

**Main menu**:

- **Pub Crawl**: walk drunk Conker round the main menu's pub instead of
  choosing from its boards. Each board's page opens at its own place. Doors
  open as he comes near and each board's title glows in the room at its place;
  B or Esc closes a page and he walks on. From the next start.
- **Menu Layout**: **Original** or **Updated** (Exit, Boss Rush and Play:
  see [Menus](#menus)).

**Melee**:

- **Quick Swing**: hold attack to keep swinging. **Normal** repeats the first
  two hits (a press in time still gives the uppercut), **Easy** all three.
- **Forgiving Combo**: a press made a little too early waits for its moment
  instead of breaking the combo.
- **Swing While Jumping**: the bat or frying pan swings in the air too, combo
  included, and the jump keeps its arc.
- **Fast Weapon Draw**: every weapon comes out and goes away 2.5 times as fast.
- **Tail Spin With a Weapon**: the tail spin also works with the bat or frying
  pan out.

**Unload Reloaded** undoes some of what *Live & Reloaded* changed. The
checkbox beside its title turns on all of it at once (Weapon Frying Pan with
Update Cutscene, Milk Fix, No Key Goblings, No Slingshot Crosshair and Free
Swing), and off again:

- **Weapon**: **Bat** gives Conker the bat from the start, in the training
  too; **Frying Pan** keeps the frying pan all game long; **Both** is the game
  as it was (the frying pan in the training, then the bat). It changes at the
  next draw. With **Update Cutscene** the training's weapon scenes match: with
  the bat, Conker takes the bat off the rack and the gargoyle scene starts at
  the uppercut; with the frying pan, the gargoyle scene goes from his first
  line straight to the uppercut, and in Spooky Gregg leaves out his line
  about the baseball bat as he hands over the shotgun.
- **Milk Fix**: in the opening scene King Conker holds a glass of milk instead
  of the jewelled goblet, as on the N64.
- **No Key Goblings**: in the training cave the key hops out after the
  frying-pan tutorial, with no goblins, as in the N64 game.
- **No Slingshot Crosshair**: the slingshot's view has no crosshair, as on the
  N64. Single player; the other weapons keep theirs.
- **Free Swing**: the controller's Reload button (X) or the keyboard's Attack
  key (left mouse button) takes the bat or frying pan out and swings at once;
  it goes away as soon as the swinging is over, and the camera stays free.

The frying pan and the glass of milk are made from your own game files when
the game first starts.

### Photo mode

Press **F4** (or Back + RB) in gameplay or a cutscene to freeze the moment
and fly a free camera: zoom, roll, hide the HUD and Conker, step frame by
frame or let the world run at normal speed and freeze it again, adjust the
depth of field, and take pictures (saved as PNG files, up to four times the
picture's size). Its panel can also
change Character & foliage detail, haze, vignette, screen drops and CRT look for photo mode
alone, and has colour looks (black and white, sepia and more), film grain, colour
fringing and tilt-shift. Put Conker in one of up to 22 **poses** (dancing, juggling,
reading...), stop it at any moment or let it play, and change his **outfit**. **P** freezes the game the same way, without photo mode's controls.

<p align="center">
  <img src="images/photo-mode-menu.png" alt="The photo mode panel over a frozen scene"><br>
  <i>The photo mode panel. Photos taken with it are in <a href="#screenshots">Screenshots</a> below.</i>
</p>

### Cutscenes

Every story cutscene can be skipped, also ones you haven't seen yet and the
ones the game never lets you skip: hold the skip button (LT; Space, E or the
left mouse button) for 3 seconds. A cutscene in several parts skips one part
at a time. Or turn off Hold to Skip to skip on a press.

On a wide screen, cutscenes fill it like the rest of the game, or turn on
**Cutscenes in 4:3** to watch them in their original shape with black bars.

### On screen and more

- **Speedrun Timer**: game time without loads from a new game, total and per
  chapter part, with or without cutscenes. It keeps your best time for each part
  and shows how far ahead or behind you are.
- **LiveSplit** (Windows, off by default): the splits program follows the
  Speedrun Timer by itself: start, reset, a split at each chapter part, and the
  game time without loads.
- **Input Display**: the controller drawn in a corner, showing what you press.
- **Hide HUD** and **Hide Speech Bubbles** in the story (multiplayer has its
  own **Hide HUD** and **Hide Crosshair**).
- **Air meter** (off by default): a bar beside Conker's head under water that
  empties as his air runs out.
- **Saving icon**: a small turning ring in the bottom right corner while the
  story is being saved.
- **Pause in the background** (off by default): single player pauses while
  another window is in front, and goes on when you come back.
- **Wide Speech Bubbles**: on a wide screen, up to 27 letters a line and up to
  6 lines shown at once, instead of 4-line windows that scroll (Auto, On or
  Off).
- **Jukebox** (Advanced → **Jukebox**, or Back + Start): the story's music, to
  play whenever you like, with previous, next, a seek bar and a loop. A tune
  unlocks once one of your saves has reached its part of the story, or once you
  hear it there. It plays on until the level changes.
- **Skip Intro**: straight to the main menu, without the logo, the intro
  movie or the walk into the bar.
- **Idle Demo** can be turned off.

### Cheats

Twenty-four cheats, from God mode and infinite oxygen to Moon Jump, Big Head,
walking on water, Conker as a tiny mouse or a big bear, Vampire Rat (Conker
as Count Batula's bat in any level), the Weapon Selector (a wheel of twelve
story weapons, in any level), Mirror mode (the world flipped left to right),
Helium and Nitrous (every line of dialogue higher or lower) and Hangover. How
to get them?

> You know that fire imp? Actually, you'll find that he's, uh, context
> sensitive. And, eh, well, actually... You hold this button, and it makes
> this noise. *Ting!* Ting noise. It goes *ting*... context sensitive. He's
> sensitive to context.
>
> He's a big fan of, uh... BADFURDAY and... Konami games... yeah.
>
> In fact, it would seem to me that he can give you just what you need at
> that moment in time! (But you've gotta help him find his journal first! He lost it
> wandering through the game's files)

Or turn on [debug mode](#debug-mode), where they are all there from the start.

### Debug mode

Tick **Debug Mode** on the launcher's **Debug** tab (or start
`conker.exe --debug`) for a Debug menu (F8) and a console (`~`): level warp,
a cutscene viewer, noclip, freecam, wireframe, game speed, Edit Save (move a
save to any chapter), a jukebox of the game's sounds and music, Rare's own
debug pages, every cheat without its code, a Spawn menu, the ID Tool (names
what is in the middle of the picture, and its texture), two challenges (**Hard**
and **No Chocolate**), and console scripts for testing
(button presses, waits, screenshots, story flags). Everything it does is in
[DEBUG_MODE.md](DEBUG_MODE.md). It's a testing tool: back up your saves
first. In System Link and online games it counts as off unless the host
allows it.

<p align="center">
  <img src="images/debug-mode.png" alt="The Debug menu over Conker and the Training level drawn in wireframe"><br>
  <i>The Debug menu (F8), with the whole scene in wireframe</i>
</p>

### Loading

- **Fast Load** (on by default; F2 → Fixes): loads no longer wait for the
  old level's music to fade out, so they take under a second instead of 3 to
  8 seconds. Turn it off for the original wait.
- **Precompile Shaders** (launcher, Files tab): prepares the shaders of every
  story level and chapter in one go (a few minutes, once), so the short pauses
  the first time you see an area are mostly gone.

### Sound

- Volume and mute for **Music**, **Effects**, **Dialogue** and **Other**
  (ambience and menus) besides the master volume, and a **Cutscene volume**
  (0–200 %) for everything heard in cutscenes.
- **Full DSP** (the default): the effects the Xbox's sound chip adds (speaker
  crosstalk, filters, and the reverb when the game asks for it) made the way
  the console makes them. **Standard** is the sound of earlier versions (the
  sound chip as in xemu); the two switch at once.
- **Output**: **Stereo**, **Headphones** (3D sounds straight into each ear),
  **5.1 surround** (six speakers, or headphones through Windows Sonic or Dolby
  Atmos for Headphones) or **Mono** (both sides the same, for one ear or one
  speaker).
- **Subwoofer channel** (off by default): the bass the Xbox sent only to a
  surround system's subwoofer, mixed into stereo for 2.1 speakers (or more
  bass in headphones).
- A **speaker test** that plays a sound on each speaker in turn.
- **Enhanced room reverb** (off by default): room sound in caves, halls, the
  sewer and other rooms from the game's own reverb presets, and under-water
  sound while Conker is under water, with a strength slider. The original never
  turns its reverb on in story mode.
- Sound effects no longer louder than the music (xemu's mix plays 3D sounds too
  loud), and sound can be silenced while paused.

### Language

Text, menus and subtitles in English, French, German, Italian, Spanish or
Japanese, chosen in F2 or the launcher (on the Xbox it followed the
console's language). Voices are English in all of them.

This port's own menus (F2, F3, photo mode) and the launcher come in the same
six languages: **Menu language** follows the text language, or pick one of its
own (the launcher switches the moment you change it). They are machine
translations using the game's own words; corrections from native speakers are
welcome in an [issue](../../issues).

### Uncensored

With the fan-made [decensor patch](https://github.com/nastys/conker-live-and-reloaded-decensor)
(by nastys, Vaani and Theconker64; downloaded by the launcher if you want it):
cutscene voices and songs without the bleeps, and uncensored text.

<p align="center">
  <img src="images/decensor-patch.png" alt="The Great Mighty Poo song with the decensor patch"><br>
  <i>The Great Mighty Poo song, uncensored</i>
</p>

### Fixes to the original game

A few glitches the Xbox version has too are fixed:

- Characters' mouths no longer stay open after quick lines of speech.
- Smoke, fire and glows no longer show through barbed wire in front of them.
- Sounds no longer end early when the game is paused.
- A character no longer lies half inside the floor in a late cutscene.
- The game keeps its normal speed when it slows down, instead of speeding up.
- The pause screen's Quit? Yes / No works with the D-pad and arrow keys.
- Underwater Shimmer stays at the top of the picture when the camera tilts.
- The multiplayer radar shows how far away somebody is, not how high.
- The hole in the fire imp's back at the main menu is closed, and the soldier
  who loses his arm in It's War is no longer see-through.
- The main menu's headings follow the menu language: Game 1–3 kept the
  language their save was made in, and in Japanese, Options, Chapters and the
  save slots were in English.

### The launcher

- Imports the game from a disc image, folder or archive (`.zip`, `.7z`,
  `.rar`, multi-part included), or the installed **Xbox Store version**
  (found by itself, one click), and checks it is a supported release.
- **Prepares game assets**: a few seconds after an import, it reads the parts
  of your game files that some features need ahead (with the port's own
  package reader) and makes the sharper text and buttons from them; they stay
  with your saves, and **Delete Assets** clears them.
- Every in-game setting and control before you start, in the same tabs as
  the game's menus, with the same quality presets.
- **In your language**: it follows the game's Menu language (English, French,
  German, Italian, Spanish or Japanese), its tooltips and messages too.
- **Works with a controller**: every tab, setting and button by pad, with
  on-screen button hints.
- Its own **file browser** for choosing your game or the patch, by mouse,
  touch, keyboard or controller; or drag the file from Explorer onto it.
- **Precompile Shaders** (see [Loading](#loading)), and **Delete Shaders** to
  clear them again.
- **Updates itself**: when a new version is out, it shows what is new in
  every version since yours, and one click installs it and keeps your game
  files and patch.
- **Automatic save backups**: the game keeps the last five states of each
  save, and **Restore** on the **Debug** tab puts one back.
- **Context pads** (Files tab): installs or removes the
  [context pads](#button-prompts-and-context-pads).
- Keeps your saves, settings and photos next to the game (or in AppData if
  you prefer), and moves saves from older versions over by itself.
- Buttons to open your saves, photos and logs, and **Report Bug** for a crash
  you notice later.
- A resizable window, or full screen with **F11** (or `--fullscreen`) for
  TVs and handhelds.
- A **Debug** tab: [debug mode](#debug-mode) on or off, the save backups and
  Edit Save.
- **Allow LAN play in Windows' firewall** (Settings tab): lets System Link
  and online games through Windows' firewall in one click, before the game
  would ask.
- **Add to Steam**: the launcher in your Steam library as a non-Steam game,
  with its artwork, in one click (natively on Linux and the Steam Deck; for
  the Windows version under Proton, `add-to-steam.sh` does the same, with
  Proton 11 set).

<table>
  <tr>
    <th width="50%">Settings tab (Graphics)</th>
    <th width="50%">Controls tab</th>
  </tr>
  <tr>
    <td><img src="images/launcher-graphics.png" alt="The launcher's Settings tab on Graphics, with the quality preset"></td>
    <td><img src="images/launcher-controls.png" alt="The launcher's Controls tab"></td>
  </tr>
</table>

### For modders

- **Texture packs**: **Export Textures** on the launcher's Files tab saves
  every texture of your game files as a PNG (about 9,600), under the game's own
  folder and file names. Edit the ones you want and put them in a folder of
  their own in `textures\packs`; players turn packs on in F2 → Extras →
  **Texture Packs** (or the launcher's list), several at once, the top one
  winning. How to make and share one: [TEXTURE_PACKS.md](TEXTURE_PACKS.md).
- PNG files named by a texture's hash, right in the `textures\` folder next to
  the game, still replace that texture under every pack.

---

## Requirements

- Windows 10 or 11, 64-bit; or 64-bit Linux or a Steam Deck
  ([Linux and Steam Deck](#linux-and-steam-deck))
- A graphics card with DirectX 11 (on Linux: a Vulkan driver, see
  [Linux and Steam Deck](#linux-and-steam-deck))
- Your own copy of *Conker: Live & Reloaded*: the original Xbox disc (PAL or
  USA) or the Xbox Store version
- About 6 GB of free space
- Optional: an Xbox, PlayStation or Switch controller (keyboard and mouse work too)
- For hosting online: a connection that can take incoming players (most home
  connections; see [Multiplayer](#multiplayer))

Windows "N" editions need Microsoft's Media Feature Pack for the game's movies.

## Keys in the game

The controller's button pairs are the defaults: F3 > Slots > Chords changes them.

| Key | Controller | |
|---|---|---|
| F2 | Back + LB | Settings menu |
| F3 | | Controls menu |
| F4 | Back + RB | Photo mode |
| M | Back + Start | Menu: cheats (once unlocked), outfits, photo mode, settings, controls, controller options, Report Bug, Close Game |
| O | | [Outfits](#outfits) (single player) |
| F8 | | Cheat menu, once unlocked (Debug menu in [debug mode](#debug-mode)) |
| `~` | | Console ([debug mode](#debug-mode) only) |
| F10 | Report Bug... button in the settings menu | Report a bug |
| F11 or Alt+Enter | | Full screen on/off |
| F1 | | Frame rate counter (press again for frame times, a third time for what limits your frame rate) |
| P | | Pause or resume (gameplay and cutscenes) |
| Tab (hold) | Back (hold) | The scoreboard, in a multiplayer match |
| U, or Enter in a match | | [Text chat](#text-chat) (online and System Link) |
| Mouse wheel | D-pad up + right stick | Zoom the camera in or out ([Unlocked Camera](#camera)) |
| V | Right stick click | Put the camera back behind Conker ([Unlocked Camera](#camera)) |
| Esc (main menu) | B (main menu), Start ([Pub Crawl](#extras)) | Close the game (asks first) |
| Space, E or left mouse (hold) | LT (hold) | Skip a cutscene |

Saves, settings, photos and logs are in the `userdata` folder next to `conker.exe` (from 0.1.3; the launcher's Files tab can keep them in `%LOCALAPPDATA%\conker-lr-recomp\` instead, where older versions kept them).

## Planned features

Ideas for future updates, in no particular order. Plans can change.

- Achievements
- Expanded multiplayer features

## Known issues

- Some internet connections can't host online games (a provider that shares
  one address between customers, most mobile hotspots): let someone else
  host, or see [Multiplayer](#multiplayer).
- The first time an area is seen, a short pause can happen while the graphics
  card prepares it; it is remembered for next time. The launcher's
  **Precompile Shaders** prepares the story's shaders ahead.

Found something else? Press **F10** in the game (or **Report Bug** on the
launcher's Files tab), say what happened and open an [issue](../../issues)
with the `.zip` it makes. It holds the game's logs, a picture of the moment,
your settings and, if you leave them ticked, your saves; the Windows user name
is left out. After a crash the game offers this by itself, and F10 still works
if the game has frozen.

## Building from source

The recompiled game code is never published: building means running the
toolkit's pipeline on your own copy of the game, which translates its
`default.xbe` into C on your PC.

You need:

- Windows 10 or 11, 64-bit, with [Git](https://git-scm.com/)
- Visual Studio 2022 with the **Desktop development with C++** workload
  (includes CMake and Ninja)
- [Python 3.12](https://www.python.org/) and [PowerShell 7](https://github.com/PowerShell/PowerShell)
- The [.NET 10 SDK](https://dotnet.microsoft.com/) (only for the launcher)
- Your game's files: the `game\` folder the launcher imported, or the
  disc extracted with [xdvdfs](https://github.com/antangelo/xdvdfs)

Then, with `<game>` standing for the folder that holds `default.xbe`:

```bat
git clone --recurse-submodules https://github.com/cdetv/conker-live-recompiled.git
cd conker-live-recompiled
py -3.12 -m venv .venv
.venv\Scripts\python -m pip install capstone
pwsh scripts\pipeline.ps1 -GameDir <game>
```

The pipeline takes about 10 minutes and writes the C code to
`src\recomp\gen\`. Then, in an **x64 Native Tools Command Prompt for VS
2022**:

```bat
cmake -S . -B build -G "Ninja Multi-Config" -DCONKER_GAME_DIR=<game>
cmake --build build --config Release
dotnet publish launcher -c Release -o build\launcher
```

The game is `build\Release\conker.exe` (with `xemu_apu.dll` beside it; it
finds the game files through a link to `<game>`), the launcher
`build\launcher\conker-launcher.exe`. Building the game takes about 15
minutes.

## Credits

- **[xboxrecomp](https://github.com/sp00nznet/xboxrecomp)** by Ned Heller
  (sp00nznet) and contributors: the recompilation toolkit and runtime this is
  built on (used through the fork [cdetv/xboxrecomp](https://github.com/cdetv/xboxrecomp)).
- **[xemu](https://github.com/xemu-project/xemu)**: the sound chip emulation,
  and the reference the port was checked against.
- **nastys, Vaani and Theconker64**: [the decensor patch](https://github.com/nastys/conker-live-and-reloaded-decensor).
- **[giacomozama/live-and-recompiled](https://github.com/giacomozama/live-and-recompiled)**:
  another Conker recompilation whose change log pointed us at frame-rate bugs
  (barn roof, swimming height, Harbour cannons) and at the fixes in 0.3.3 (the
  censor box, Creaky Crate and Heist dive at high frame rates, the squirrel
  soldiers' tails, fur, the English throne-room bubbles and BrontoThroat's
  music).
- **[yacineolivier-maker/ConkerLR-Recomp](https://github.com/yacineolivier-maker/ConkerLR-Recomp)**:
  the Full DSP sound effects (speaker crosstalk, filters, reverb) follow their
  effect code, and the ambient occlusion their GTAO shader (MIT); thank you.
- **[Txukie/xboxrecomp-conker](https://github.com/Txukie/xboxrecomp-conker)**:
  the package reader's resource extraction follows their `conker_caff.c`,
  and the [Extras](#extras)' Frying Pan, the Milk Fix's glass of milk and Free
  Swing follow their weapon, intro and Swing Button code (all MIT). They
  worked out how a single model can be written as a loose file; thank you.
- **[rashevskyv/conker-lr-recomp](https://github.com/rashevskyv/conker-lr-recomp)**:
  the Wide Speech Bubbles follow their bubble work (the idea, and where the
  game wraps and sizes its bubbles; MIT); thank you.
- **[codepdbh/xboxrecomp-conker](https://github.com/codepdbh/xboxrecomp-conker)**,
  the *[Conker Xbox 60fps + Widescreen patch](https://www.moddb.com/mods/conker-live-reloaded-wip-60fps-patch)
  by picardsfish*, **[XboxDev/ghidra-xbe](https://github.com/XboxDev/ghidra-xbe)**
  and **[Ghidra](https://github.com/nationalsecurityagency/ghidra)**: knowledge
  and tools along the way.
- Dear ImGui, SDL3, GamepadMotionHelpers, AMD FidelityFX CAS and FSR 1, NVIDIA FXAA, SMAA,
  miniupnpc and libnatpmp (the router's port for online play), miniz, .NET, Avalonia,
  CommunityToolkit.Mvvm and SharpCompress; on Linux also DXVK, vkd3d-shader and the AppImage
  project's runtime.
- The Steam artwork that **Add to Steam** downloads from
  [SteamGridDB](https://www.steamgriddb.com/) (not part of this download):
  [cover](https://www.steamgriddb.com/grid/866446),
  [wide cover](https://www.steamgriddb.com/grid/866445) and
  [logo](https://www.steamgriddb.com/logo/186060) shared by **PopASquatt**,
  [background](https://www.steamgriddb.com/hero/8418) by **Jiquita**,
  [icon](https://www.steamgriddb.com/icon/10449) by **EVE Online**.

Full licences: [`LICENSE.txt`](LICENSE.txt) (this project, MIT) and
[`THIRD_PARTY_NOTICES.txt`](THIRD_PARTY_NOTICES.txt).

## Legal

This project contains no game assets and no original game files. You must
own the game to play. *Conker: Live & Reloaded*, *Conker* and *Xbox* are
trademarks of Microsoft Corporation / Rare Ltd. This project is not
affiliated with or endorsed by Microsoft or Rare.

## Screenshots

Taken with photo mode at 1920×1080 in v0.1.0.

<table>
  <tr>
    <td width="50%"><img src="images/screenshot-1.png" alt="Screenshot 1"></td>
    <td width="50%"><img src="images/screenshot-2.png" alt="Screenshot 2"></td>
  </tr>
  <tr>
    <td><img src="images/screenshot-3.png" alt="Screenshot 3"></td>
    <td><img src="images/screenshot-4.png" alt="Screenshot 4"></td>
  </tr>
  <tr>
    <td><img src="images/screenshot-5.png" alt="Screenshot 5"></td>
    <td><img src="images/screenshot-6.png" alt="Screenshot 6"></td>
  </tr>
  <tr>
    <td><img src="images/screenshot-7.png" alt="Screenshot 7"></td>
    <td><img src="images/screenshot-8.png" alt="Screenshot 8"></td>
  </tr>
  <tr>
    <td><img src="images/screenshot-9.png" alt="Screenshot 9"></td>
    <td><img src="images/screenshot-10.png" alt="Screenshot 10"></td>
  </tr>
</table>
