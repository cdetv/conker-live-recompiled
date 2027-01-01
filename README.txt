Conker: Live & Recompiled
=========================

A native Windows PC version of the original Xbox game Conker: Live &
Reloaded. The game's own code was translated ("recompiled") to run directly
on Windows, with sharper pictures, up to 240 fps, keyboard and mouse,
online multiplayer, an unlocked camera, photo mode and more. For Linux and
the Steam Deck there is a native version too (see LINUX AND STEAM DECK
below).

No game files are included: you need your own copy of the game.

Project page, updates and bug reports:
https://github.com/cdetv/conker-live-recompiled


WHAT YOU NEED
-------------

- Windows 10 or 11, 64-bit, and a graphics card with DirectX 11. Or
  Linux or a Steam Deck with Steam and its Proton 11.
- Your own copy of Conker: Live & Reloaded for the original Xbox, PAL
  (Europe) or USA, as a disc image (.iso, Redump or XISO) or as the
  disc's files. It may be packed in a .zip, .7z or .rar. Or the Xbox
  Store version, installed from the Xbox app.
- About 6 GB of free space (more while unpacking an archive).
- A controller is optional: Xbox controllers, PlayStation 4 and 5
  controllers (DualShock 4, DualSense), Switch controllers (Pro Controller,
  a pair of Joy-Cons; no extra programs needed), or keyboard and mouse.


GETTING STARTED
---------------

1. Unzip this folder anywhere you like, for example D:\Games\Conker.
   Avoid C:\Program Files: the launcher has to write into its own folder
   (game files, updates).

2. Start conker-launcher.exe.
   Windows may show "Windows protected your PC" the first time, because
   the programs aren't signed. Click "More info", then "Run anyway".

3. Import the game: on the Files tab click "Import Files" and pick your
   disc image, archive, or the default.xbe in the game's folder. The
   launcher checks it is a supported copy (PAL or USA) and copies the
   game into the "game" folder here (about 4.5 GB). Your original file is
   only read, never changed.
   Got the Xbox Store version? Install it from the Xbox app; the launcher
   finds it by itself: click "Import Xbox Store version".

4. Click Play.

Optional: Steam. "Add to Steam" on the Files tab adds the launcher to
your Steam library as a non-Steam game, with artwork from SteamGridDB
(Steam closes for a moment if it is open, then starts again).

Optional: the uncensored audio and text. On the Files tab, "Download
patch" fetches the fan-made decensor patch (by nastys, Vaani and
Theconker64) from its GitHub page; then turn on "Uncensored" in the
Settings tab or in the game's F2 menu.


LINUX AND STEAM DECK
--------------------

There is a native Linux version, no Wine or Proton needed: download
conker-lr-recomp-linux-x64.AppImage (one file) or the
conker-lr-recomp-linux-x64-<version>.tar.gz from the project page's
Releases; the README there says how to set it up.

These Windows files also run on Linux and the Steam Deck through Steam's
Proton 11 (tested on a Steam Deck LCD; other Linux PCs with Steam should
work the same way). On a Steam Deck, set it up in Desktop Mode:

1. Unzip this folder into a folder of its own, for example ~/Games/Conker,
   and copy your disc image onto the computer.

2. Add it to Steam: in that folder, double-click add-to-steam.sh and
   choose Execute (or press F4 in the file manager for a terminal and type
   bash add-to-steam.sh). It closes Steam, adds conker-launcher.exe as
   "Conker: Live & Recompiled" with Proton 11.0 and its artwork from
   SteamGridDB, and starts Steam again. Running it again updates the same
   entry (moved the folder? run it from the new place).
   Or by hand: in Steam, Games > Add a Non-Steam Game to My Library >
   Browse, set the file type to All Files, pick conker-launcher.exe and
   click Add Selected Programs; then right-click it > Properties >
   Compatibility, tick "Force the use of a specific Steam Play
   compatibility tool" and choose Proton 11.0.

3. Start it from Steam and import the game as above. In the file browser
   your home folder is Z: > home > your user name (deck on a Steam Deck),
   and a Steam Deck's microSD card is D:.

4. Click Play. From then on it starts from your Steam library, in Gaming
   Mode too. Back + Start > Close Game takes you back to Steam.

The project page's README has more for the Steam Deck: battery life,
Precompile Shaders, the controls, gyro aiming.


IN THE GAME
-----------

  F2            Settings menu (graphics and quality presets, sound,
                frame rate, ...)
                On a controller: Back + LB
  F3            Controls menu (keys, mouse, controllers per player)
  F4            Photo mode (on a controller: Back + RB; Esc leaves)
  M             A menu with the cheats (once unlocked), outfits, photo
                mode, settings, controls, controller options, Report Bug
                and Close Game (on a controller: Back + Start)
  O             Outfits (single player)
  F8            The cheat menu, once you've unlocked it
  F10           Report a bug: makes a .zip to attach to a GitHub issue (on a
                controller: the Report Bug... button in the F2 menu)
  F11           Full screen on/off (also Alt+Enter)
  F1            Frame rate counter (press again for frame times, a third
                time for what limits your frame rate)
  P             Pause or resume the game (gameplay and cutscenes)
  Mouse wheel   Zoom the camera in or out (Unlocked Camera; on a
                controller: hold D-pad up and push the right stick)
  V             Put the camera back behind Conker (on a controller:
                right stick click)
  Esc           On the main menu: close the game (asks first; on a
                controller: B)
  Hold LT       Skip a cutscene (keyboard: hold Space, E or the left
                mouse button)

Every setting is also in the launcher's Settings and Controls tabs, so you
can set things up before playing.

The game's prompts show the buttons of the controller you used last (Xbox,
PlayStation, Switch or generic ones), or your own keys with the keyboard and
mouse; F3 > Slots > Button Prompts keeps one set all the time. The context
pads (the B pads in the story's levels) can show your button or key too: an
extra download the launcher offers once, and its Files tab installs or
removes at any time.


MENUS
-----

- First-time setup: at the first start the game asks how to set it up:
  Updated (this version's upgrades, the Extras and the modern controls),
  Original (as on the Xbox) or Custom (every choice in a list), then the
  look (quality, fog, water, cutscene blur, CRT, ...). "Bug off" changes nothing.
  The launcher's Set Up Wizard box (Settings tab) runs it again.
- Advanced: the F2 settings in the game's own menus: the main menu's
  Options > Advanced, or X Advanced on the pause menu's Options page.
  LT / RT change tabs. X Cheats is on the pause screen itself.
- Menu Layout (F2 > Extras > Main menu): Updated turns the main menu's
  Game 1-3 boards into Exit, Boss Rush and Play (every save in a list, any
  number of them, New Game at the bottom; Y or Delete deletes one, after a
  question).
- Boss Rush: once any save has finished the story, the eight bosses back
  to back with Conker's health carried over. Its start page has a name,
  the difficulty (Easy, Medium, Hard, One Shot), cutscenes on or off and a
  leaderboard of full clears. A death ends the rush; saves are never
  touched.
- Controls: the Advanced menu's Controls pages (Singleplayer, Multiplayer,
  Other, Controller Options); the keyboard and the controller each have
  their own scheme (Classic or Modern).
- Jukebox (Advanced, or M / Back + Start): the story's music, to play
  whenever you like. Tunes unlock as you get to them in the story.
- Outfits (O, or M / Back + Start > Outfits): Conker in any outfit he has
  worn in the story, in any single-player level, the head, body and legs
  of different outfits mixed, and accessories (hats, the cigar, the gas
  mask, sunglasses). They join as the story puts him in them, for every
  save. Looks only.


MULTIPLAYER
-----------

Play the game's multiplayer with friends online or on your home network
(System Link), up to 16 players, with bots filling the empty places.
Windows PCs, Linux PCs and Steam Decks play together; everyone needs the
same version of the game.

- Public games: Multiplayer > Online > Quick Match joins one right away.
  Servers lists them all (LT / RT sorts, X filters, LB or F stars a
  favourite).
- Join a friend: Multiplayer > Online > Join. Games on your own network
  are listed. For a game over the internet press X (Enter Code), type or
  paste (Ctrl+V) the host's room code, then Join.
- Host: Multiplayer > Online > Host, then the map. X Configure Game has
  Server (Public puts your game on the Servers page, off until you turn
  it on; Server Name, Password, Max# Players; bots fill the rest) and Map
  (Gamemode and the match's rules). The player list shows your room code
  at its top left: Copy (or LB, Ctrl+C) and send it to your friends. The
  pause menu has Copy Room Code too.
- The Windmill: a new map. In the map list press right (or click
  "Original >") to get to it.
- Game modes (Gamemode): Map (the map's own game), Team Deathmatch, Free
  for All (no teams; the first to the Kill Limit wins), Gun Game
  (every kill gives you the next weapon; the first to get a kill with all
  of them wins), Infection (every SHC who dies joins the Tediz; survive
  until the time runs out) and Juggernaut (one strong player; kill them to
  take their place).
- More rules in X Configure Game > Map: Weapon Set, Mutators, Friendly
  Fire, a Kill Limit for Team Deathmatch, a Timer from 5 minutes. Presets
  saves the whole setup under a name.
- The host's pause menu has Quit to Lobby: the match ends and everyone is
  back in the lobby together. Quit to Menu leaves the game.
- Hold Tab (controller: Back) to see the scoreboard while you play.
- Text chat: U, or Enter in a match; Tab switches between everyone and your
  team. Off switch: F2 > Sound > Text chat.
- Votes on the next map, on skipping a map or on kicking a player, if the
  host turns them on (X Configure Game > Server). Answer with 9 (yes) or 0
  (no), or hold LB and press the D-pad left (yes) or right (no).
- Voice chat: hold T for your team, Y for everyone (controller: hold RB
  for your team, tap it and then hold it for everyone). In Free for All
  and Gun Game only the players near you hear you. Settings, mutes and
  the off switch: F2 > Sound > Voice chat.
- Streaming? F2 > Display > Streamer mode shows room codes and server
  passwords as stars on screen (a room code holds the host's address).
- When the host leaves, the match goes on under another player's game. In a
  Public game only a player with Take Over as Host on can take it over (F2 >
  Display, off by default): it shares your internet address with the other
  players in the match, as hosting does.
- Windows asks the first time whether the game may use the network:
  choose Allow (or click "Allow LAN play in Windows' firewall" on the
  launcher's Settings tab beforehand).

If nobody can join:

- Turn off any VPN while hosting or joining: it sends the game's traffic
  through the VPN's own servers, which usually turn the other player away.
- An orange line "Your router did not open the port by itself" under the
  host's player list: use a reply code. The friend enters the room code;
  after a few seconds with no answer their Join page shows a Reply code.
  They copy it and send it to the host, who clicks Paste Reply in the
  player list (or presses RB or Ctrl+V): the friend joins by themselves.
- "No room code: this connection cannot host online": the internet
  provider doesn't allow it (also most mobile hotspots). Let someone else
  host, or use Tailscale or ZeroTier: everyone joins the same network and
  friends type the host's address there in the Join box (for example
  100.101.102.103:3074).
- Or forward UDP port 3074 to the host's PC in the router's settings.

The project page's README lists what else is new in multiplayer.


EXTRAS
------

F2 > Extras holds options that change the game itself (single player).
All are off by default, as the original, and none is kept in your saves:

- Main menu: Pub Crawl (walk drunk Conker round the main menu's pub
  instead of choosing from its boards) and Menu Layout (see MENUS).
- Melee: Quick Swing (hold attack to keep swinging), Forgiving Combo,
  Swing While Jumping and Fast Weapon Draw.
- Unload Reloaded (its checkbox turns all of these on or off at once):
  - Weapon: the bat from the start, or the frying pan all game long
    (Update Cutscene makes the training's weapon scenes match, and with
    the frying pan Gregg leaves out his line about the baseball bat).
  - Milk Fix: King Conker holds a glass of milk in the opening scene, as
    on the N64.
  - No Key Goblings: the training cave's key hops out without the goblins.
  - No Slingshot Crosshair: the slingshot's view without its crosshair, as
    on the N64.
  - Free Swing: Reload (X) or the Attack key takes the bat or frying pan
    out, swings at once and puts it away again.

The frying pan and the glass of milk are made from your own game files.


DEBUG MODE
----------

Tick "Debug Mode" on the launcher's Debug tab (or start conker.exe
--debug) for a Debug menu (F8) and a console (~): level warp, a cutscene
viewer, noclip, Edit Save, a jukebox and more, and every cheat without its
code. DEBUG_MODE.txt in this folder lists everything it does. It's a
testing tool: back up your saves (the userdata folder) first. In System
Link and online games it counts as off unless the host allows it.


TEXTURE PACKS
-------------

A texture pack swaps the game's textures for new art. Unzip a pack into
textures\packs next to conker.exe and tick it in F2 > Extras > Texture
Packs (or in the list on the launcher's Files tab). To make your own,
Export Textures on the launcher's Files tab saves every texture as a PNG
to edit. TEXTURE_PACKS.txt in this folder explains how.


WHERE YOUR FILES ARE
--------------------

Saves, settings.ini, photos, logs and the shader cache live in the userdata
folder next to conker.exe (use the Saves, Photos and Logs buttons on the
launcher's Files tab). To back up your saves, copy that folder. Updates
never touch it, but deleting the game's folder deletes your saves with it.

Each save has its own folder in userdata\saves: Game1, Game2 and Game3 for
the story, and one named after each multiplayer profile. Saves from older
versions (folders like 10C2167B1950) are renamed automatically.

The game keeps the last five states of each save by itself (in
backups\auto inside userdata); Restore on the launcher's Debug tab puts one
back.

The launcher's Files tab can keep them in AppData instead
(%LOCALAPPDATA%\conker-lr-recomp\), which is also where versions before
0.1.3 kept them: the launcher moves those into the game folder by itself.
If both places hold the same save slot, it asks what to do; backups go to
the backups folder inside userdata. If the game's folder can't be written
to (for example under Program Files), AppData is used.


UPDATES
-------

The launcher checks for a new version each time it starts. When there is
one, it shows what is new in every version since yours; click "Update":
it replaces the program files and keeps your game
files, the decensor patch and anything you added.


KNOWN ISSUES
------------

- Some internet connections can't host online games (see MULTIPLAYER).
- The first time an area is seen, a short pause can happen while the
  graphics card prepares it; it is remembered for next time. "Precompile
  Shaders" on the launcher's Files tab prepares the story's shaders
  ahead (a few minutes, once).


PROBLEMS?
---------

- "Windows N" or "KN" editions: add Microsoft's Media Feature Pack (in
  Windows Settings, search for "Optional features", add "Media Feature
  Pack"), or the game's movies can't play.
- "Game files not imported yet": start the launcher and import the game
  (step 3 above).
- Anything else: please report it on the project page (Issues). F10 in the
  game, or Report Bug on the launcher's Files tab, makes a .zip to attach:
  the game's logs, a picture of the moment, your settings and, if you leave
  them ticked, your saves. After a crash the game offers this by itself, and
  F10 still works if the game has frozen.


LICENCE AND CREDITS
-------------------

The project's own code is MIT licensed (LICENSE.txt). It is built with the
xboxrecomp toolkit by Ned Heller (sp00nznet) and contributors, the xemu
sound emulation (LGPL, in xemu_apu.dll), the Full DSP sound effects and
the ambient occlusion after yacineolivier-maker's ConkerLR-Recomp (MIT),
the package reader, the
Frying Pan, the Milk Fix and Free Swing after Txukie's xboxrecomp-conker
(MIT), Dear ImGui, SDL3, AMD FidelityFX CAS and FSR 1, NVIDIA FXAA, SMAA,
miniupnpc and libnatpmp, miniz, .NET and Avalonia; the full list, with
every licence, is THIRD_PARTY_NOTICES.txt.

The Steam artwork that Add to Steam and add-to-steam.sh download is not
part of this download: it is shared on SteamGridDB by PopASquatt (cover,
wide cover and logo), Jiquita (background) and EVE Online (icon).

Conker: Live & Reloaded, Conker and Xbox are trademarks of Microsoft
Corporation / Rare Ltd. This project is not affiliated with or endorsed by
Microsoft or Rare.
