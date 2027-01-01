/*
 * The carved-asset cache (to-do 43): <save dir>\assets\, made on the player's
 * PC from their own game files and never shipped (SPEC 3.3).
 *
 *   assets\aid\...      carved files at the path the game asks for; served by
 *                       src/caff_redirect.c
 *   assets\inventory.json  every package's directory with each resource's
 *                       .data / .gpu bytes (src/caff_inventory.c); made by
 *                       the launcher's carve, which opens all 266 packages
 *   assets\lipsync.bin  the lip-sync timelines (to-do 216; caff_cache.h),
 *                       read by src/voice_pitch.c, never by the game
 *   assets\texnames.tsv the texture name table (to-do 288; texkit.h): every
 *                       picture's pack name -> its replacement hash, made in
 *                       the inventory pass and kept or dropped with it
 *   assets\sharp\       sharper text and buttons (to-do 53; sharp_gui.c): the
 *                       fonts and button pictures cleaned up, <HASH>_<name>.png,
 *                       loaded as the lowest texture pack; the stamp's "sharp"
 *                       is SHARP_FORMAT when they were made
 *   assets\pieces\      the pieces of other levels that custom maps bring (asset_pieces.c): made at the game's start or at
 *                       a level's load, outside the stamp
 *   assets\stamp.json   what the cache was made from and what it holds
 *
 * Recipes say what to carve, one per line:
 *   "<feature> loose <package> <resource> [<name>]", e.g. "pan loose
 *     Level\TrainingLevel aid\bfdmodel\attach\FryingPanBound\default.rbm":
 *     that resource with all it needs (caff_write_loose) goes to
 *     assets\<resource>, or assets\<name> when one is given (an aid\ path:
 *     where the game asks for it outside its own level);
 *   "<feature> lips <package> <prefix>": every <prefix><track>\default.cut.bin
 *     of the package goes into assets\lipsync.bin (one file for all such
 *     recipes; outside aid\, so the game is never served it);
 *   "<feature> milk <package> <resource>": as "loose", then made a glass of
 *     milk (src/milk_glass.c) and written as MILK_GLASS_OUT (to-do 45);
 *   "<feature> print <package> <resource> <name>": as "loose", a footprint, then given the colours of what <name> ends
 *     in (src/foot_print.c): the honey and snot prints the disc lacks (to-do 444);
 *   "<feature> slim <package> <name>": the whole package without what its drop list names (src/caff_slim.c) goes
 *     to assets\<name>, for a custom multiplayer map's match (to-do 444).
 * Built in: the frying pan (feature "pan", to-do 44), the Pub Menu's peeing
 * (feature "pee", to-do 296: seven RockSolid / Singleplayer files), the Bat mode cheat's
 * bat (feature "bat", to-do 60: 32 HauntedHouse files with the aim's sight, to-do 317), the outfits' models
 * (feature "outfit", to-do 59: the soldier's, the hunter's and The One's, with textures), the Weapon Selector's
 * kits (feature "weapon", to-do 192: frying pan, slingshot, knives, shotgun, SMG), class select's poses and
 * guns for the results screen's winner (feature "winner", to-do 463), the Hangover cheat's drunk walk clips
 * (feature "hangover", to-do 502), photo mode's poses from other levels (feature "pose", to-do 515) and the lip timelines of
 * the 43 packages that hold them (feature "voice", to-do 216). Developer
 * switch RECOMP_CARVE_RECIPES=<file> adds
 * lines (feature "dev" there or not, they always count as wanted).
 *
 * The stamp holds the cache format, a fingerprint of the game's packages
 * (path, size and date of every .rbm / .rba under dvddata\aid, from the folder
 * listing: no file is opened), a fingerprint of the recipes, "inventory": 2
 * when inventory.json and texnames.tsv were made (1 before the name table),
 * and every carved file with its size (those two too; and the recipes that
 * failed). The launcher's check also wants both at this format, so a cache
 * from before them is carved once more; the
 * game at start needs only its features' files and "slim", the slimmed
 * packages' drop lists, as they are now. A carve deletes the stamp
 * first and writes it last, so a carve stopped midway always reads as stale;
 * a carved file whose size isn't the stamp's is carved again.
 *
 * Who carves: the launcher right after an import, and once when it finds the
 * cache stale (conker.exe --carve, src/caff_tool.c); the game at start only
 * when a feature that is on needs a file the cache lacks (caff_cache_start;
 * "voice" = the Mouse or Bear cheat unlocked or on, main.c). Unpacking needs
 * the game's own code, so carving runs only before the game runs.
 * The sharper text and buttons are made by the launcher's carve every time
 * and by the game's when they are missing ("sharp", always on in main.c, as
 * the pan and the milk); a carve that doesn't make them keeps the last set
 * when it came from the same packages.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_pieces.h"
#include "map_look.h"
#include "caff.h"
#include "caff_cache.h"
#include "caff_slim.h"
#include "map_files.h"
#include "foot_print.h"
#include "host_path.h"
#include "milk_glass.h"
#include "sharp_gui.h"
#include "texkit.h"

#define CACHE_FORMAT      1
/* The stamp's "inventory": 2 = with the texture name table (to-do 288,
 * 2026-11-26), so every cache from before reads stale to the launcher once
 * and is carved again (the game at start needs neither). */
#define INVENTORY_FORMAT  2
#define INVENTORY_FILE    "inventory.json"  /* in assets\, listed in the stamp */
#define NAMES_FILE        TEXKIT_NAMES_FILE /* likewise; made in the same pass */
#define CAP               1024

typedef struct {
    char feature[32];
    char package[256];
    char resource[256];         /* lips: the prefix before <track>\ */
    char out[256];              /* loose: written under this name instead ("" = resource) */
    int  dev;
    int  lips;                  /* kind "lips" (else "loose") */
    int  milk;                  /* kind "milk": "loose", then milk_glass_make, to MILK_GLASS_OUT */
    int  print;                 /* kind "print": "loose" to out, then foot_print_make */
    int  slim;                  /* kind "slim": the package itself, slimmed; resource = its name in the cache */
} Recipe;

/* Built into the exe; see the top of the file. The packages that hold lip
 * timelines (aid\mpegspeech\<track>\default.cut.bin; 239 tracks, 37 of them
 * in two packages): every level with a speaking scene, and General\Singleplayer. */
#define LIPS(pkg) "voice lips " pkg " aid\\mpegspeech\\\n"
#define BAT(res) "bat loose Level\\HauntedHouse aid\\" res "\n"
#define BATANIM(name) BAT("anim\\characters\\bat\\" name "\\default.rba")
#define OUTFIT(pkg, res) "outfit loose " pkg " aid\\" res "\n"
/* The Weapon Selector's kits (to-do 192): one source level per weapon; _A = <folder><name>\default.rba,
 * _M = Conker's "Multi" weapon animations, _TEX = a held model's texture where it is asked for outside
 * its level (as the outfits'). */
#define WPN(pkg, res) "weapon loose " pkg " aid\\" res "\n"
#define WPN_TEX(pkg, name) "weapon loose " pkg " aid\\texture\\shared_character\\" name \
    "\\default.rba aid\\texture\\shared_background\\" name "\\default.rba\n"
#define WPN_PAN(res) WPN("Level\\TrainingLevel", res)
#define WPN_PAN_A(dir, name) WPN_PAN(dir name "\\default.rba")
#define WPN_SLING(res) WPN("Level\\Windmill", res)
/* The Hangover cheat's clips (to-do 502). */
#define HANG(pkg, res) "hangover loose " pkg " aid\\" res "\n"
#define HANGANIM(name) HANG("Level\\Frontend", "anim\\characters\\conker\\drunk\\" name "\\default.rba")
#define WPN_SLING_A(dir, name) WPN_SLING(dir name "\\default.rba")
/* Photo mode's poses that only some levels hold (to-do 515, src/photo_pose_list.c). */
#define POSE(pkg, name) "pose loose " pkg " aid\\anim\\characters\\conker\\Single\\" name "\\default.rba\n"
#define POSE_HAND(pkg, name) "pose loose " pkg " aid\\anim\\attach\\ConkerHands\\" name "\\default.rba\n"
#define WPN_KNIFE(res) WPN("Level\\BarnArena", res)
#define WPN_KNIFE_A(dir, name) WPN_KNIFE(dir name "\\default.rba")
#define WPN_KNIFE_TEX(name) WPN_TEX("Level\\BarnArena", name)
#define WPN_SNEAK_A(sub, name) WPN("Anims\\Multiplayer", \
    "anim\\characters\\conker\\Class\\Tediz\\Sneaker\\Knife\\" sub name "\\default.rba")
#define WPN_SHOT(res) WPN("Level\\HorrorIntro", res)
#define WPN_SHOT_A(dir, name) WPN_SHOT(dir name "\\default.rba")
#define WPN_SHOT_M(name) WPN_SHOT_A("anim\\characters\\conker\\Weapons\\Shotgun\\Multi\\", name)
#define WPN_SMG(res) WPN("Level\\TankFactory", res)
#define WPN_SMG_A(dir, name) WPN_SMG(dir name "\\default.rba")
#define WPN_SMG_M(name) WPN_SMG_A("anim\\characters\\conker\\Weapons\\Uzi\\Multi\\", name)
#define WPN_SMG_TEX(name) WPN_TEX("Level\\TankFactory", name)
/* The results screen's winner as class select shows him (to-do 463, src/winner_screen.c): class select's
 * poses (a stance and three fidgets a class), the guns' own clips for them and its gun models. */
#define WINNER(res) "winner loose Level\\Mp_Frontend aid\\" res "\n"
#define WINNER_CLIP(dir, name) WINNER("anim\\" dir "\\" name "\\default.rba")
#define WINNER_CLIP4(dir, st, i1, i2, i3) WINNER_CLIP(dir, st) WINNER_CLIP(dir, i1) WINNER_CLIP(dir, i2) WINNER_CLIP(dir, i3)
#define WINNER_POSE(cls, st, i1, i2, i3) WINNER_CLIP4("characters\\conker\\Frontend\\" cls, st, i1, i2, i3)
#define WINNER_GUN(gun, st, i1, i2, i3) WINNER_CLIP4("attach\\Frontend\\" gun, st, i1, i2, i3)
#define WINNER_MODEL1(name) WINNER("bfdmodel\\attach\\Frontend\\" name "\\default.rbm")
#define WINNER_MODEL(name) WINNER_MODEL1(name) WINNER_MODEL1(name "WWII")
#define OUTFIT_TEX(pkg, name) "outfit loose " pkg " aid\\texture\\shared_character\\" name \
    "\\default.rba aid\\texture\\shared_background\\" name "\\default.rba\n"
static const char s_builtin[] =
    "# <feature> loose <package> <resource>  |  <feature> lips <package> <prefix>\n"
    /* Extras' Frying Pan (to-do 44, src/addons.c): the model held as the bat.
     * TrainingLevel's: its .data comes out 13,721 bytes, the cave's 7,857
     * (the .gpu the same); TrainingLevel's is the one seen working in play
     * (2026-11-18). */
    "pan loose Level\\TrainingLevel aid\\bfdmodel\\attach\\FryingPanBound\\default.rbm\n"
    /* The Advanced menu's Multiplayer > Controller tab (to-do 356, controls_menu.cpp):
     * the multiplayer profile page's controller picture (the glow and the lines
     * painted in), its two stick icons and the hologram's scan lines and band
     * (_work\c356\model\README.md). Under names the game never asks for. */
    "ctrlpic loose Level\\Mp_Frontend aid\\texture\\frontend\\controlS\\default.rba "
    "aid\\recomp\\ctrl\\controlS.rba\n"
    "ctrlpic loose Level\\Mp_Frontend aid\\texture\\frontend\\caUpDownLeftRight\\default.rba "
    "aid\\recomp\\ctrl\\move.rba\n"
    "ctrlpic loose Level\\Mp_Frontend aid\\texture\\frontend\\caUpDownRotate\\default.rba "
    "aid\\recomp\\ctrl\\look.rba\n"
    /* The custom multiplayer maps (to-do 444): the worlds' and the rules' packages small enough to load together are added
     * by load_recipes, one for each story level a map file names. The Windmill's picture in the map list: the story's chapter picture nearest to it (the barrel on Windy's hill;
     * no picture on the disc shows the windmill), at a name the game's picture panel can ask for. */
    "maps loose Level\\Frontend aid\\texture\\frontend\\screenshots\\taskscreen11\\default.rba "
    "aid\\texture\\frontend\\MPlevelpictures\\MPWindmill\\default.rba\n"
    /* A custom map's ladders (ladders.c): Conker's own climbing, which no match loads. */
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\climbsladder\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\ladderclimbdown\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\ladderstance\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\ledgeclimb\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\spin_jump\\default.rba\n"
    /* ... and swimming ("drown <water> swim"). */
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\conkswim\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\conkpaddle\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\tread_water\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\swimhelmet\\default.rba\n"
    "maps loose Anims\\Conker aid\\anim\\characters\\conker\\Single\\jump_straight\\default.rba\n"
    /* The HUD Colour screen's preview (to-do 545, hud_colour_menu.cpp): the match HUD's own pictures. */
    "hudpic loose General\\Multiplayer aid\\texture\\userInterface\\RADAR\\default.rba "
    "aid\\recomp\\hud\\radar.rba\n"
    "hudpic loose General\\Multiplayer aid\\texture\\userInterface\\PULSE\\default.rba "
    "aid\\recomp\\hud\\pulse.rba\n"
    "hudpic loose General\\Multiplayer aid\\texture\\userInterface\\invSelectL\\default.rba "
    "aid\\recomp\\hud\\panel_l.rba\n"
    "hudpic loose General\\Multiplayer aid\\texture\\userInterface\\invSelectR\\default.rba "
    "aid\\recomp\\hud\\panel_r.rba\n"
    "hudpic loose General\\Multiplayer aid\\texture\\frontend\\healthMarker\\default.rba "
    "aid\\recomp\\hud\\health.rba\n"
    /* The N64 intro (FrontendTable, to-do 128): what its package lacks and another holds, all in
     * EndArena's: the splinter's model and the chainsaw effects' four pictures. */
    "n64intro loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_pier_splint_1\\default.rbm\n"
    "n64intro loose Level\\EndArena aid\\texture\\globaleffects\\spark_ia\\default.rba\n"
    "n64intro loose Level\\EndArena aid\\texture\\globaleffects\\dusty_inta\\default.rba\n"
    "n64intro loose Level\\EndArena aid\\texture\\globaleffects\\NGLOW_1\\default.rba\n"
    "n64intro loose Level\\EndArena aid\\texture\\globaleffects\\lensflares\\soft_spot_1\\default.rba\n"
    /* Extras' Milk Fix (to-do 45, src/milk_glass.c): the front end's whiskey
     * glass made a glass of milk, at the goblet's changed name. */
    "milk milk Level\\Frontend aid\\bfdmodel\\attach\\effects_models_whiskey_glass_filled\\default.rbm\n"
    /* The Pub Menu's peeing (to-do 296): what a pee asks for that the front end's
     * package lacks (a missing control xml halts the game: probed 2026-11-29).
     * RockSolid's, where drunk Conker pees in the story; the stream's particle
     * from General\Singleplayer, which the menu's level doesn't load. */
    "pee loose Level\\RockSolid aid\\xmldata\\mpControl\\singleplayer\\piss\\default.xmldata.bin\n"
    "pee loose Level\\RockSolid aid\\xmldata\\mpCamera\\singleplayer\\piss\\default.xmldata.bin\n"
    "pee loose Level\\RockSolid aid\\anim\\characters\\conker\\Single\\undoeszip\\default.rba\n"
    "pee loose Level\\RockSolid aid\\anim\\characters\\conker\\Single\\whizz2\\default.rba\n"
    "pee loose Level\\RockSolid aid\\anim\\characters\\conker\\Single\\whizzturn\\default.rba\n"
    "pee loose Level\\RockSolid aid\\texture\\globaleffects\\we_stream\\default.rba\n"
    "pee loose General\\Singleplayer aid\\particle\\character\\fluid\\piss\\default.bin\n"
    /* The Bat mode cheat (to-do 60): ConkerBat (character 0x9A) is only in the
     * mansion's package. Its model, texture, the two xml (a missing one halts)
     * and the 27 animations of its list that exist (characters\bat\...). */
    BAT("bfdmodel\\characters\\ConkerBat\\default.rbm")
    /* Only the mansion's table finds the texture by its name; anywhere else the
     * model's texture is asked for as a loose shared_background file (seen). */
    "bat loose Level\\HauntedHouse aid\\texture\\shared_character\\ConkerBat\\default.rba "
    "aid\\texture\\shared_background\\ConkerBat\\default.rba\n"
    BAT("xmldata\\mpControl\\singleplayer\\bat\\default.xmldata.bin")
    BAT("xmldata\\mpCamera\\singleplayer\\bat\\default.xmldata.bin")
    /* The aim view's sight (left trigger while flying, to-do 317): loaded
     * loose on the first aim outside the mansion; missing, it was drawn as a
     * white full-screen overlay. */
    BAT("texture\\globaleffects\\sights\\batRing\\default.rba")
    BATANIM("batattack") BATANIM("batdead") BATANIM("batfirefly") BATANIM("batflying")
    BATANIM("bathang") BATANIM("batpoint") BATANIM("batrelease") BATANIM("batrelease1")
    BATANIM("batshrug") BATANIM("batswoop") BATANIM("Fall") BATANIM("Hit")
    BATANIM("pointcycle") BATANIM("returnhang") BATANIM("vampireattackcycle")
    BATANIM("vampireattackpt1") BATANIM("vampirecarry") BATANIM("vampirecrawl")
    BATANIM("vampirecrawlstance") BATANIM("vampirefall") BATANIM("vampirefly")
    BATANIM("vampirehitreact") BATANIM("vampirehover") BATANIM("vampireliesdead")
    BATANIM("vampirestakereact") BATANIM("vampireswoop") BATANIM("vampireversefly")
    /* The outfits (to-do 59, src/outfit.c): each outfit's model from its own
     * chapter, for any level. Outside its own level a model's textures are
     * asked for as loose shared_background files (as the bat's): the soldier's
     * five that General\Singleplayer lacks (the names in his model: strings
     * "<name>.tga"), the hunter's hair and face (the hunter and The One carry
     * the rest inside their models or use Singleplayer's). */
    OUTFIT("Level\\BeachRunup", "bfdmodel\\characters\\ConkerWar\\default.rbm")
    OUTFIT_TEX("Level\\BeachRunup", "Cigar_Conker") OUTFIT_TEX("Level\\BeachRunup", "ConkerWar_Boot_Hat")
    OUTFIT_TEX("Level\\BeachRunup", "F_Conker_Main_War.1") OUTFIT_TEX("Level\\BeachRunup", "New_Conker_WBody")
    OUTFIT_TEX("Level\\BeachRunup", "Grunt_Main2")  /* his helmet (white without it) */
    OUTFIT("Level\\HauntedHouse", "bfdmodel\\characters\\ConkerHelsing\\default.rbm")
    OUTFIT_TEX("Level\\HauntedHouse", "ConkerHelsing_Hair.1")
    OUTFIT_TEX("Level\\HauntedHouse", "Conker_HelsingFace.1")
    OUTFIT("Level\\Bank", "bfdmodel\\characters\\ConkerMatrix\\default.rbm")
    /* The accessories (to-do 59 step 4, src/outfit_acc.c): each from a level where
     * he wears it (0.7.0's inventory lists where the game has them). Two name a
     * texture outside their model (seen white without it): the wolf hat's skin and
     * the army helmet's; the cigar's is the soldier's above, the crown's his fur. */
    OUTFIT("Level\\PooCabin", "bfdmodel\\attach\\gasmask\\default.rbm")
    OUTFIT("Level\\InsideSafe", "bfdmodel\\attach\\effects_models_mine_helmet\\default.rbm")
    OUTFIT("Level\\RockSolid", "bfdmodel\\attach\\effects_models_conker_ugga_hat\\default.rbm")
    OUTFIT_TEX("Level\\RockSolid", "1024_WolfSkin")
    OUTFIT("Level\\BeachRunup", "bfdmodel\\attach\\effects_models_army_hat\\default.rbm")
    OUTFIT_TEX("Level\\BeachRunup", "Grunt2_Boot_Hat")
    OUTFIT("Level\\BeachRunup", "bfdmodel\\attach\\effects_models_conker_cigar\\default.rbm")
    OUTFIT("Level\\BankEnd", "bfdmodel\\attach\\effects_models_matrix_sunglasses\\default.rbm")
    OUTFIT("Level\\ThroneRoom", "bfdmodel\\attach\\effects_models_conker_crown\\default.rbm")
    /* The Weapon Selector cheat (to-do 192, src/weapon_select.c, docs/weapon-selector.md):
     * each story weapon's kit from one level that has it, for any level: its two xml
     * (control and camera: a missing one halts the game), the held models, Conker's
     * and the held models' animations, the thrown / fired model, sights and muzzle
     * flashes. The bat is always loaded (General\Singleplayer, Anims\Conker); the frying
     * pan's model is the "pan" feature's above. Textures a held model names outside it
     * are asked for as loose shared_background files outside its level (the outfits'). */
    WPN_PAN("xmldata\\mpControl\\singleplayer\\fryingPan\\default.xmldata.bin")
    WPN_PAN("xmldata\\mpCamera\\singleplayer\\fryingPan\\default.xmldata.bin")
    WPN_PAN_A("anim\\attach\\FryingPan\\", "AFryingPan") WPN_PAN_A("anim\\attach\\FryingPan\\", "FireHold")
    WPN_PAN_A("anim\\attach\\FryingPan\\", "PutBack") WPN_PAN_A("anim\\attach\\FryingPan\\", "stance")
    WPN_PAN_A("anim\\attach\\FryingPan\\", "Takeout") WPN_PAN_A("anim\\attach\\FryingPan\\", "Takeout_Wrist")
    /* The Pee slot's model on the wheel (W-17, the user 2026-12-08: "in 'TrainingLevel - Scene 15' of
     * the cutscene viewer, Conker hands birdy a beer bottle. Try using that first"): Conker's beer
     * bottle from that scene (attach model 0x206) and the two textures it names. */
    WPN_PAN("bfdmodel\\attach\\effects_models_conkers_bottle_right\\default.rbm")
    WPN_TEX("Level\\TrainingLevel", "bottle_glass_refl_2")
    WPN_TEX("Level\\TrainingLevel", "bottle_label_1")
    /* The slingshot (Windy's): the camera file's name is the game's own spelling. */
    WPN_SLING("xmldata\\mpControl\\singleplayer\\catapult\\default.xmldata.bin")
    WPN_SLING("xmldata\\mpCamera\\singleplayer\\cataplult\\default.xmldata.bin")
    WPN_SLING("bfdmodel\\attach\\SPcatapult\\default.rbm")
    WPN_SLING("bfdmodel\\effects\\bullet\\SinglePlayer\\catty_conker\\default.rbm")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\", "catapultin")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\", "catapultout")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\", "catapultrelease")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\", "catapultstance")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\", "rearmscatapult")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\multi\\", "Fire")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\multi\\", "GetOut")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\multi\\", "PutBack")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\multi\\", "RotateL")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\multi\\", "RotateR")
    WPN_SLING_A("anim\\characters\\conker\\Weapons\\Catapult\\multi\\", "Stance")
    WPN_SLING_A("anim\\attach\\Catapult\\", "stance") WPN_SLING_A("anim\\attach\\Catapult\\", "getout")
    WPN_SLING_A("anim\\attach\\Catapult\\", "Fire") WPN_SLING_A("anim\\attach\\Catapult\\", "fireHold")
    WPN_SLING_A("anim\\attach\\Catapult\\", "putback")
    WPN_SLING_A("texture\\globaleffects\\sights\\", "bigsightCatapult")
    WPN_SLING_A("texture\\globaleffects\\", "smallsight1")
    WPN_SLING_A("texture\\globaleffects\\", "conker")   /* its shot's (asked for at the first fire) */
    WPN_SLING_A("texture\\globaleffects\\", "sight_horizon_1")
    WPN_SLING_A("texture\\globaleffects\\", "sight_horizon_2")
    /* The throwing knives (the Barn Boys'). */
    WPN_KNIFE("xmldata\\mpControl\\singleplayer\\knives\\default.xmldata.bin")
    WPN_KNIFE("xmldata\\mpCamera\\singleplayer\\knives\\default.xmldata.bin")
    WPN_KNIFE("bfdmodel\\attach\\knivesleft\\default.rbm")
    WPN_KNIFE("bfdmodel\\attach\\kniferight\\default.rbm")
    WPN_KNIFE("bfdmodel\\attach\\KnifeLeft_bone\\default.rbm")
    WPN_KNIFE("bfdmodel\\attach\\KnifeRight_bone\\default.rbm")
    WPN_KNIFE("bfdmodel\\attach\\effects_models_conker_knife_throw\\default.rbm")
    WPN_KNIFE("bfdmodel\\effects\\effects_models_knife_throw\\default.rbm")
    WPN_KNIFE_TEX("Knife_1")
    WPN_KNIFE_A("anim\\characters\\conker\\Single\\", "knifeout")
    WPN_KNIFE_A("anim\\characters\\conker\\Single\\", "knifewait")
    WPN_KNIFE_A("anim\\characters\\conker\\Single\\", "throwknife")
    WPN_KNIFE_A("anim\\characters\\conker\\Single\\", "knifeputback")
    WPN_KNIFE_A("anim\\characters\\conker\\Weapons\\Knife\\", "GetOut")
    WPN_KNIFE_A("anim\\characters\\conker\\Weapons\\Knife\\", "Stance")
    WPN_KNIFE_A("anim\\characters\\conker\\Weapons\\Knife\\", "RotateL")
    WPN_KNIFE_A("anim\\characters\\conker\\Weapons\\Knife\\", "RotateR")
    WPN_KNIFE_A("anim\\characters\\conker\\Weapons\\Knife\\", "PutBack")
    WPN_KNIFE_A("anim\\characters\\conker\\Weapons\\Knife\\", "Throw")
    WPN_KNIFE_A("anim\\attach\\Knife\\Left\\", "Stance") WPN_KNIFE_A("anim\\attach\\Knife\\Left\\", "FireHold")
    WPN_KNIFE_A("anim\\attach\\Knife\\Left\\", "GetOut") WPN_KNIFE_A("anim\\attach\\Knife\\Left\\", "PutBack")
    WPN_KNIFE_A("anim\\attach\\Knife\\Right\\", "Throw") WPN_KNIFE_A("anim\\attach\\Knife\\Right\\", "FireHold")
    WPN_KNIFE_A("anim\\attach\\Knife\\Right\\", "GetOut") WPN_KNIFE_A("anim\\attach\\Knife\\Right\\", "PutBack")
    /* The knives (and the toilet paper) on the move (stage 3, the user's "Yes, use those"): the
     * multiplayer Sneaker's knife walk, run and strafes, its throwing set and its stabbing set, from
     * the multiplayer animations (Conker's animation table names them; weapon_select.c legs_for). */
    WPN_SNEAK_A("Throw\\", "Walk") WPN_SNEAK_A("Throw\\", "Run") WPN_SNEAK_A("Throw\\", "WalkBack")
    WPN_SNEAK_A("Throw\\", "RunBack") WPN_SNEAK_A("Throw\\", "SideWalkL") WPN_SNEAK_A("Throw\\", "SideWalkR")
    WPN_SNEAK_A("Throw\\", "SideRunL") WPN_SNEAK_A("Throw\\", "SideRunR")
    WPN_SNEAK_A("", "Walk") WPN_SNEAK_A("", "Run") WPN_SNEAK_A("", "WalkBack") WPN_SNEAK_A("", "RunBack")
    WPN_SNEAK_A("", "SideWalkL") WPN_SNEAK_A("", "SideWalkR") WPN_SNEAK_A("", "SideRunL")
    WPN_SNEAK_A("", "SideRunR")
    /* The shotgun (Spooky's blunderbuss). */
    WPN_SHOT("xmldata\\mpControl\\singleplayer\\shotgun\\default.xmldata.bin")
    WPN_SHOT("xmldata\\mpCamera\\singleplayer\\shotgun\\default.xmldata.bin")
    WPN_SHOT("bfdmodel\\attach\\Blunderbuss\\default.rbm")
    WPN_SHOT_A("anim\\characters\\conker\\Single\\", "conkshotgunreload")
    WPN_SHOT_A("anim\\characters\\conker\\Single\\", "conkshotgunstance")
    WPN_SHOT_A("anim\\characters\\conker\\Weapons\\Shotgun\\", "shotgunputback")
    WPN_SHOT_A("anim\\characters\\conker\\Weapons\\Shotgun\\", "shotguntakeout")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\general\\", "mode_change")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\general\\", "mode_change_back")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\general\\", "Stance_holster")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\singleshot\\", "bowhail2")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\singleshot\\", "fire")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\singleshot\\", "firehold")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\singleshot\\", "FireReload")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\singleshot\\", "getout")
    WPN_SHOT_A("anim\\attach\\Blunderbuss\\singleshot\\", "putback")
    WPN_SHOT_M("Fire") WPN_SHOT_M("getout") WPN_SHOT_M("JumpPt1") WPN_SHOT_M("JumpPt2") WPN_SHOT_M("JumpPt3")
    WPN_SHOT_M("putback") WPN_SHOT_M("reload") WPN_SHOT_M("rotateL") WPN_SHOT_M("rotateR") WPN_SHOT_M("run")
    WPN_SHOT_M("runback") WPN_SHOT_M("siderunL") WPN_SHOT_M("siderunR") WPN_SHOT_M("sidewalkL")
    WPN_SHOT_M("sidewalkR") WPN_SHOT_M("stance") WPN_SHOT_M("walk") WPN_SHOT_M("walkback")
    WPN_SHOT_A("texture\\globaleffects\\sights\\", "screen_blur_round_1")
    WPN_SHOT_A("texture\\globaleffects\\", "laser_beam_1_091099")      /* its sight line (asked for in Windy) */
    WPN_SHOT_A("texture\\globaleffects\\", "pointglow_circular_intensity_64x64")
    /* The laser's glow on a character it hits (picture 0x015; the crossbow's too): without it the game
     * made a 4x4 stand-in, a red square (W-9, user 2026-12-07). */
    WPN_SHOT_A("texture\\globaleffects\\", "pointglow_star_inten")
    /* The SMG (It's War's); its muzzle flashes serve the shotgun too, the slingshot's sight the
     * knives (one file, one recipe). */
    WPN_SMG("xmldata\\mpControl\\singleplayer\\uzi\\default.xmldata.bin")
    WPN_SMG("xmldata\\mpCamera\\singleplayer\\uzi\\default.xmldata.bin")
    WPN_SMG("bfdmodel\\attach\\SPUzi\\default.rbm")
    WPN_SMG("bfdmodel\\effects\\bullet\\SinglePlayer\\single_player_uzi\\default.rbm")
    WPN_SMG_TEX("Uzi_1") WPN_SMG_TEX("Gunflash_3")
    WPN_SMG_A("anim\\attach\\SPUzi\\", "CSfirehold") WPN_SMG_A("anim\\attach\\SPUzi\\", "firehold")
    WPN_SMG_A("anim\\attach\\SPUzi\\", "getout") WPN_SMG_A("anim\\attach\\SPUzi\\", "GetOut_Wrist")
    WPN_SMG_A("anim\\attach\\SPUzi\\", "idle") WPN_SMG_A("anim\\attach\\SPUzi\\", "idle2")
    WPN_SMG_A("anim\\attach\\SPUzi\\", "idle3") WPN_SMG_A("anim\\attach\\SPUzi\\", "putback")
    WPN_SMG_A("anim\\attach\\SPUzi\\", "stance")
    WPN_SMG_M("conk_hitgunfire") WPN_SMG_M("CSstance") WPN_SMG_M("fire") WPN_SMG_M("getout")
    WPN_SMG_M("idle") WPN_SMG_M("idle2") WPN_SMG_M("idle3") WPN_SMG_M("jumpPt1") WPN_SMG_M("jumpPt2")
    WPN_SMG_M("jumpPt3") WPN_SMG_M("putback") WPN_SMG_M("reload") WPN_SMG_M("rotateL") WPN_SMG_M("rotateR")
    WPN_SMG_M("run") WPN_SMG_M("runback") WPN_SMG_M("runback_fire") WPN_SMG_M("runfire")
    WPN_SMG_M("siderunl") WPN_SMG_M("siderunl_fire") WPN_SMG_M("siderunR") WPN_SMG_M("siderunR_fire")
    WPN_SMG_M("sidewalkl") WPN_SMG_M("sidewalkl_fire") WPN_SMG_M("sidewalkr") WPN_SMG_M("sidewalkr_fire")
    WPN_SMG_M("stance") WPN_SMG_M("stance2") WPN_SMG_M("stanceholster") WPN_SMG_M("stancenoweapon")
    WPN_SMG_M("stance_cs") WPN_SMG_M("walk") WPN_SMG_M("walkback") WPN_SMG_M("walkbackfire")
    WPN_SMG_M("walkfire")
    WPN_SMG_A("texture\\globaleffects\\", "flash6") WPN_SMG_A("texture\\globaleffects\\", "flash7")
    WPN_SMG_A("texture\\globaleffects\\", "flash8") WPN_SMG_A("texture\\globaleffects\\", "flash9")
    WPN_SMG_A("texture\\globaleffects\\", "bigflash1") WPN_SMG_A("texture\\globaleffects\\", "sight_2")
    WPN_SMG_A("texture\\globaleffects\\sights\\", "conkerUziSight")
    WPN_SMG_A("texture\\globaleffects\\sights\\", "fire_cone_vertical_1")
    WPN_SMG_A("texture\\globaleffects\\sights\\", "fire_cone_horizontal_1")
    /* The flaming slingshot (It's War's TNT, Harbour): its control xml and its own held model; the camera file and the animations are the slingshot's. */
    WPN("Level\\Harbour", "bfdmodel\\effects\\ballexplo\\default.rbm")
    WPN("Level\\Harbour", "xmldata\\mpControl\\singleplayer\\flamingCatapult\\default.xmldata.bin")
    WPN("Level\\Harbour", "bfdmodel\\attach\\catapult\\default.rbm")
    /* The toilet paper (the Great Mighty Poo's bog roll): three held / thrown models carry their texture (0.36 MB of the graphics pool each). */
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\bogrollaway\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\bogrollcycle\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\bogrollout\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\bogrollthrow\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\multi\\GetOut\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\multi\\PutBack\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\multi\\RotateL\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\multi\\RotateR\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\multi\\Stance\\default.rba")
    WPN("Level\\PooBoss", "anim\\characters\\Conker\\Weapons\\BogRoll\\multi\\Throw\\default.rba")
    WPN("Level\\PooBoss", "bfdmodel\\attach\\bogroll\\default.rbm")
    WPN("Level\\PooBoss", "bfdmodel\\attach\\effects_models_bog_roll_thrown\\default.rbm")
    WPN("Level\\PooBoss", "anim\\characters\\conker\\Single\\throw\\default.rba")
    WPN("Level\\PooBoss", "bfdmodel\\attach\\bogroll_bone\\default.rbm")
    WPN("Level\\PooBoss", "anim\\attach\\BogRoll\\FireHold\\default.rba")
    WPN("Level\\PooBoss", "anim\\attach\\BogRoll\\GetOut\\default.rba")
    WPN("Level\\PooBoss", "anim\\attach\\BogRoll\\PutBack\\default.rba")
    WPN("Level\\PooBoss", "anim\\attach\\BogRoll\\Stance\\default.rba")
    WPN("Level\\PooBoss", "anim\\attach\\BogRoll\\Throw\\default.rba")
    WPN("Level\\PooBoss", "xmldata\\mpControl\\singleplayer\\bogroll\\default.xmldata.bin")
    WPN("Level\\PooBoss", "xmldata\\mpCamera\\singleplayer\\bogroll\\default.xmldata.bin")
    WPN("Level\\PooBoss", "texture\\globaleffects\\BogRoll_Bit\\default.rba")
    WPN("Level\\PooBoss", "texture\\globaleffects\\sights\\conkerPooSight\\default.rba")
    /* The bazooka carried on foot (It's War's beach run-up). */
    WPN("Level\\BeachRunup", "anim\\attach\\Bazooka\\multi\\FireHold\\default.rba")
    WPN("Level\\BeachRunup", "anim\\attach\\Bazooka\\multi\\GetOut\\default.rba")
    WPN("Level\\BeachRunup", "anim\\attach\\Bazooka\\multi\\PutBack\\default.rba")
    WPN("Level\\BeachRunup", "anim\\attach\\Bazooka\\multi\\Run\\default.rba")
    WPN("Level\\BeachRunup", "anim\\attach\\Bazooka\\multi\\Stance\\default.rba")
    WPN("Level\\BeachRunup", "xmldata\\mpCamera\\singleplayer\\walkingBazooka\\default.xmldata.bin")
    WPN("Level\\BeachRunup", "xmldata\\mpControl\\singleplayer\\walkingBazooka\\default.xmldata.bin")
    WPN("Level\\BeachRunup", "bfdmodel\\attach\\bazooka_shell\\default.rbm")
    WPN("Level\\BeachRunup", "texture\\globaleffects\\sights\\bigsight8\\default.rba")
    /* Its sight (picture 0x2C1 for kinds 0x0C / 0x16): not in BeachRunup; without it a green square (W-8). */
    WPN("Level\\Canyon", "texture\\globaleffects\\sights\\conkerBzkaSight\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\conk_rest\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\Fire\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\GetOut\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\GunAwayStance\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\JumpPt2\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\JumpPt3\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\PutBack\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\RotateL\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\RotateR\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\Run\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\RunBack\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\SideRunL\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\SideRunR\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\SideWalkL\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\SideWalkR\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\Stance\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\Walk\\default.rba")
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Weapons\\Bazooka\\Multi\\WalkBack\\default.rba")
    WPN("Level\\BeachRunup", "bfdmodel\\attach\\bazooka\\default.rbm")
    /* Van Helsing's crossbow (Spooky). */
    WPN("Level\\HorrorIntro", "anim\\characters\\Conker\\Weapons\\VanHelsingCrossbow\\singleshot\\knuckles\\default.rba")
    WPN("Level\\HorrorIntro", "bfdmodel\\attach\\VanHelsingCrossbow\\default.rbm")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\general\\mode_change\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\general\\mode_change_back\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\general\\Stance_holster\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\bowchucked\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\Fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\firehold\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\GetOut\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\Idle\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\Idle2\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\PutBack\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\Reload\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\rapid\\Stance\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\singleshot\\bowhail2\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\singleshot\\fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\singleshot\\getout\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\attach\\VanHelsingCrossbow\\singleshot\\putback\\default.rba")
    WPN("Level\\HorrorIntro", "xmldata\\mpCamera\\singleplayer\\VanHelsingCrossbow\\default.xmldata.bin")
    WPN("Level\\HorrorIntro", "xmldata\\mpControl\\singleplayer\\VanHelsingCrossbow\\default.xmldata.bin")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\general\\barrel_idle\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\general\\Holster_Idle\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\general\\mode_change\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\general\\mode_change_back\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\general\\stance_barrel\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\general\\Stance_holster\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\bowchucked\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\getout\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Idle\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Idle2\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\JumpPt1\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\JumpPt2\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\JumpPt3\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\PutBack\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Reload\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\RotateL\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\RotateR\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Run\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\RunBack\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\RunBack_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Run_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideRunL\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideRunR\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideRun_L_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideRun_R_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideWalkL\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideWalkL_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideWalkR\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\SideWalkR_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Stance\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\stance_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\Walk\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\WalkBack\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\walkback_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\rapidfire\\walk_fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\conkhail2\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\Fire\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\getout\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\idle\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\putback\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\reload\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\rotateL\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\rotateR\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\run\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\runback\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\siderunL\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\siderunR\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\sidewalkL\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\sidewalkR\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\stance\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\walk\\default.rba")
    WPN("Level\\HorrorIntro", "anim\\characters\\conker\\Weapons\\VanHelsingCrossbow\\singleshot\\walkback\\default.rba")
    WPN("Level\\HorrorIntro", "bfdmodel\\attach\\Van_Helsing_Crossbow_arrow\\default.rbm")
    WPN("Level\\HorrorIntro", "bfdmodel\\attach\\Van_Helsing_Crossbow_fire_brand\\default.rbm")
    /* Asked for outside their levels (scripts/test/debug-console/weapon/misses.py, the field 2026-12-07): the walking bazooka holds the
     * multiplayer WWII bazooka model, its rocket leaves a trail and its explosion (as the crossbow's fire brand's) is 32 frames of
     * smoke; the pee drips. */
    WPN("Level\\BeachRunup", "bfdmodel\\attach\\MPBazookaWWII\\default.rbm")
    WPN("Level\\BeachRunup", "texture\\globaleffects\\generic_trail_1\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315004\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315007\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315010\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315013\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315016\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315019\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315022\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315025\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315028\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315031\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315034\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315037\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315040\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315043\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315046\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315049\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315052\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315055\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315058\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315061\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315064\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315067\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315070\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315073\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315076\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315079\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315082\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315085\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315088\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315091\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315094\\default.rba")
    WPN("Level\\HorrorIntro", "texture\\globaleffects\\explosionSmoke\\RE315097\\default.rba")
    WPN("Level\\RockSolid", "texture\\globaleffects\\wee_drip_1\\default.rba")
    WPN("Level\\RockSolid", "texture\\globaleffects\\wee_drip_2\\default.rba")
    WPN("Level\\RockSolid", "texture\\globaleffects\\wee_drip_3\\default.rba")
    /* The pee on the move (the "pee" feature has the standing pee only): its walk, turns and side
     * steps (Rock Solid's; its Stand only the front end has). The slingshot's shot asks for "ciggy". */
    WPN("Level\\RockSolid", "anim\\characters\\conker\\drunk\\Pissing\\Walk\\default.rba")
    WPN("Level\\RockSolid", "anim\\characters\\conker\\drunk\\Pissing\\WalkBack\\default.rba")
    WPN("Level\\RockSolid", "anim\\characters\\conker\\drunk\\Pissing\\RotateL\\default.rba")
    WPN("Level\\RockSolid", "anim\\characters\\conker\\drunk\\Pissing\\RotateR\\default.rba")
    WPN("Level\\RockSolid", "anim\\characters\\conker\\drunk\\Pissing\\SideWalkL\\default.rba")
    WPN("Level\\RockSolid", "anim\\characters\\conker\\drunk\\Pissing\\SideWalkR\\default.rba")
    WPN("Level\\Frontend", "anim\\characters\\conker\\drunk\\Pissing\\Stand\\default.rba")
    WPN("Level\\Harbour", "texture\\globaleffects\\ciggy\\default.rba")
    /* Conker shaken by the walking bazooka's own blast nearby. */
    WPN("Level\\BeachRunup", "anim\\characters\\conker\\Class\\MiscActions\\Explosion\\ExplosionShake_DemolisherBazooka\\default.rba")
    /* The Vault suit (the Heist's last fight): the suit character EnvironmentSuit (0x82, Conker inside;
     * 0.5 MB of the graphics pool), his suit moves and punches, its two xml. */
    WPN("Level\\EndArena", "xmldata\\mpCamera\\singleplayer\\environmentsuit\\default.xmldata.bin")
    WPN("Level\\EndArena", "xmldata\\mpControl\\singleplayer\\environmentsuit\\default.xmldata.bin")
    WPN("Level\\EndArena", "bfdmodel\\characters\\EnvironmentSuit\\default.rbm")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirocrouch\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirogethit\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirojump\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirolook\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviropunch1\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviropunch2\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviropunch3\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviropunch4\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirostance\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirostatic\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirosweep\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirosweeptwitch\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviroswim\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\envirowalk\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviro_beginspin\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviro_getup\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviro_holdstail\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviro_spinscrape\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\enviro_spinthrow\\default.rba")
    /* ... its run, side steps, turns and falls (asked for as he moves). */
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\env_dead1\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\env_dead2\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\env_deadgetup\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\env_fallsdead\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\env_walkbackwards\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\getawaybitch\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\rotateL\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\rotateR\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\Run\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\RunBack\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\SideRunL\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\SideRunR\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\SideWalkL\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\SideWalkR\\default.rba")
    WPN("Level\\EndArena", "anim\\characters\\conker\\EndArena\\WalkBack\\default.rba")
    /* Photo mode's poses (to-do 515): one level each that has the clip. */
    POSE("Level\\CogLand", "waves")
    POSE("Level\\BankEntrance", "shrugs")
    POSE("Level\\BankEntrance", "fingerpoint")
    POSE("Level\\BarnArena", "headscratch")
    POSE("Level\\BeachRunup", "conkstaycower")
    POSE("Level\\RockSolid", "dance1")
    POSE("Level\\RockSolid", "dance2")
    POSE("Level\\RockSolid", "dance3")
    POSE("Level\\EndArena", "hungoverstance")
    POSE("Level\\Bank", "matrixstance2")
    /* ... and the fingers of three of them. */
    POSE_HAND("Level\\BarnArena", "RHEADSCRATCH")
    POSE_HAND("Level\\BarnArena", "LHEADSCRATCH")
    POSE_HAND("Level\\EndArena", "RHUNGOVER")
    POSE_HAND("Level\\EndArena", "LHUNGOVER")
    POSE_HAND("Level\\BankEntrance", "RFINGERPOINT")
    POSE_HAND("Level\\BankEntrance", "LFINGERPOINT")
    /* The Hangover cheat (to-do 502): the drunk / hungover walk's clips, which only ~8 levels hold (the front
     * end has them all; the two DRUNKSTAND hands only the field). */
    HANGANIM("hangoverwalk") HANGANIM("hangoverwalkholdhead") HANGANIM("drunkwalk") HANGANIM("drunkwalk2")
    HANGANIM("drunkstance") HANGANIM("drunkstance1") HANGANIM("drunkstance2") HANGANIM("drunkstancestumble")
    HANGANIM("drunkstand") HANGANIM("drunkstumble") HANGANIM("drunkstumble2") HANGANIM("drunkwobble")
    HANGANIM("drunklegshake") HANGANIM("drunkenjump") HANGANIM("drunkenpunch") HANGANIM("drunkvomit")
    HANG("Level\\Frontend", "anim\\attach\\ConkerHands\\LDRUNKWOBBLE\\default.rba")
    HANG("Level\\Frontend", "anim\\attach\\ConkerHands\\RDRUNKWOBBLE\\default.rba")
    HANG("Level\\TrainingLevel", "anim\\attach\\ConkerHands\\LDRUNKSTAND\\default.rba")
    HANG("Level\\TrainingLevel", "anim\\attach\\ConkerHands\\RDRUNKSTAND\\default.rba")
    /* The winner on the results screen with class select's poses and guns (to-do 463): Level\Mp_Frontend
     * alone has them. The clips are those class select's table 0x00747D88 and the guns' clip tables
     * (0x0007D0C0) name; a gun's model comes in the future's look and the old war's. */
    WINNER_POSE("Demolisher", "stance", "idle", "idle2", "idle3")
    WINNER_CLIP("characters\\conker\\Frontend\\Demolisher", "idle4")
    WINNER_POSE("Grunt", "Stance", "Idle", "Idle2", "Idle3")
    WINNER_POSE("Grunt", "SQ_stance", "SQ_Idle", "SQ_Idle2", "SQ_Idle3")
    WINNER_POSE("Grunt", "TedWW11_stance", "TedWW11_idle", "TedWW11_idle2", "TedWW11_idle3")
    WINNER_POSE("Grunt", "ww11sq_stance", "ww11sq_idle", "ww11sq_idle2", "ww11sq_idle3")
    WINNER_POSE("poisoner", "stance", "idle", "idle2", "idle3")
    WINNER_POSE("poisoner", "ww11_stance", "ww11_idle", "ww11_idle2", "ww11_idle3")
    WINNER_CLIP("characters\\conker\\Frontend\\poisoner", "SQ_Idle")
    WINNER_POSE("SharpShooter", "Stance", "Idle", "Idle2", "Idle3")
    WINNER_POSE("SharpShooter", "ww11stance", "ww11idle", "ww11idle2", "ww11idle3")
    WINNER_POSE("SkyJockey", "stance", "idle", "idle2", "idle3")
    WINNER_POSE("SkyJockey", "ww11_stance", "ww11_idle", "ww11_idle2", "ww11_idle3")
    WINNER_POSE("Sneaker", "stance", "idle", "idle2", "idle3")
    WINNER_POSE("Sneaker", "WW11_stance", "WW11_idle", "WW11_idle2", "WW11_idle3")
    WINNER_POSE("Sneaker", "ww11sq_stance", "ww11sq_idle", "ww11sq_idle2", "ww11sq_idle3")
    WINNER_GUN("MPBazooka", "stance", "idle", "idle2", "idle3")
    WINNER_GUN("MPGrenade", "stance", "idle", "idle2", "idle3")
    WINNER_CLIP("attach\\Frontend\\MPGrenade", "idle4")
    WINNER_GUN("MPUzi", "stance", "Idle", "idle2", "idle3")
    WINNER_GUN("MPUzi", "SQ_stance", "SQ_Idle", "SQ_Idle2", "SQ_Idle3")
    WINNER_GUN("MPchemicalThrower", "Stance", "idle", "idle2", "idle3")
    WINNER_GUN("MPchemicalThrower", "ww11_stance", "ww11_idle", "ww11_idle2", "ww11_idle3")
    WINNER_CLIP("attach\\Frontend\\MPchemicalThrower", "SQ_Idle")
    WINNER_GUN("MPSniperRifle", "w11stance", "w11idle", "w11idle2", "w11idle3")
    WINNER_CLIP("attach\\Frontend\\MPSniperRifle", "Stance")
    WINNER_CLIP("attach\\Frontend\\MPSniperRifle", "FireHold")
    WINNER_GUN("MPDoublePistols\\Left", "stance", "idle", "idle2", "Idle3")
    WINNER_GUN("MPDoublePistols\\Left", "ww11_stance", "ww11_idle", "ww11_idle2", "ww11_idle3")
    WINNER_GUN("MPDoublePistols\\Right", "stance", "idle", "Idle2", "Idle3")
    WINNER_GUN("MPDoublePistols\\Right", "ww11_stance", "ww11_idle", "ww11_idle2", "ww11_idle3")
    WINNER_GUN("MPLightSabre", "stance", "idle", "idle2", "idle3")
    WINNER_CLIP("attach\\Frontend\\MPLightSabre", "ww11sq_stance")
    WINNER_GUN("MPKatana", "stance", "ww11_stance", "ww11_idle2", "ww11sq_stance")
    WINNER_MODEL("MPGrenade") WINNER_MODEL("MPgas_Grenade") WINNER_MODEL("MPmag_Grenade")
    WINNER_MODEL("MPsmoke_Grenade") WINNER_MODEL("MPstun_Grenade") WINNER_MODEL("MPnapalm_Grenade")
    WINNER_MODEL("MPKnife") WINNER_MODEL("MPBazooka") WINNER_MODEL("MPFauster")
    WINNER_MODEL("MPHackingDevice") WINNER_MODEL("MPMidi_Gun") WINNER_MODEL("MPSniper_Rifle")
    WINNER_MODEL("MPMagnum") WINNER_MODEL("MPPistol") WINNER_MODEL("MPUzi")
    WINNER_MODEL("MPGrenade_Launcher") WINNER_MODEL("MPchemical_thrower") WINNER_MODEL("MPRepairGun")
    WINNER_MODEL("MPSnoopCameraController") WINNER_MODEL("MPMediGun")
    WINNER_MODEL1("MPLightSabre") WINNER_MODEL1("MPKatana")
    LIPS("General\\Singleplayer")
    LIPS("Level\\BankEnd") LIPS("Level\\BankEntranceAtNight") LIPS("Level\\BankEntrance")
    LIPS("Level\\BarnArena") LIPS("Level\\BarnInside") LIPS("Level\\BarnOutside")
    LIPS("Level\\BeachRunup") LIPS("Level\\BladeBoardroom") LIPS("Level\\BoilerRoom")
    LIPS("Level\\BrontoCavern") LIPS("Level\\BullPaddock") LIPS("Level\\Canyon")
    LIPS("Level\\CogLand") LIPS("Level\\DinoArena") LIPS("Level\\DogFish")
    LIPS("Level\\EndArena") LIPS("Level\\Frontend") LIPS("Level\\GenericCutscenes")
    LIPS("Level\\Harbour") LIPS("Level\\HauntedHouse") LIPS("Level\\Hell")
    LIPS("Level\\HorrorIntro") LIPS("Level\\InsideSafe") LIPS("Level\\Lab")
    LIPS("Level\\LiftTunnel") LIPS("Level\\PooBoss") LIPS("Level\\PooCabin")
    LIPS("Level\\RaptorNestFlooded") LIPS("Level\\RaptorNest") LIPS("Level\\RockSolid")
    LIPS("Level\\TankFactory") LIPS("Level\\TankTunnel") LIPS("Level\\ThroneRoom")
    LIPS("Level\\TrainingCave") LIPS("Level\\TrainingLevel") LIPS("Level\\UBend")
    LIPS("Level\\VolcanoInside") LIPS("Level\\VolcanoRace") LIPS("Level\\WarBoss")
    LIPS("Level\\WindmillAtNight") LIPS("Level\\WindmillExploded") LIPS("Level\\Windmill");
#undef LIPS

/* Where a recipe's output goes, below assets\. */
static const char *recipe_out(const Recipe *r)
{
    return r->lips ? CAFF_LIPS_FILE : r->milk ? MILK_GLASS_OUT : r->out[0] ? r->out : r->resource;
}

/* ── Small helpers ─────────────────────────────────────────────────────── */

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n--)
        h = (h ^ *b++) * 0x100000001B3ull;
    return h;
}

#define FNV_START 0xCBF29CE484222325ull

static int to_wide(const char *u, HOST_CHAR *w, int cap)
{
    return host_from_narrow(CP_UTF8, 0, u, -1, w, cap) > 0;
}

static void to_utf8(const HOST_CHAR *w, char *u, int cap)
{
    if (!host_to_narrow(CP_UTF8, 0, w, -1, u, cap, NULL, NULL))
        u[0] = 0;
}

static int file_size_u(const char *path, uint64_t *size)
{
    HOST_CHAR w[CAP];
    WIN32_FILE_ATTRIBUTE_DATA a;

    if (!to_wide(path, w, CAP) || !host_attributes_ex(w, GetFileExInfoStandard, &a)
        || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return 0;
    *size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    return 1;
}

static int exists_u(const char *path)
{
    uint64_t s;
    return file_size_u(path, &s);
}

static void delete_u(const char *path)
{
    HOST_CHAR w[CAP];
    if (to_wide(path, w, CAP))
        host_delete_file(w);
}

#ifndef _WIN32
#include <dirent.h>
/* Linux tells "Level/windmill" from "Level/Windmill", a map's text (written on Windows) need not: each part of the path
 * below the game's folder as the disc spells it. 1 = found, path changed in place. */
static int as_on_disc(char *path, size_t fixed)
{
    char *p, *e;
    for (p = path; *p; p++)
        if (*p == '\\')
            *p = '/';
    for (p = path + fixed; *p == '/'; p = e) {
        const size_t len = strcspn(++p, "/");
        struct dirent *d;
        DIR *dir;
        int found = 0;
        e = p + len;
        p[-1] = 0;
        dir = opendir(path);
        p[-1] = '/';
        while (dir && !found && (d = readdir(dir)) != NULL)
            if (strlen(d->d_name) == len && !_strnicmp(d->d_name, p, len)) {
                memcpy(p, d->d_name, len);
                found = 1;
            }
        if (dir)
            closedir(dir);
        if (!found)
            return 0;
    }
    return exists_u(path);
}
#endif

int caff_resolve_package(const char *game, const char *name, char *out, size_t cap)
{
    static const char *const forms[] = {
        "%s\\dvddata\\aid\\zpackage\\%s\\default.rbm",
        "%s\\dvddata\\aid\\%s\\default.rbm",
        "%s\\dvddata\\aid\\%s\\default.rba",
        "%s\\dvddata\\aid\\texture\\%s\\default.rba",
    };
    char n[CAP];
    size_t i, len = strlen(name);

    if (exists_u(name) || (len > 4 && (!_stricmp(name + len - 4, ".rbm")
                                       || !_stricmp(name + len - 4, ".rba")))) {
        snprintf(out, cap, "%s", name);
        return exists_u(out);
    }
    snprintf(n, sizeof n, "%s", name);
    for (i = 0; n[i]; i++)
        if (n[i] == '/')
            n[i] = '\\';
    for (i = 0; i < sizeof forms / sizeof *forms; i++) {
        snprintf(out, cap, forms[i], game, n);
        if (exists_u(out))
            return 1;
#ifndef _WIN32
        if (as_on_disc(out, strlen(game)))
            return 1;
#endif
    }
    return 0;
}

/* ── Recipes ───────────────────────────────────────────────────────────── */

static int parse_recipes(const char *text, int dev, Recipe **list, int *n, int *cap)
{
    const char *p = text;

    while (*p) {
        char line[CAP], kind[16];
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        int fields;
        Recipe r;

        if (len >= sizeof line)
            len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        p = e ? e + 1 : p + strlen(p);
        if (line[0] == '#' || strspn(line, " \t\r") == strlen(line))
            continue;
        memset(&r, 0, sizeof r);
        fields = sscanf(line, "%31s %15s %255s %255s %255s", r.feature, kind, r.package, r.resource,
                        r.out);
        if (fields < 4 || (strcmp(kind, "loose") && strcmp(kind, "lips") && strcmp(kind, "milk") && (strcmp(kind, "print") || fields != 5)
                           && (strcmp(kind, "slim") || !caff_slim_drops(r.package, r.resource, NULL)))
            || _strnicmp(r.resource, "aid\\", 4)
            || (fields == 5 && ((strcmp(kind, "loose") && strcmp(kind, "print")) || _strnicmp(r.out, "aid\\", 4)))) {
            fprintf(stderr, "[CAFF] recipe not understood, skipped: %s\n", line);
            continue;
        }
        r.dev = dev;
        r.lips = !strcmp(kind, "lips");
        r.milk = !strcmp(kind, "milk");
        r.print = !strcmp(kind, "print");
        r.slim = !strcmp(kind, "slim");
        if (*n == *cap) {
            int c = *cap ? *cap * 2 : 16;
            Recipe *nl = realloc(*list, (size_t)c * sizeof *nl);
            if (!nl)
                return -1;
            *list = nl;
            *cap = c;
        }
        (*list)[(*n)++] = r;
    }
    return 0;
}

/* Is this recipe's feature on (the game at start)? Developer recipes always. */
static int feature_on(const Recipe *r, int (*on)(const char *))
{
    return r->dev || (on && on(r->feature));
}

/* What bursts, flies about and stays on the walls (bullet marks, chips, droplets, footprints), out of the levels that have it: a weapon or a character on
 * another level draws these by name, and without the file it was a grey square or a light bulb (seen 2026-12-29). Only asked for where the level's own
 * packages lack one. */
static const char s_builtin3[] =
    /* honey and snot underfoot: no multiplayer map has them, so only the story's boot was made (foot_print.c) */
    "maps loose General\\Singleplayer aid\\texture\\globaleffects\\footprints\\footprint_boot_honey\\default.rba\n"
    "maps print General\\Multiplayer aid\\texture\\globaleffects\\footprints\\footprint_mud\\default.rba aid\\texture\\globaleffects\\footprints\\footprint_honey\\default.rba\n"
    "maps print General\\Multiplayer aid\\texture\\globaleffects\\footprints\\footprint_paw_mud\\default.rba aid\\texture\\globaleffects\\footprints\\footprint_paw_honey\\default.rba\n"
    "maps loose General\\Singleplayer aid\\texture\\globaleffects\\footprints\\footprint_boot_snot\\default.rba\n"
    "maps print General\\Multiplayer aid\\texture\\globaleffects\\footprints\\footprint_mud\\default.rba aid\\texture\\globaleffects\\footprints\\footprint_snot\\default.rba\n"
    "maps print General\\Multiplayer aid\\texture\\globaleffects\\footprints\\footprint_paw_mud\\default.rba aid\\texture\\globaleffects\\footprints\\footprint_paw_snot\\default.rba\n"
    /* the Mule 52 on a custom map (custom_maps.c mule_prepare): its engines' flames, tank and cockpit, and the dust under it */
    "maps loose TimeZone\\Future aid\\texture\\shared_character\\JetNoise2\\default.rba aid\\texture\\shared_background\\JetNoise2\\default.rba\n"
    "maps loose TimeZone\\Future aid\\texture\\shared_character\\JetGrad2\\default.rba aid\\texture\\shared_background\\JetGrad2\\default.rba\n"
    "maps loose TimeZone\\Future aid\\texture\\shared_character\\Fueltank_1\\default.rba aid\\texture\\shared_background\\Fueltank_1\\default.rba\n"
    "maps loose TimeZone\\Future aid\\texture\\shared_character\\Jetcopter_interiour\\default.rba aid\\texture\\shared_background\\Jetcopter_interiour\\default.rba\n"
    "maps loose Characters\\MultiVehicles\\JetcopterWWII aid\\texture\\globaleffects\\vehicles\\jetcopter\\grounddustblue_1\\default.rba\n"
    "maps loose Characters\\MultiVehicles\\JetcopterWWII aid\\texture\\globaleffects\\vehicles\\jetcopter\\grounddustwhite_1\\default.rba\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\ballexplo\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\bullet\\Future\\uzi_automatic\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\single_player_uzi\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_barn_inside_rubble_scale17\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_laser_bomb_base1\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_laser_bomb_topa1\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_laser_bomb_topb1\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_lava_rock\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_pillarchunk1\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\effects_models_tank_shell_160200\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\gun_cart\\default.rbm\n"
    "maps loose Level\\Bank aid\\bfdmodel\\effects\\rock_generic_bit_1\\default.rbm\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\Star_lightglow\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\bigflash1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\bulletholes\\bullet_hole_metal_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\bulletholes\\bullet_hole_rockgrey_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\burnt_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\flash6\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\flash7\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\flash8\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\flash9\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\laser_beam_1_091099\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\matrix_circle_ripple\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\matrix_pillar_bullet_hole_2\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\perturbation\\pertubation_ring_ripple_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\perturbation\\smoke_perturb_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\perturbation\\snowdrop_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\pillarsprite\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\pointSprites\\ember_green_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\pointSprites\\snowdrop_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\pointglow_star_inten\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\sights\\bigsight1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\sights\\fire_cone_horizontal_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\sights\\fire_cone_vertical_1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\sights\\vertexSight\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\smallsight1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\tracer1\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\tracers\\tracer_green_1\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\bfdmodel\\effects\\effects_models_blue_shaded_rubble\\default.rbm\n"
    "maps loose Level\\BankEntrance aid\\bfdmodel\\effects\\effects_models_poo_chunk_3\\default.rbm\n"
    "maps loose Level\\BankEntrance aid\\bfdmodel\\effects\\effects_models_wood_splinter\\default.rbm\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\OCTwater_drop_1\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\OCTwater_drop_3\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\ciggy\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\pointSprites\\forest_dust_1\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\pointSprites\\forest_dust_2\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\rope_rgb\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\star_1_1_rgba\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\star_1_2_rgba\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\star_1_3_rgba\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\star_1_4_rgba\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\water_decal_splat_2\\default.rba\n"
    "maps loose Level\\BankEntrance aid\\texture\\globaleffects\\water_decal_splat_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\bfdmodel\\effects\\effects_models_barn_inside_rubble\\default.rbm\n"
    "maps loose Level\\BarnArena aid\\bfdmodel\\effects\\effects_models_knife_throw\\default.rbm\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\Caustics#\\overlay1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\Caustics#\\overlay2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\OCTwater_blob_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\OCTwater_drip_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\OCTwater_drop_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\OCTwater_drop_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\barn_wall_crack\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\buba_rgba_32bit\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\bubble_pop\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\choco_particle\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\choco_splat_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\choco_splat_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\choco_splat_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\choco_stream_droplet\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_10\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_11\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_12\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_13\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_14\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_5\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_6\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_7\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_8\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_display_9\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\conker_grid_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\electric_ia\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explode_23\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315004\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315007\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315010\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315013\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315016\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315019\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315022\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315025\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315028\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315031\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315034\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315037\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315040\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315043\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315046\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315049\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315052\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315055\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315058\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315061\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315064\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315067\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315070\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315073\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315076\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315079\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315082\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315085\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315088\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315091\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315094\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\explosionSmoke\\RE315097\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_a_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_a_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_a_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_a_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_a_5\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_b_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_b_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_b_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_b_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_b_5\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_ring_0\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_ring_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_ring_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_ring_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\flame_ring_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\lava_drop\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_10\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_11\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_12\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_13\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_14\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_15\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_5\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_6\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_7\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_8\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\muc2_9\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\new_water_droplet\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\perturbation\\airbubble\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\perturbation\\airbubble_colour\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\perturbation\\straightwave\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\perturbation\\straightwave_colour\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\pipewater_colour\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\pipewater_perturb\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\plaster_flake\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\pointSprites\\explosion_star_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\pointSprites\\explosion_star_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\pointglow_circular_intensity_64x64\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_0\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_10\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_12\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_14\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_16\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_18\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_4\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_6\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\ripple051099_8\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\rock_chunk_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\sights\\bigsightCatapult\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\streak\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\terminator_hud_sine_wave\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\terminator_hud_sine_wave_highlight\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\terminator_hud_target\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\terminator_hud_target_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\water\\camerawash\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\water\\camerawash_colour\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\water\\wakewash\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\water_splash\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\water_wake_32x16IA111099\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\water_wobble_blob\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\wee_drip_1\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\wee_drip_2\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\wee_drip_3\\default.rba\n"
    "maps loose Level\\BarnArena aid\\texture\\globaleffects\\wee_droplet\\default.rba\n"
    "maps loose Level\\BarnInside aid\\bfdmodel\\effects\\effects_models_barn_inside_floor_rubble\\default.rbm\n"
    "maps loose Level\\BarnInside aid\\bfdmodel\\effects\\effects_models_eye\\default.rbm\n"
    "maps loose Level\\BarnInside aid\\bfdmodel\\effects\\effects_models_straw\\default.rbm\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\bee_45_wing_up\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\bee_back_wing_up\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\bee_front_wing_up\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\bee_side_wing_up\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\bullet_hole_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\eye_decal_splat_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\eyeball_droplet\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flame_throw\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul10\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul11\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul12\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul13\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul14\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul15\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul16\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul2\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul3\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul4\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul5\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul6\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul7\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul8\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\flames\\firepaul\\firepaul9\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex10\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex11\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex12\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex13\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex14\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex15\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex16\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex2\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex3\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex4\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex5\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex6\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex7\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex8\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex9\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\grass\\barnInsideGrass1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\grass\\barnInsideGrass2\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\lava_droplet\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\lensflares\\disk_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\lensflares\\fade_ring_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\lensflares\\lenticular_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\pointSprites\\ember_green_2\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\terminator_hud_big_response\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\terminator_hud_response_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\terminator_hud_response_2\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\terminator_hud_response_3\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\bfdmodel\\effects\\characters\\Clang\\ClangExplode\\default.rbm\n"
    "maps loose Level\\BarnOutside aid\\bfdmodel\\effects\\characters\\EvilDoll\\EvilDoll_Explode\\default.rbm\n"
    "maps loose Level\\BarnOutside aid\\bfdmodel\\effects\\effects_models_cheese_piece\\default.rbm\n"
    "maps loose Level\\BarnOutside aid\\bfdmodel\\effects\\effects_models_life_hook\\default.rbm\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\green_fart\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\puss\\puss_decal_splat_1\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\puss\\puss_decal_splat_2\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\puss\\puss_decal_splat_3\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\puss\\puss_particle_1\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\puss_splash_0\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\shit_drop\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\spraydroplet\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\texture\\globaleffects\\wasp_drop\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\beach_run_up_active\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\beach_run_up_ambient\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\single_player_tediz\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiDemolisher\\generic_bit\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiDemolisher\\motor\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiDemolisher\\pipe\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiWWIIDemolisher\\generic_bit\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiWWIIDemolisher\\head\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiWWIIDemolisher\\motor\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\Multi\\CombatTedizMultiWWIIDemolisher\\pipe\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\effects_models_scoreboard_timer\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\OCTripple\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\big_flash_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\big_flash_1_rot_45\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\big_flash_45degrees\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\brown_ale_stream_droplet\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bullet_mud_bits\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bullet_sand_hole\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_glass_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_honey_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_ice_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_mud_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_rockred_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_sand_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_sandshot_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_snow_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\bullet_hole_wood_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\bulletholes\\knife_hole_wood_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\chunder_blob1_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\chunder_blob2_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\chunder_decal_splat_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\chunder_decal_splat_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\eyebig_blink_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\eyebig_blink_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\flame_c_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\flame_c_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\flame_c_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\flame_c_4\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\flame_c_5\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\generic_trail_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_crack_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_crack_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_crack_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_crack_4\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_crack_5\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_hole_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\glass_hole_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\mud\\mud_decal_splat_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\mud\\mud_decal_splat_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\mud\\mud_decal_splat_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\mud\\mud_droplet_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\mud\\mud_particle_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\mudfoot_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\perturbation\\bullet_glass_perturb2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\perturbation\\bullet_glass_perturb\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\perturbation\\rain_pert_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\perturbation\\rain_pert_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\perturbation\\rain_pert_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\puke_dropletWRONGWAYUP\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sand_footfall\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\shit_floor_decal_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\shit_floor_decal_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sick\\sick_droplet_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sick\\sick_flow_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sick\\sick_groundpool_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sick\\sick_particle_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sights\\bigsight8\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sights\\conkerUziSight\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\sights\\screen_blur_round_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\tracer2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\tracer3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\tracer_1\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\tracer_2\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\tracer_3\\default.rba\n"
    "maps loose Level\\BeachRunup aid\\texture\\globaleffects\\tracers\\tracer_red_1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\turret_mode_0\\default.rbm\n"
    "maps loose Level\\BeeCavern aid\\bfdmodel\\effects\\characters\\Wasp\\WaspExplode\\default.rbm\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\beetlejuice\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\beetlejuice_drip\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\big_gun_barrel\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\big_gun_barrel_2\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\bullet_hole_2\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\bullet_hole_3\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\hive_innerlip_top_p1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\hive_innerlip_top_p2\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\hive_innerlip_top_p3\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\hive_innerlip_top_p4\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_2\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_3\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_drop_1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_splash_0\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_splash_1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_splash_2\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_splash_3\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\honey_splash_4\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\icons\\MPcontrol_stick\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\icons\\MPno_entry\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\puss\\puss_hit_1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\sight_horizon_1\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\sight_horizon_2\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\sights\\bigsight3\\default.rba\n"
    "maps loose Level\\BeeCavern aid\\texture\\globaleffects\\target_corner\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\beer_blob\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\beer_floor_decal_1\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\beer_floor_decal_2\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\brown_ale\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\drop2_inta\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\outside_molehole_beach_footprint\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\shit_blob_1\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\shit_flow\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\smoke_ring_0\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\smoke_ring_1\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\smoke_ring_2\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\smoke_ring_3\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\smoke_ring_4\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\snot_droplet\\default.rba\n"
    "maps loose Level\\BoilerRoom aid\\texture\\globaleffects\\wee_s_1\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\catty_conker\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_bronto_rock_bit_2\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_bronto_rock_bit_3\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_bronto_rock_bit_4\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_bronto_rock_bit_5\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_bronto_rock_bit_6\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_fireball\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_roll_chunk\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_shaded_rubble\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\cat_elast\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\conker\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\leaf_brown\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\leaf_green\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\prune_drip\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\prune_droplet\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\snotSplat\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\snot_particle_0_1\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\snot_particle_1_1\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\snot_splat_1\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\snot_splat_2\\default.rba\n"
    "maps loose Level\\BrontoCavern aid\\texture\\globaleffects\\snot_splat_3\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_flesh\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_poo_chunk_1\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_poo_chunk_2\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_poo_chunk_4\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_poo_chunk_5\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_poo_chunk_6\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_poo_chunk_7\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\divert\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\grass\\bullPaddockGrass1\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\grass\\bullPaddockGrass2\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\grass\\bullPaddockGrass3\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\perturbation\\poo_droplet_colour\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\perturbation\\poo_droplet_perturbation\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\poo-splat\\default.rba\n"
    "maps loose Level\\BullPaddock aid\\texture\\globaleffects\\prune_flow\\default.rba\n"
    "maps loose Level\\Canyon aid\\bfdmodel\\effects\\bullet\\WWII\\uzi_automatic\\default.rbm\n"
    "maps loose Level\\Canyon aid\\bfdmodel\\effects\\bullet\\bullet_blue\\default.rbm\n"
    "maps loose Level\\Canyon aid\\bfdmodel\\effects\\effects_models_skel_multi_chip\\default.rbm\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\icons\\MP_Bullet_auto\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\icons\\MP_spray_can\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\sights\\conkerBzkaSight\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\water_splash_0\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\water_splash_1\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\water_splash_2\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\water_splash_3\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\water_splash_4\\default.rba\n"
    "maps loose Level\\CogLand aid\\texture\\globaleffects\\edrope2_rgb\\default.rba\n"
    "maps loose Level\\CogLand aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB1\\default.rba\n"
    "maps loose Level\\DinoArena aid\\bfdmodel\\effects\\effects_models_ugga_rock_1\\default.rbm\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\confetti_1_011299\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\dino_fprint_1_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\dinosmoke\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\footprints\\footprint_dino_red_sand\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\footprints\\footprint_uggaboss_sand\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\footprints\\ugga_ass_print\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\footprints\\ugga_bone_print\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\grass\\grass_dino_1\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\gutts_t_1_291199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\path_N1_rgb\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_assprint_2_x00_y00_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_assprint_2_x00_y01_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_assprint_2_x01_y00_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_assprint_2_x01_y01_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_boneprint_1_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_boneprint_2_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_lfprint_1_091199\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\ugga_rfprint_1_091199\\default.rba\n"
    "maps loose Level\\DogFish aid\\bfdmodel\\effects\\effects_models_cat_chunk_1\\default.rbm\n"
    "maps loose Level\\DogFish aid\\bfdmodel\\effects\\effects_models_cat_chunk_2\\default.rbm\n"
    "maps loose Level\\DogFish aid\\bfdmodel\\effects\\effects_models_cat_chunk_3\\default.rbm\n"
    "maps loose Level\\DogFish aid\\bfdmodel\\effects\\effects_models_cat_chunk_4\\default.rbm\n"
    "maps loose Level\\DogFish aid\\bfdmodel\\effects\\effects_models_cat_chunk_5\\default.rbm\n"
    "maps loose Level\\DogFish aid\\bfdmodel\\effects\\effects_models_pier_splint_2\\default.rbm\n"
    "maps loose Level\\DogFish aid\\texture\\globaleffects\\spray_droplet\\default.rba\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_barrel_plank_1\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_cliff_chunk\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_cog\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_mine_leg\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_rusty_flake\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_spring\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_sub_chunk_1\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_sub_chunk_2\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_tankdoorbit1\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_tankdoorbit2\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_tankdoorbit3\\default.rbm\n"
    "maps loose Level\\EndArena aid\\bfdmodel\\effects\\effects_models_tankdoorbit4\\default.rbm\n"
    "maps loose Level\\EndArena aid\\texture\\globaleffects\\cursor_1_rgba\\default.rba\n"
    "maps loose Level\\EndArena aid\\texture\\globaleffects\\cursor_2_rgba\\default.rba\n"
    "maps loose Level\\EndArena aid\\texture\\globaleffects\\fe2_pause_dollar\\default.rba\n"
    "maps loose Level\\EndArena aid\\texture\\globaleffects\\jetflare\\default.rba\n"
    "maps loose Level\\EndArena aid\\texture\\globaleffects\\pickup_circle_ripple\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\bfdmodel\\effects\\bullet\\SinglePlayer\\uzi_automatic\\default.rbm\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB10\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB11\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB12\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB13\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB14\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB15\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB16\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB2\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB3\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB4\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB5\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB6\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB7\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB8\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\flames\\fireCombineB\\fireCombineB9\\default.rba\n"
    "maps loose Level\\FlameTunnel aid\\texture\\globaleffects\\heat_haze_band_1\\default.rba\n"
    "maps loose Level\\Harbour aid\\bfdmodel\\effects\\effects_models_can_debris_1\\default.rbm\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Caustics#\\bluewhite1\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Caustics#\\bluewhite2\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\chareffects_twinkle\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\bfdmodel\\effects\\effects_models_batboss_chunk\\default.rbm\n"
    "maps loose Level\\HauntedHouse aid\\bfdmodel\\effects\\effects_models_batboss_leg\\default.rbm\n"
    "maps loose Level\\HauntedHouse aid\\bfdmodel\\effects\\effects_models_batboss_wing\\default.rbm\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\blood\\doll_blood_groundpool\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\blood_flow\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\grass\\artifact_4\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\grass\\artifact_5\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\grass\\horrorintro_grass_1\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\perturbation\\sonarripple\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\perturbation\\sonarripple_colour\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\sights\\batRing\\default.rba\n"
    "maps loose Level\\HauntedHouse aid\\texture\\globaleffects\\zombie_groundpool\\default.rba\n"
    "maps loose Level\\HorrorIntro aid\\bfdmodel\\effects\\effects_models_brown_leaf\\default.rbm\n"
    "maps loose Level\\HorrorIntro aid\\bfdmodel\\effects\\effects_models_curled_leaf\\default.rbm\n"
    "maps loose Level\\HorrorIntro aid\\bfdmodel\\effects\\effects_models_green_leaf\\default.rbm\n"
    "maps loose Level\\HorrorIntro aid\\texture\\globaleffects\\GLOW_5\\default.rba\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_scalpel_stuck\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_mult_head_p_1\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_mult_head_p_2\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_mult_head_p_3\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_mult_head_p_4\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_multi_arm\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_multi_head\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_multi_helmet\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_sq_multi_leg\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_squirrel_chunk\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\effects_models_syringe_stuck\\default.rbm\n"
    "maps loose Level\\MachineGunNest aid\\bfdmodel\\effects\\effects_models_chunk1\\default.rbm\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\ember_1\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\checkbox_off\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\checkbox_on\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\host\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\pingGreen\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\pingRed\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\pingYellow\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\voice_muted\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\voice_off\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\voice_on\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\icons\\waiting\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\modeIcons\\Neutral_1\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\modeIcons\\Squirrel_1\\default.rba\n"
    "maps loose Level\\Mp_Frontend aid\\texture\\globaleffects\\modeIcons\\Tediz_1\\default.rba\n"
    "maps loose Level\\PooBoss aid\\texture\\globaleffects\\BogRoll_Bit\\default.rba\n"
    "maps loose Level\\PooBoss aid\\texture\\globaleffects\\poo-splat-2\\default.rba\n"
    "maps loose Level\\PooBoss aid\\texture\\globaleffects\\poo_stretch\\default.rba\n"
    "maps loose Level\\PooBoss aid\\texture\\globaleffects\\poo_text_ball\\default.rba\n"
    "maps loose Level\\PooBoss aid\\texture\\globaleffects\\shitmudfoot_1\\default.rba\n"
    "maps loose Level\\PooBoss aid\\texture\\globaleffects\\sights\\conkerPooSight\\default.rba\n"
    "maps loose Level\\TankFactory aid\\bfdmodel\\effects\\barn_arena_wallexplode_big_rubble\\default.rbm\n"
    "maps loose Level\\TankFactory aid\\bfdmodel\\effects\\effects_models_small_ground_chunk1\\default.rbm\n"
    "maps loose Level\\TankFactory aid\\bfdmodel\\effects\\effects_models_small_ground_chunk2\\default.rbm\n"
    "maps loose Level\\TankFactory aid\\bfdmodel\\effects\\effects_models_tankbitsshard\\default.rbm\n"
    "maps loose Level\\TankFactory aid\\texture\\globaleffects\\sight_2\\default.rba\n"
    "maps loose Level\\TankFactory aid\\texture\\globaleffects\\sights\\conkerTankSight\\default.rba\n"
    "maps loose Level\\ThroneRoom aid\\texture\\globaleffects\\rainy_1\\default.rba\n"
    "maps loose Level\\ThroneRoom aid\\texture\\globaleffects\\waterdrop1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\double_pistols_burst\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\double_pistols_standard\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\fauster_beam\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\midi_gun_standard\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\sniper_rifle_dum_dum\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\sniper_rifle_semi_auto\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\sniper_rifle_silenced\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\sniper_rifle_standard\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\uzi_burst\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\bullet_red\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\characters\\Multi\\CombatSquirrelMultiDemolisher\\brain\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\characters\\Multi\\CombatSquirrelMultiDemolisher\\generic_bit\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\characters\\Multi\\CombatSquirrelMultiDemolisher\\heart\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\effects_models_bazooka_shell\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\chemical_droplet\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\chemical_throw\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\cloud1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\cloudsTurb\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\jet\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\perturbation\\leftwave\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\perturbation\\rightwave\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\perturbation\\ring_1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\pointSprites\\dust\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\pointSprites\\plankton_dark\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\pointSprites\\plankton_light\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\pointSprites\\spark\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\pointSprites\\water_1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\pointSprites\\water_2\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\puss\\puss_droplet_1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\puss\\puss_pool_1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\puss\\puss_sglob_1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\puss\\puss_wobble_blob_1\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\shaders\\heat_map\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\shaders\\heat_map_background\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight10\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight2\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight4\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight5\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight6\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight7\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\sights\\bigsight9\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\tyre\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\tyre_dirt_1\\default.rba\n"
    "maps loose Level\\TrainingCave aid\\bfdmodel\\effects\\characters\\SafetyClang\\SafetyClangExplode\\default.rbm\n"
    "maps loose Level\\TrainingLevel aid\\texture\\globaleffects\\l_but_1\\default.rba\n"
    "maps loose Level\\UBend aid\\bfdmodel\\effects\\effects_models_conk_head_p_1\\default.rbm\n"
    "maps loose Level\\UBend aid\\bfdmodel\\effects\\effects_models_conk_head_p_2\\default.rbm\n"
    "maps loose Level\\UBend aid\\bfdmodel\\effects\\effects_models_conk_head_p_3\\default.rbm\n"
    "maps loose Level\\UBend aid\\bfdmodel\\effects\\effects_models_conk_head_p_4\\default.rbm\n"
    "maps loose Level\\UBend aid\\bfdmodel\\effects\\effects_models_conker_chunk\\default.rbm\n"
    "maps loose Level\\UBend aid\\bfdmodel\\effects\\effects_models_conker_eye\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_conker_arm\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_conker_leg\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_fireballexplo\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_arm_1\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_board_b_1\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_board_b_2\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_board_b_3\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_brat_head_1\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_chunk_1\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_ugga_leg_1\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\texture\\globaleffects\\characterLightmap\\topdownshadows\\default.rba\n"
    "maps loose Level\\VolcanoRace aid\\texture\\globaleffects\\grass\\grass_1\\default.rba\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\characters\\WarBoss\\LaserExplode\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\characters\\WarBoss\\MinigunExplode\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\characters\\WarBoss\\MissileExplode\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\effects_models_tankbitscab\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\effects_models_tankbitsgunbarreltop\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\effects_models_tankbitslid\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\effects_models_tankbitsroller\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\effects_models_tankbitstrack\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\texture\\globaleffects\\warlaserbeamnew\\default.rba\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\characters\\ArmouredClang\\ArmouredClangExplode\\default.rbm\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\effects_models_beetle_chunk\\default.rbm\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\effects_models_beetle_head\\default.rbm\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\effects_models_beetle_leg\\default.rbm\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\effects_models_beetle_wing\\default.rbm\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\effects_models_beetle_wingcase\\default.rbm\n"
    "maps loose Level\\Windmill aid\\bfdmodel\\effects\\effects_models_warbossmissile\\default.rbm\n"
    "maps loose Level\\Windmill aid\\texture\\globaleffects\\fluid\\caustics\\caustic_004\\default.rba\n"
    "maps loose Level\\Windmill aid\\texture\\globaleffects\\gun_flash\\default.rba\n"
    "maps loose Level\\Windmill aid\\texture\\globaleffects\\sights\\hive1st\\default.rba\n";

/* More of the built-in ones: s_builtin's text is nearly as long as the compiler takes a string (65,535). For single-player maps on levels that
 * haven't these (the user 2026-12-29: "A major goal of the editor as a whole it to be able to use every maps item across every map"): chocolate and
 * its crumbs, the slingshot's manual page, the fire shot's flame (it was a white square). */
static const char s_builtin2[] =
    "maps slim Level\\MPCable aid\\recomp\\slim\\story_MPCable.rbm\n"
    "maps slim Level\\MPBeach aid\\recomp\\slim\\story_MPBeach.rbm\n"
    "maps slim Level\\MPFortress aid\\recomp\\slim\\story_MPFortress.rbm\n"
    "maps slim Level\\MPArtifact aid\\recomp\\slim\\story_MPArtifact.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\attach\\effects_models_syringe\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\attach\\effects_models_syringe_thrown\\default.rbm\n"
    "maps loose Level\\ThroneRoomExtended aid\\bfdmodel\\effects\\bullet\\Future\\uzi_dum_dum\\default.rbm\n"
    "maps loose Level\\BeachRunup aid\\bfdmodel\\effects\\characters\\CombatTediz\\head_bits\\default.rbm\n"
    "maps loose Level\\HauntedHouseOutside aid\\bfdmodel\\effects\\characters\\SkeletonWorm\\SkeletonWormExplode\\default.rbm\n"
    "maps loose Level\\Lab aid\\bfdmodel\\effects\\characters\\SurgeonTediz\\head_bits\\default.rbm\n"
    "maps loose Level\\HauntedHouse aid\\bfdmodel\\effects\\effects_models_batboss_head\\default.rbm\n"
    "maps loose Level\\BrontoCavern aid\\bfdmodel\\effects\\effects_models_bronto_rock_bit_1\\default.rbm\n"
    "maps loose Level\\VolcanoRace aid\\bfdmodel\\effects\\effects_models_conker_head\\default.rbm\n"
    "maps loose Level\\Canyon aid\\bfdmodel\\effects\\effects_models_crater_chunk_1\\default.rbm\n"
    "maps loose Level\\Canyon aid\\bfdmodel\\effects\\effects_models_crater_chunk_2\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_chunk_1\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_chunk_2\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_chunk_3\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_chunk_4\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_chunk_5\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_fr_leg\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_head\\default.rbm\n"
    "maps loose Level\\BullPaddock aid\\bfdmodel\\effects\\effects_models_dead_cow_rr_leg\\default.rbm\n"
    "maps loose Level\\WarBoss aid\\bfdmodel\\effects\\effects_models_sub_scope\\default.rbm\n"
    "maps loose General\\Multiplayer aid\\bfdmodel\\effects\\rock_generic_bit_1\\default.rbm\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\canyon_plane\\default.rba\n"
    "maps loose Level\\Canyon aid\\texture\\globaleffects\\canyon_planes\\default.rba\n"
    "maps loose Level\\DinoArena aid\\texture\\globaleffects\\characterLightmap\\dinoAreaLightMap\\default.rba\n"
    "maps loose Level\\DogFish aid\\texture\\globaleffects\\characterLightmap\\dogfishmap\\default.rba\n"
    "maps loose Level\\Bank aid\\texture\\globaleffects\\explosion_flare_1\\default.rba\n"
    "maps loose Level\\BarnInside aid\\texture\\globaleffects\\floorCrack\\crackFloorTex17\\default.rba\n"
    "maps loose Level\\ThroneRoomExtended aid\\texture\\globaleffects\\perturbation\\fisheye\\default.rba\n"
    "maps loose Level\\TankFactory aid\\texture\\globaleffects\\sights\\tank1st\\default.rba\n"
    "maps loose Level\\BarnOutside aid\\bfdmodel\\objects\\shared\\chocolate\\default.rbm\n"
    "maps loose Level\\BarnOutside aid\\particle\\character\\ChocoParticle\\default.bin\n"
    "maps loose Level\\Windmill aid\\anim\\characters\\conker\\Single\\readsmanual\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315004\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315007\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315010\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315013\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315016\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315019\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315022\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315025\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315028\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315031\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315034\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315037\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315040\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315043\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315046\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315049\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315052\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315055\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315058\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315061\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315064\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315067\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315070\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315073\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315076\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315079\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315082\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315085\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315088\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315091\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315094\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\Explosion2\\RE315097\\default.rba\n"
    "maps loose Level\\Harbour aid\\texture\\globaleffects\\tracers\\trail_alpha\\default.rba\n";

static int load_recipes(Recipe **list)
{
    int n = 0, cap = 0;
    const char *dev = getenv("RECOMP_CARVE_RECIPES");

    *list = NULL;
    parse_recipes(s_builtin, 0, list, &n, &cap);
    parse_recipes(s_builtin2, 0, list, &n, &cap);
    parse_recipes(s_builtin3, 0, list, &n, &cap);
    {                                   /* the custom maps' worlds, slimmed, and their rules' map */
        char w[32][32], line[256];
        int i, m;
        map_files_scan();
        if ((m = map_files_worlds(w, 32)) > 0)
            parse_recipes("maps slim Level\\MPFortress aid\\recomp\\slim\\MPFortress.rbm\n", 0, list, &n, &cap);
        for (i = 0; i < m; i++) {
            snprintf(line, sizeof line, "maps slim Level\\%s aid\\recomp\\slim\\%s.rbm\n", w[i], w[i]);
            parse_recipes(line, 0, list, &n, &cap);
            {                           /* One Flag, Tower Hold: the same world for the other rules */
                const int of = map_files_rules(w[i]);
                int j;
                for (j = 0; j < 4; j++)
                    if ((of >> j & 1) && _stricmp(w[i], "MPFortress") && _stricmp(w[i], caff_slim_as[j][1] + 6)) {
                        snprintf(line, sizeof line, "maps slim Level\\%s aid\\recomp\\slim\\%s_%s.rbm\n", w[i], caff_slim_as[j][0], w[i]);
                        parse_recipes(line, 0, list, &n, &cap);
                    }
            }
        }
        m = map_files_rules(NULL);
        for (i = 0; i < 4; i++)
            if (m >> i & 1) {
                snprintf(line, sizeof line, "maps slim %s aid\\recomp\\slim\\rules_%s.rbm\n", caff_slim_as[i][1], caff_slim_as[i][1] + 6);
                parse_recipes(line, 0, list, &n, &cap);
            }
    }
    if (dev && *dev) {
        uint8_t *text;
        size_t len;

        if (!caff_read_file(dev, &text, &len)) {
            char *z = malloc(len + 1);
            if (z) {
                memcpy(z, text, len);
                z[len] = 0;
                parse_recipes(z, 1, list, &n, &cap);
                free(z);
            }
            free(text);
        } else {
            fprintf(stderr, "[CAFF] RECOMP_CARVE_RECIPES: can't read %s\n", dev);
        }
    }
    return n;
}

static uint64_t recipes_hash(const Recipe *r, int n)
{
    uint64_t h = FNV_START;
    int i;

    for (i = 0; i < n; i++) {
        h = fnv(h, r[i].feature, strlen(r[i].feature) + 1);
        h = fnv(h, r[i].package, strlen(r[i].package) + 1);
        h = fnv(h, r[i].resource, strlen(r[i].resource) + 1);
        if (r[i].lips)
            h = fnv(h, "lips", 5);
        if (r[i].milk)
            h = fnv(h, "milk", 5);
        if (r[i].print)
            h = fnv(h, "print", 6);
        if (r[i].slim) {                /* a changed drop list = another file */
            const char *const *d = caff_slim_drops(r[i].package, r[i].resource, NULL);
            for (h = fnv(h, CAFF_SLIM_RULES, sizeof CAFF_SLIM_RULES); d && *d; d++)
                h = fnv(h, *d, strlen(*d) + 1);
        }
        if (r[i].out[0])
            h = fnv(h, r[i].out, strlen(r[i].out) + 1);
    }
    return h;
}

/* The drop lists of the slimmed packages alone, in any order; 0 = none among these. The game at start checks them: the
 * files' names stay the same when a list changes. */
static uint64_t slims_hash(const Recipe *r, int n)
{
    uint64_t all = 0;
    int i;

    for (i = 0; i < n; i++)
        if (r[i].slim) {
            const char *const *d = caff_slim_drops(r[i].package, r[i].resource, NULL);
            uint64_t h = fnv(fnv(FNV_START, r[i].package, strlen(r[i].package) + 1), CAFF_SLIM_RULES,
                             sizeof CAFF_SLIM_RULES);
            if (strstr(r[i].resource, "\\rules_") || caff_slim_other(r[i].resource))
                h = fnv(h, r[i].resource, strlen(r[i].resource) + 1);
            for (; d && *d; d++)
                h = fnv(h, *d, strlen(*d) + 1);
            all += h;
        }
    return all;
}

/* ── The game's packages, from the folder listing ──────────────────────── */

/* The packages' fingerprint (path, size, date of each; caff_list_packages
 * opens none); 0 packages = no game files. */
static int sources(const char *game, uint64_t *hash)
{
    char root[CAP];
    CaffListed *s;
    int n, i;
    uint64_t h = FNV_START;

    snprintf(root, sizeof root, "%s\\dvddata\\aid", game);
    n = caff_list_packages(root, &s);
    for (i = 0; i < n; i++) {
        char low[CAP];
        size_t j;

        for (j = 0; s[i].rel[j] && j + 1 < sizeof low; j++)
            low[j] = (char)(s[i].rel[j] >= 'A' && s[i].rel[j] <= 'Z' ? s[i].rel[j] + 32 : s[i].rel[j]);
        low[j] = 0;
        h = fnv(h, low, j + 1);
        h = fnv(h, &s[i].size, sizeof s[i].size);
        h = fnv(h, &s[i].time, sizeof s[i].time);
    }
    caff_list_free(s, n);
    *hash = h;
    return n;
}

/* ── The stamp ─────────────────────────────────────────────────────────── */

typedef struct { char path[256]; uint64_t size; int failed; } Out;

typedef struct {
    int      format, packages, inventory;
    int      sharp;             /* SHARP_FORMAT: the sharper text and buttons made */
    uint64_t sources, recipes;
    uint64_t slim;              /* the slimmed packages' drop lists (slims_hash) */
    Out     *out;
    int      nout, cap;
} Stamp;

static void stamp_free(Stamp *s)
{
    free(s->out);
    memset(s, 0, sizeof *s);
}

static void stamp_add(Stamp *s, const char *path, uint64_t size, int failed)
{
    if (s->nout == s->cap) {
        int c = s->cap ? s->cap * 2 : 16;
        Out *no = realloc(s->out, (size_t)c * sizeof *no);
        if (!no)
            return;
        s->out = no;
        s->cap = c;
    }
    snprintf(s->out[s->nout].path, sizeof s->out[s->nout].path, "%s", path);
    s->out[s->nout].size = size;
    s->out[s->nout].failed = failed;
    s->nout++;
}

static const Out *stamp_find(const Stamp *s, const char *path)
{
    int i;
    for (i = 0; i < s->nout; i++)
        if (!_stricmp(s->out[i].path, path))
            return &s->out[i];
    return NULL;
}

/* A JSON string value starting at q (just after its opening quote). */
static void unescape(const char *q, char *out, size_t cap)
{
    size_t n = 0;

    while (*q && *q != '"' && n + 1 < cap) {
        if (*q == '\\' && q[1])
            q++;
        out[n++] = *q++;
    }
    out[n] = 0;
}

/* Reads only what stamp_write writes (one value or entry a line). */
static int stamp_read(const char *save, Stamp *s)
{
    char path[CAP], *text, *line, *next;
    uint8_t *data;
    size_t len;
    int failed = 0;

    memset(s, 0, sizeof *s);
    snprintf(path, sizeof path, "%s\\assets\\stamp.json", save);
    if (caff_read_file(path, &data, &len))
        return 0;
    if (!(text = malloc(len + 1))) {
        free(data);
        return 0;
    }
    memcpy(text, data, len);
    text[len] = 0;
    free(data);
    for (line = text; line && *line; line = next) {
        char *q, val[256];
        unsigned long long v;

        if ((next = strchr(line, '\n')))
            *next++ = 0;
        if (sscanf(line, " \"format\": %d", &s->format) == 1
            || sscanf(line, " \"packages\": %d", &s->packages) == 1
            || sscanf(line, " \"inventory\": %d", &s->inventory) == 1
            || sscanf(line, " \"sharp\": %d", &s->sharp) == 1)
            continue;
        if (sscanf(line, " \"sources\": \"%llx\"", &v) == 1) {
            s->sources = v;
            continue;
        }
        if (sscanf(line, " \"recipes\": \"%llx\"", &v) == 1) {
            s->recipes = v;
            continue;
        }
        if (sscanf(line, " \"slim\": \"%llx\"", &v) == 1) {
            s->slim = v;
            continue;
        }
        if (strstr(line, "\"failed\": ["))
            failed = 1;
        else if ((q = strstr(line, "{\"path\": \"")) != NULL) {
            char *z = strstr(line, "\"size\": ");
            unescape(q + 10, val, sizeof val);
            stamp_add(s, val, z ? strtoull(z + 8, NULL, 10) : 0, 0);
        } else if (failed && (q = strchr(line, '"')) != NULL) {
            unescape(q + 1, val, sizeof val);
            stamp_add(s, val, 0, 1);
        }
    }
    free(text);
    return s->format != 0;
}

static void json_str(char **p, size_t *left, const char *s)
{
    int k;

    k = snprintf(*p, *left, "\"");
    *p += k; *left -= (size_t)k;
    for (; *s && *left > 3; s++) {
        if (*s == '\\' || *s == '"')
            *(*p)++ = '\\', (*left)--;
        *(*p)++ = *s;
        (*left)--;
    }
    k = snprintf(*p, *left, "\"");
    *p += k; *left -= (size_t)k;
}

static int stamp_write(const char *save, const Stamp *s)
{
    char path[CAP], *buf, *p;
    size_t cap = 4096 + (size_t)s->nout * 600, left = cap;
    int i, k, nf = 0, first = 1, rc;

    if (!(buf = malloc(cap)))
        return CAFF_E_NOMEM;
    p = buf;
#define PUT(...) do { k = snprintf(p, left, __VA_ARGS__); p += k; left -= (size_t)k; } while (0)
    PUT("{\n \"format\": %d,\n \"packages\": %d,\n \"sources\": \"%016llX\",\n"
        " \"recipes\": \"%016llX\",\n \"inventory\": %d,\n \"sharp\": %d,\n \"slim\": \"%016llX\",\n"
        " \"outputs\": [\n",
        s->format, s->packages, (unsigned long long)s->sources,
        (unsigned long long)s->recipes, s->inventory, s->sharp, (unsigned long long)s->slim);
    for (i = 0; i < s->nout; i++) {
        if (s->out[i].failed) {
            nf++;
            continue;
        }
        PUT("%s  {\"path\": ", first ? "" : ",\n");
        json_str(&p, &left, s->out[i].path);
        PUT(", \"size\": %llu}", (unsigned long long)s->out[i].size);
        first = 0;
    }
    PUT("%s ],\n \"failed\": [\n", first ? "" : "\n");
    for (i = 0, first = 1; i < s->nout; i++) {
        if (!s->out[i].failed)
            continue;
        PUT("%s  ", first ? "" : ",\n");
        json_str(&p, &left, s->out[i].path);
        first = 0;
    }
    PUT("%s ]\n}\n", first ? "" : "\n");
#undef PUT
    (void)nf;
    snprintf(path, sizeof path, "%s\\assets\\stamp.json", save);
    rc = caff_write_file(path, buf, (size_t)(p - buf));
    free(buf);
    return rc;
}

/* ── Check ─────────────────────────────────────────────────────────────── */

/* Up to date for these recipes (and the sharper text and buttons when
 * `sharp`)? Every listed file must still have its size. */
static int fresh(const char *game, const char *save, const Recipe *r, int n,
                 int whole_set, int sharp, int *packages)
{
    Stamp s;
    uint64_t h;
    int i, ok = 1;

    *packages = sources(game, &h);
    if (!*packages)
        return CAFF_CACHE_ERROR;
    if (!stamp_read(save, &s))
        return CAFF_CACHE_STALE;
    /* The whole set (the launcher's check) includes the inventory; the game
     * at start needs only its features' files. */
    if (s.format != CACHE_FORMAT || s.sources != h || s.packages != *packages
        || (whole_set && (s.recipes != recipes_hash(r, n) || s.inventory != INVENTORY_FORMAT
                          || !stamp_find(&s, INVENTORY_FILE) || !stamp_find(&s, NAMES_FILE)))
        || (sharp && s.sharp != SHARP_FORMAT) || (slims_hash(r, n) && s.slim != slims_hash(r, n)))
        ok = 0;
    for (i = 0; ok && i < n; i++)
        if (!stamp_find(&s, recipe_out(&r[i])))
            ok = 0;
    for (i = 0; ok && i < s.nout; i++) {
        char path[CAP];
        uint64_t size;

        if (s.out[i].failed)
            continue;
        snprintf(path, sizeof path, "%s\\assets\\%s", save, s.out[i].path);
        if (!file_size_u(path, &size) || size != s.out[i].size)
            ok = 0;
    }
    stamp_free(&s);
    return ok ? CAFF_CACHE_OK : CAFF_CACHE_STALE;
}

int caff_cache_files(const char *save, CaffCacheFile **out)
{
    Stamp s;
    int i, n = 0;

    *out = NULL;
    if (!stamp_read(save, &s))
        return -1;
    if (s.nout && !(*out = malloc((size_t)s.nout * sizeof **out))) {
        stamp_free(&s);
        return -1;
    }
    for (i = 0; i < s.nout; i++)
        if (!s.out[i].failed && !_strnicmp(s.out[i].path, "aid\\", 4)) {
            snprintf((*out)[n].path, sizeof (*out)[n].path, "%s", s.out[i].path + 4);
            (*out)[n++].size = s.out[i].size;
        }
    stamp_free(&s);
    return n;
}

int caff_cache_check(const char *game, const char *save)
{
    Recipe *r;
    int n = load_recipes(&r), packages, rc;

    rc = fresh(game, save, r, n, 1, 1, &packages);
    free(r);
    return rc;
}

int caff_cache_sharp(const char *save)
{
    Stamp s;
    int ok;

    if (!stamp_read(save, &s))
        return 0;
    ok = s.sharp == SHARP_FORMAT;
    stamp_free(&s);
    return ok;
}

/* ── The lip-sync table (to-do 216) ────────────────────────────────────── */

typedef struct {
    char     name[32];          /* lower case */
    uint32_t n;                 /* entries */
    uint8_t *e;                 /* n x 12 bytes */
} LipTrack;

typedef struct {
    LipTrack *t;
    int       n, cap;
    int       differ;           /* a second copy that isn't the first's */
} Lips;

static void lips_free(Lips *L)
{
    int i;
    for (i = 0; i < L->n; i++)
        free(L->t[i].e);
    free(L->t);
    memset(L, 0, sizeof *L);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Every <prefix><track>\default.cut.bin of package k into L; how many were
 * read (new or not). A track met again is kept from its first package (a
 * [CAFF] line when the two differ). */
static int lips_take(Lips *L, const CaffPkg *k, const char *prefix, const char *pkgname)
{
    static const char tail[] = "\\default.cut.bin";
    const size_t plen = strlen(prefix), tlen = sizeof tail - 1;
    int i, nd = caff_dir_count(k), found = 0;

    for (i = 0; i < nd; i++) {
        CaffDirEntry d;
        CaffPart p;
        char track[32];
        size_t len, j;
        uint32_t cnt;
        const uint8_t *at;
        int x;

        if (caff_dir_entry(k, i, &d) || _strnicmp(d.name, prefix, plen))
            continue;
        len = strlen(d.name + plen);
        if (len <= tlen || _stricmp(d.name + plen + len - tlen, tail) || len - tlen >= sizeof track)
            continue;
        for (j = 0; j < len - tlen; j++) {
            char c = d.name[plen + j];
            track[j] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
        }
        track[j] = 0;
        if (strchr(track, '\\'))
            continue;
        if (caff_part(k, d.part, &p) || d.offset > p.size || p.size - d.offset < 4) {
            fprintf(stderr, "[CAFF] voice: %s in %s unreadable\n", track, pkgname);
            continue;
        }
        at = p.bytes + d.offset;
        cnt = rd32(at);
        if (cnt > 100000 || (uint64_t)cnt * 12u > p.size - d.offset - 4) {
            fprintf(stderr, "[CAFF] voice: %s in %s: %u entries don't fit\n", track, pkgname, cnt);
            continue;
        }
        found++;
        for (x = 0; x < L->n && strcmp(L->t[x].name, track); x++)
            ;
        if (x < L->n) {
            if (L->t[x].n != cnt || memcmp(L->t[x].e, at + 4, (size_t)cnt * 12u)) {
                L->differ++;
                fprintf(stderr, "[CAFF] voice: %s in %s differs from its first copy (kept the first)\n",
                        track, pkgname);
            }
            continue;
        }
        if (L->n == L->cap) {
            int c = L->cap ? L->cap * 2 : 128;
            LipTrack *nt = realloc(L->t, (size_t)c * sizeof *nt);
            if (!nt)
                return 0;
            L->t = nt;
            L->cap = c;
        }
        memset(&L->t[L->n], 0, sizeof L->t[L->n]);
        memcpy(L->t[L->n].name, track, strlen(track) + 1);
        L->t[L->n].n = cnt;
        if (cnt && !(L->t[L->n].e = malloc((size_t)cnt * 12u)))
            return 0;
        if (cnt)
            memcpy(L->t[L->n].e, at + 4, (size_t)cnt * 12u);
        L->n++;
    }
    return found;
}

/* The inventory pass (the launcher's carve) shows each package it opens:
 * the lip recipes naming it take their tracks there, so no package is opened
 * twice. */
typedef struct {
    Lips         *lips;
    const Recipe *r;
    int           n;
    char        (*path)[CAP];   /* each lip recipe's package resolved ("" none) */
    int          *got;          /* tracks read for each */
} LipVisit;

static void lips_visit(const CaffPkg *k, const char *path, void *vctx)
{
    LipVisit *v = vctx;
    int j;

    for (j = 0; j < v->n; j++)
        if (v->r[j].lips && v->path[j][0] && !_stricmp(v->path[j], path))
            v->got[j] += lips_take(v->lips, k, v->r[j].resource, v->r[j].package);
}

/* The inventory pass's one visit: the lip recipes, then the texture name
 * table, which wants the package's path below aid. */
typedef struct {
    LipVisit    *lips;          /* NULL: no lip recipe */
    TexkitNames *names;
    const char  *aid;           /* <game>\dvddata\aid, as the pass joins it */
} CarveVisit;

static void carve_visit(const CaffPkg *k, const char *path, void *vctx)
{
    CarveVisit *v = vctx;
    size_t n = strlen(v->aid);

    if (v->lips)
        lips_visit(k, path, v->lips);
    if (v->names && !_strnicmp(path, v->aid, n) && path[n] == '\\')
        texkit_names_add(v->names, k, path + n + 1);
}

static int lip_cmp(const void *a, const void *b)
{
    return strcmp(((const LipTrack *)a)->name, ((const LipTrack *)b)->name);
}

static void put32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* The table to <save>\assets\lipsync.bin; its size, 0 when not written. */
static uint64_t lips_write(const char *save, Lips *L)
{
    char path[CAP];
    size_t size = 12, at;
    uint8_t *buf;
    int i, rc;

    if (!L->n)
        return 0;
    qsort(L->t, (size_t)L->n, sizeof *L->t, lip_cmp);
    for (i = 0; i < L->n; i++)
        size += 36u + (size_t)L->t[i].n * 12u;
    if (!(buf = calloc(1, size)))
        return 0;
    memcpy(buf, "LIPS", 4);
    put32le(buf + 4, CAFF_LIPS_FORMAT);
    put32le(buf + 8, (uint32_t)L->n);
    for (i = 0, at = 12; i < L->n; i++) {
        memcpy(buf + at, L->t[i].name, sizeof L->t[i].name);
        put32le(buf + at + 32, L->t[i].n);
        if (L->t[i].n)
            memcpy(buf + at + 36, L->t[i].e, (size_t)L->t[i].n * 12u);
        at += 36u + (size_t)L->t[i].n * 12u;
    }
    snprintf(path, sizeof path, "%s\\assets\\%s", save, CAFF_LIPS_FILE);
    rc = caff_make_parent_dirs(path) || caff_write_file(path, buf, size);
    free(buf);
    if (rc) {
        fprintf(stderr, "[CAFF] can't write %s\n", path);
        return 0;
    }
    return size;
}

unsigned char *caff_cache_lips(const char *save, size_t *n)
{
    Stamp s;
    const Out *o;
    char path[CAP];
    uint8_t *data = NULL;
    size_t len = 0;

    *n = 0;
    if (!stamp_read(save, &s))
        return NULL;
    o = stamp_find(&s, CAFF_LIPS_FILE);
    snprintf(path, sizeof path, "%s\\assets\\%s", save, CAFF_LIPS_FILE);
    if (o && !o->failed && !caff_read_file(path, &data, &len) && len != o->size) {
        free(data);
        data = NULL;
    }
    stamp_free(&s);
    if (data && (len < 12 || memcmp(data, "LIPS", 4) || rd32(data + 4) != CAFF_LIPS_FORMAT)) {
        free(data);
        data = NULL;
    }
    if (data)
        *n = len;
    return data;
}

char *caff_cache_names(const char *save, size_t *n)
{
    static const char head[] = "texnames\t1\n";
    Stamp s;
    const Out *o;
    char path[CAP], *t;
    uint8_t *data = NULL;
    size_t len = 0;

    *n = 0;
    if (!stamp_read(save, &s))
        return NULL;
    o = stamp_find(&s, NAMES_FILE);
    snprintf(path, sizeof path, "%s\\assets\\%s", save, NAMES_FILE);
    if (!o || o->failed || caff_read_file(path, &data, &len) || len != o->size) {
        free(data);
        data = NULL;
    }
    stamp_free(&s);
    if (!data || len < sizeof head - 1 || memcmp(data, head, sizeof head - 1)
        || !(t = realloc(data, len + 1))) {
        free(data);
        return NULL;
    }
    t[len] = 0;
    *n = len;
    return t;
}

/* ── Carve ─────────────────────────────────────────────────────────────── */

/* Every file under assets\aid that the new stamp doesn't list goes (an old
 * recipe's output, a test's leftover, a .tmp of a stopped carve), so the
 * redirect never serves anything the stamp doesn't vouch for. */
static void sweep(const char *save, const HOST_CHAR *root, const HOST_CHAR *rel, const Stamp *s, int depth)
{
    HOST_CHAR pat[CAP], sub[CAP], full[CAP];
    HOST_FIND_DATA fd;
    HANDLE h;

    if (depth > 16)
        return;
    host_snprintf(pat, CAP, rel[0] ? HOST_T("%s\\%s\\*") : HOST_T("%s\\*"), root, rel);
    if ((h = host_find_first(pat, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        char u[CAP];

        if (!host_strcmp(fd.cFileName, HOST_T(".")) || !host_strcmp(fd.cFileName, HOST_T("..")))
            continue;
        host_snprintf(sub, CAP, rel[0] ? HOST_T("%s\\%s") : HOST_T("%s%s"), rel, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;               /* a link (tests): never walked into */
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            sweep(save, root, sub, s, depth + 1);
            continue;
        }
        to_utf8(sub, u, sizeof u);
        {
            char key[CAP];
            const Out *o;

            snprintf(key, sizeof key, "aid\\%s", u);
            o = stamp_find(s, key);
            if (!o || o->failed) {
                host_snprintf(full, CAP, HOST_T("%s\\%s"), root, sub);
                host_delete_file(full);
                fprintf(stderr, "[CAFF] removed %s (not in the new stamp)\n", key);
            }
        }
    } while (host_find_next(h, &fd));
    FindClose(h);
}

typedef struct {
    CaffCarveProgress progress;
    void *ctx;
    int base, total;
} InvProgress;

/* The inventory's packages counted after the recipes' on one bar. */
static void inv_progress(int done, int total, const char *what, void *ctx)
{
    InvProgress *p = ctx;
    int at = p->base + done;

    (void)total;
    p->progress(at < p->total ? at : p->total, p->total, what, p->ctx);
}

/* One of the last carve's files, when the stamp lists it whole: its size. */
static int kept_size(const char *save, const Stamp *old, const char *name, uint64_t *size)
{
    const Out *o = stamp_find(old, name);
    char path[CAP];

    snprintf(path, sizeof path, "%s\\assets\\%s", save, name);
    return o && !o->failed && file_size_u(path, size) && *size == o->size;
}

/* The last carve's inventory and name table, when they were made from these
 * same packages and are still whole: 1 and their sizes, else 0. */
static int inventory_kept(const char *save, uint64_t sources_hash, int packages,
                          uint64_t *inv_size, uint64_t *names_size)
{
    Stamp old;
    int ok;

    if (!stamp_read(save, &old))
        return 0;
    ok = old.inventory == INVENTORY_FORMAT && old.sources == sources_hash && old.packages == packages
         && kept_size(save, &old, INVENTORY_FILE, inv_size) && kept_size(save, &old, NAMES_FILE, names_size);
    stamp_free(&old);
    return ok;
}

/* ── Sharper text and buttons (to-do 53) ───────────────────────────────── */

typedef struct {
    Stamp            *s;
    int               files, bad;
    CaffCarveProgress progress;
    void             *ctx;
    int               done, total;
    char              last[64];     /* the piece being made */
} SharpVisit;

/* Before each piece: the one before it reported done, by name. */
static void sharp_step(const char *what, void *vctx)
{
    SharpVisit *v = vctx;

    if (v->last[0] && v->progress)
        v->progress(++v->done < v->total ? v->done : v->total, v->total, v->last, v->ctx);
    snprintf(v->last, sizeof v->last, "%s", what);
}

static void sharp_file(const char *rel, uint64_t size, int failed, void *vctx)
{
    SharpVisit *v = vctx;

    stamp_add(v->s, rel, size, failed);
    v->files++;
    v->bad += failed;
}

/* Every file in assets\sharp\ deleted: a new set may have other hashes, and
 * the game loads every PNG there. */
static void sharp_clear(const char *save)
{
    char pat8[CAP];
    HOST_CHAR pat[CAP], dir[CAP], full[CAP];
    HOST_FIND_DATA fd;
    HANDLE f;

    snprintf(pat8, sizeof pat8, "%s\\assets\\" SHARP_DIR, save);
    if (!to_wide(pat8, dir, CAP))
        return;
    host_snprintf(pat, CAP, HOST_T("%s\\*"), dir);
    f = host_find_first(pat, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        host_snprintf(full, CAP, HOST_T("%s\\%s"), dir, fd.cFileName);
        host_delete_file(full);
    } while (host_find_next(f, &fd));
    FindClose(f);
}

/* The last carve's set, when made from these same packages and still whole:
 * its entries into *keep (keep->sharp set). Read before the stamp goes. */
static void sharp_kept(const char *save, uint64_t sources_hash, int packages, Stamp *keep)
{
    Stamp old;
    int i, ok;
    const size_t pre = sizeof SHARP_DIR;        /* "sharp\" */

    memset(keep, 0, sizeof *keep);
    if (!stamp_read(save, &old))
        return;
    ok = old.sharp == SHARP_FORMAT && old.sources == sources_hash && old.packages == packages;
    for (i = 0; ok && i < old.nout; i++) {
        uint64_t size;

        if (_strnicmp(old.out[i].path, SHARP_DIR "\\", pre))
            continue;
        if (!old.out[i].failed && !kept_size(save, &old, old.out[i].path, &size))
            ok = 0;
    }
    for (i = 0; ok && i < old.nout; i++)
        if (!_strnicmp(old.out[i].path, SHARP_DIR "\\", pre))
            stamp_add(keep, old.out[i].path, old.out[i].size, old.out[i].failed);
    keep->sharp = ok ? SHARP_FORMAT : 0;
    stamp_free(&old);
    if (!ok)
        stamp_free(keep);
}

/* A level's slimmed package: a story level also without every name that the packages loaded beside it have
 * (caff_slim.c). Those are opened once a run of carving. */
static CaffPkg *s_beside[CAFF_SLIM_BESIDE], *s_other;   /* s_other: caff_slim_other's, for one world at a time */

static int slim_write(const char *game, const CaffPkg *k, const char *package, const char *resource, uint8_t **buf, size_t *len)
{
    int i, n, rc, world;
    const char *const other = caff_slim_other(resource);
    const CaffPkg *with[CAFF_SLIM_BESIDE];
    const char *const *base = caff_slim_drops(package, resource, &world);
    const char **all;
    char path[CAP];

    if (!world)
        return caff_write_slim(k, base, buf, len);
    for (i = 0; i < CAFF_SLIM_BESIDE; i++)
        if (!s_beside[i] && (!caff_resolve_package(game, caff_slim_beside[i], path, sizeof path)
                             || caff_open(path, caff_guest_unpack, &s_beside[i]))) {
            s_beside[i] = NULL;
            fprintf(stderr, "[CAFF] %s can't be read: %s can't be slimmed\n", caff_slim_beside[i], package);
            return CAFF_E_OPEN;
        }
    for (i = 0; i < CAFF_SLIM_BESIDE; i++)
        with[i] = s_beside[i];
    if (other) {
        if (!caff_resolve_package(game, other, path, sizeof path) || caff_open(path, caff_guest_unpack, &s_other)) {
            s_other = NULL;
            fprintf(stderr, "[CAFF] %s can't be read: %s can't be slimmed for it\n", other, package);
            return CAFF_E_OPEN;
        }
        for (i = 0; i < CAFF_SLIM_BESIDE; i++)
            if (!_stricmp(caff_slim_beside[i], "Level\\MPFortress"))
                with[i] = s_other;
    }
    if (!(all = caff_slim_shared(k, base, with, CAFF_SLIM_BESIDE)))
        return CAFF_E_NOMEM;
    for (n = 0; base[n]; n++)
        ;
    for (i = 0; all[i]; i++)
        ;
    rc = caff_write_slim(k, all, buf, len);
    fprintf(stderr, "[CAFF] %s slimmed as a world: %d names left out on top of the story's folders, %zu bytes\n", package,
            i - n, *len);
    free(all);
    caff_close(s_other);
    s_other = NULL;
    return rc;
}

static void slim_done(void)
{
    int i;
    for (i = 0; i < CAFF_SLIM_BESIDE; i++) {
        caff_close(s_beside[i]);
        s_beside[i] = NULL;
    }
}

int caff_cache_carve(const char *game, const char *save, int inventory, int sharp,
                     CaffCarveProgress progress, void *ctx)
{
    Recipe *r;
    Stamp s, sharp_keep;
    char path[CAP], pkg[CAP], inv[CAP], names[CAP];
    HOST_CHAR wroot[CAP];
    int n = load_recipes(&r), i, j, done = 0, total = 0, bad = 0, rc, inv_failed = 0;
    int nlips = 0, lips_bad = 0, inv_keep = 0, all, nsharp = 0;
    uint8_t *seen = n ? calloc((size_t)n, 1) : NULL;
    uint64_t inv_size = 0, names_size = 0;
    DWORD t0 = GetTickCount();
    Lips lips;

    memset(&lips, 0, sizeof lips);
    memset(&sharp_keep, 0, sizeof sharp_keep);

    memset(&s, 0, sizeof s);
    s.format = CACHE_FORMAT;
    s.recipes = recipes_hash(r, n);
    s.slim = slims_hash(r, n);
    if (!(s.packages = sources(game, &s.sources))) {
        fprintf(stderr, "[CAFF] no packages under %s\\dvddata\\aid\n", game);
        free(r);
        free(seen);
        return CAFF_CACHE_ERROR;
    }
    snprintf(path, sizeof path, "%s\\assets\\stamp.json", save);
    snprintf(inv, sizeof inv, "%s\\assets\\%s", save, INVENTORY_FILE);
    snprintf(names, sizeof names, "%s\\assets\\%s", save, NAMES_FILE);
    /* A folder that can't be written fails here at once, not after the
     * inventory's ~10 s. The launcher shows the last [CAFF] line. */
    {
        char probe[CAP];

        snprintf(probe, sizeof probe, "%s\\assets\\write_test", save);
        if (caff_make_parent_dirs(path) || caff_write_file(probe, "", 0)) {
            fprintf(stderr, "[CAFF] can't write in %s\\assets (no write rights there, or the disk is full)\n",
                    save);
            free(r);
            free(seen);
            return CAFF_CACHE_ERROR;
        }
        delete_u(probe);
    }
    /* A carve without the inventory (the game's own at start) keeps the
     * inventory and name table the last carve made from the same packages. */
    if (!inventory && !(inv_keep = inventory_kept(save, s.sources, s.packages, &inv_size, &names_size))) {
        delete_u(inv);
        delete_u(names);
    }
    /* Likewise a carve that doesn't make the sharper set keeps the last one. */
    if (!sharp)
        sharp_kept(save, s.sources, s.packages, &sharp_keep);
    delete_u(path);

    /* Lip recipes wait for the inventory pass when there is one: it opens
     * every package anyway (a pass of their own cost 7 s more). */
#define DEFERRED(x) (inventory && r[x].lips)
    /* Packages in the order the recipes first name them. */
    for (i = 0; i < n; i++)
        if (!seen[i] && !DEFERRED(i)) {
            total++;
            for (j = i; j < n; j++)
                if (!_stricmp(r[j].package, r[i].package))
                    seen[j] = 1;
        }
    if (seen)
        memset(seen, 0, (size_t)n);
    all = total + (inventory ? s.packages : 0) + (sharp ? SHARP_STEPS : 0);
    if (progress)
        progress(0, all, "", ctx);
    for (i = 0; i < n; i++) {
        CaffPkg *k = NULL;

        if (seen[i] || DEFERRED(i))
            continue;
        if (!caff_resolve_package(game, r[i].package, pkg, sizeof pkg)) {
            fprintf(stderr, "[CAFF] recipe package %s not found\n", r[i].package);
            rc = CAFF_E_OPEN;
        } else {
            rc = caff_open(pkg, caff_guest_unpack, &k);
        }
        for (j = i; j < n; j++) {
            uint8_t *buf;
            size_t len = 0;
            int d = -1, ok;
            Out *prev;

            if (seen[j] || DEFERRED(j) || _stricmp(r[j].package, r[i].package))
                continue;
            seen[j] = 1;
            if (r[j].lips) {            /* into the one table, written below */
                nlips++;
                if (rc || !lips_take(&lips, k, r[j].resource, r[j].package)) {
                    fprintf(stderr, "[CAFF] %s: no lip timelines from %s\n", r[j].feature, r[j].package);
                    lips_bad++;
                }
                continue;
            }
            /* Two recipes, one file: the first that works (a damaged package
             * leaves it to another one holding the same resource). */
            prev = (Out *)stamp_find(&s, recipe_out(&r[j]));
            if (prev && !prev->failed)
                continue;
            snprintf(path, sizeof path, "%s\\assets\\%s", save, recipe_out(&r[j]));
            if (rc || (r[j].slim ? slim_write(game, k, r[j].package, r[j].resource, &buf, &len) != CAFF_OK
                                 : (d = caff_find(k, r[j].resource)) < 0
                                   || caff_write_loose(k, d, &buf, &len))) {
                fprintf(stderr, "[CAFF] %s: %s from %s failed\n", r[j].feature,
                        r[j].resource, r[j].package);
                ok = 0;
            } else if (r[j].milk && !milk_glass_make(buf, len)) {
                fprintf(stderr, "[CAFF] %s: %s from %s is not the glass the Milk Fix was made "
                        "for: no glass of milk\n", r[j].feature, r[j].resource, r[j].package);
                free(buf);
                ok = 0;
            } else if (r[j].print && !foot_print_make(buf, len, r[j].out)) {
                fprintf(stderr, "[CAFF] %s: %s from %s is not a footprint as expected: %s not made\n", r[j].feature,
                        r[j].resource, r[j].package, r[j].out);
                free(buf);
                ok = 0;
            } else {
                ok = !caff_make_parent_dirs(path) && !caff_write_file(path, buf, len);
                if (!ok)
                    fprintf(stderr, "[CAFF] can't write %s\n", path);
                free(buf);
            }
            if (prev && ok) {
                fprintf(stderr, "[CAFF] %s: %s taken from %s instead\n", r[j].feature,
                        r[j].resource, r[j].package);
                prev->size = len;
                prev->failed = 0;
                bad--;
            } else if (!prev) {
                stamp_add(&s, recipe_out(&r[j]), ok ? len : 0, !ok);
                bad += !ok;
            }
        }
        caff_close(k);
        if (progress)
            progress(++done, all, r[i].package, ctx);
    }

    slim_done();

    /* Every package's directory, after the recipes (it opens all of them),
     * the deferred lip recipes taking their tracks on the way, and every
     * picture's name for the texture name table. */
    if (inventory) {
        InvProgress ip = { progress, ctx, done, all };
        CaffInventoryResult ir;
        char aid[CAP];
        DWORD t1 = GetTickCount();
        LipVisit lv;
        CarveVisit cv;
        unsigned long long nb = 0;

        lv.lips = &lips;
        lv.r = r;
        lv.n = n;
        lv.path = n ? calloc((size_t)n, sizeof *lv.path) : NULL;
        lv.got = n ? calloc((size_t)n, sizeof *lv.got) : NULL;
        if (n && (!lv.path || !lv.got))
            lv.n = 0;
        for (j = 0; j < lv.n; j++)
            if (r[j].lips && !caff_resolve_package(game, r[j].package, lv.path[j], CAP))
                lv.path[j][0] = 0;
        snprintf(aid, sizeof aid, "%s\\dvddata\\aid", game);
        cv.lips = lv.n ? &lv : NULL;
        cv.names = texkit_names_new();
        cv.aid = aid;
        /* Both or neither: the stamp vouches for the pair (a missing table
         * leaves the cache stale for the launcher, as a missing inventory). */
        if (!cv.names) {
            fprintf(stderr, "[CAFF] out of memory for the texture name table\n");
            inv_failed = 1;
        } else if (caff_inventory_write_visit(aid, caff_guest_unpack, inv, progress ? inv_progress : NULL,
                                              &ip, carve_visit, &cv, &ir) != CAFF_OK
                   || texkit_names_write(cv.names, names, &nb) != CAFF_OK) {
            inv_failed = 1;
        } else {
            int pics, hashed, nfail;

            s.inventory = INVENTORY_FORMAT;
            stamp_add(&s, INVENTORY_FILE, ir.bytes, 0);
            stamp_add(&s, NAMES_FILE, nb, 0);
            texkit_names_counts(cv.names, &pics, &hashed, &nfail);
            fprintf(stderr, "[CAFF] inventory: %d packages, %d resources, %d error(s), %zu bytes; "
                    "texture names: %d pictures (%d a pack can replace), %d package(s) unread, %llu bytes; "
                    "in %lu ms\n", ir.packages, ir.resources, ir.errors, ir.bytes, pics, hashed, nfail, nb,
                    (unsigned long)(GetTickCount() - t1));
        }
        texkit_names_free(cv.names);
        for (j = 0; j < n; j++)
            if (r[j].lips) {
                nlips++;
                if (j >= lv.n || !lv.got[j]) {
                    fprintf(stderr, "[CAFF] %s: no lip timelines from %s\n", r[j].feature, r[j].package);
                    lips_bad++;
                }
            }
        free(lv.path);
        free(lv.got);
    } else if (inv_keep) {
        s.inventory = INVENTORY_FORMAT;
        stamp_add(&s, INVENTORY_FILE, inv_size, 0);
        stamp_add(&s, NAMES_FILE, names_size, 0);
    }
#undef DEFERRED

    /* The lip recipes' one table: written when any track was read (a package
     * that failed leaves its tracks out, named above). */
    if (nlips) {
        uint64_t size = lips_write(save, &lips);

        stamp_add(&s, CAFF_LIPS_FILE, size, !size);
        bad += !size;
        fprintf(stderr, "[CAFF] voice: %d lip timelines from %d package(s) (%d failed, %d second copies "
                "differ), %llu bytes\n", lips.n, nlips, lips_bad, lips.differ, (unsigned long long)size);
    }
    lips_free(&lips);

    /* The sharper text and buttons: made (the folder cleared first), or the
     * last set kept. Failures are [SHARP] lines and failed entries, never a
     * failed carve: the next check is up to date all the same. */
    if (sharp) {
        SharpVisit sv;
        SharpResult sr;
        DWORD t2 = GetTickCount();

        memset(&sv, 0, sizeof sv);
        sv.s = &s;
        sv.progress = progress;
        sv.ctx = ctx;
        sv.done = done + (inventory ? s.packages : 0);
        sv.total = all;
        sharp_clear(save);
        sharp_make(game, save, caff_guest_unpack, sharp_step, sharp_file, &sv, &sr);
        sharp_step("", &sv);                    /* the last piece done */
        s.sharp = SHARP_FORMAT;
        nsharp = sv.files;
        fprintf(stderr, "[SHARP] sharper text and buttons: %d picture(s) made, %d failed, %llu bytes, "
                "in %lu ms\n", sr.made, sr.failed, sr.bytes,
                (unsigned long)(GetTickCount() - t2));
    } else if (sharp_keep.sharp) {
        for (i = 0; i < sharp_keep.nout; i++)
            stamp_add(&s, sharp_keep.out[i].path, sharp_keep.out[i].size, sharp_keep.out[i].failed);
        s.sharp = SHARP_FORMAT;
        nsharp = sharp_keep.nout;
    }
    stamp_free(&sharp_keep);

    if (to_wide(save, wroot, CAP)) {
        HOST_CHAR aid[CAP];
        DWORD a;

        /* assets\aid itself a link (a test pointing it at a folder of
         * unpacked packages): that folder is never swept. */
        host_snprintf(aid, CAP, HOST_T("%s\\assets\\aid"), wroot);
        a = host_attributes(aid);
        if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_REPARSE_POINT))
            sweep(save, aid, HOST_T(""), &s, 0);
    }
    /* Written even when the inventory failed: the carved files are good, and
     * the missing inventory leaves the stamp stale for the launcher. */
    rc = stamp_write(save, &s);
    fprintf(stderr, "[CAFF] carved %d file(s) from %d package(s), %d failed, in %lu ms%s\n",
            s.nout - bad - (s.inventory ? 2 : 0) - nsharp, total, bad,
            (unsigned long)(GetTickCount() - t0), rc ? "; the stamp can't be written" : "");
    if (rc || inv_failed)               /* the launcher shows the last line */
        fprintf(stderr, "[CAFF] can't write %s in %s\\assets (no write rights there, or the disk is full)\n",
                rc ? "stamp.json" : INVENTORY_FILE " / " NAMES_FILE, save);
    stamp_free(&s);
    free(r);
    free(seen);
    return rc || inv_failed ? CAFF_CACHE_ERROR : CAFF_CACHE_OK;
}

/* ── At game start ─────────────────────────────────────────────────────── */

/* What the custom maps bring from other levels: pieces, skies. */
static void maps_start(const char *game, const char *save)
{
    asset_pieces_start(game, save);
    map_look_start(game, save);
}

void caff_cache_start(const char *game, const char *save, int (*on)(const char *))
{
    Recipe *r;
    int n = load_recipes(&r), i, want = 0, packages, sharp = on && on("sharp"), make_sharp;

    for (i = 0; i < n; i++)
        want += feature_on(&r[i], on);
    if (!want && !sharp) {          /* nothing on needs the cache: no wait */
        free(r);
        maps_start(game, save);
        return;
    }
    /* Only the recipes of features that are on must be there. */
    for (i = 0; i < n; i++)
        if (!feature_on(&r[i], on))
            r[i--] = r[--n];
    if (fresh(game, save, r, n, 0, sharp, &packages) == CAFF_CACHE_OK) {
        free(r);
        maps_start(game, save);
        return;
    }
    free(r);
    /* The sharper set made again only when it is what's missing. */
    make_sharp = sharp && fresh(game, save, NULL, 0, 0, 1, &packages) != CAFF_CACHE_OK;
    fprintf(stderr, "[CAFF] the asset cache lacks what a feature needs: carving now\n");
    if (caff_guest_begin() == CAFF_OK) {
        caff_cache_carve(game, save, 0, make_sharp, NULL, NULL);
        caff_guest_end();
    }
    maps_start(game, save);
}
