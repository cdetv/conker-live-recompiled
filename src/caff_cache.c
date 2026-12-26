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
 *     milk (src/milk_glass.c) and written as MILK_GLASS_OUT (to-do 45).
 * Built in: the frying pan (feature "pan", to-do 44), the Pub Menu's peeing
 * (feature "pee", to-do 296: seven RockSolid / Singleplayer files), the Bat mode cheat's
 * bat (feature "bat", to-do 60: 32 HauntedHouse files with the aim's sight, to-do 317), the outfits' models
 * (feature "outfit", to-do 59: the soldier's, the hunter's and The One's, with textures), the Weapon Selector's
 * kits (feature "weapon", to-do 192: frying pan, slingshot, knives, shotgun, SMG), class select's poses and
 * guns for the results screen's winner (feature "winner", to-do 463), the Hangover cheat's drunk walk clips
 * (feature "hangover", to-do 502) and the lip timelines of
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
 * game at start needs only its features' files. A carve deletes the stamp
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

#include "caff.h"
#include "caff_cache.h"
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
        if (fields < 4 || (strcmp(kind, "loose") && strcmp(kind, "lips") && strcmp(kind, "milk"))
            || _strnicmp(r.resource, "aid\\", 4)
            || (fields == 5 && (strcmp(kind, "loose") || _strnicmp(r.out, "aid\\", 4)))) {
            fprintf(stderr, "[CAFF] recipe not understood, skipped: %s\n", line);
            continue;
        }
        r.dev = dev;
        r.lips = !strcmp(kind, "lips");
        r.milk = !strcmp(kind, "milk");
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

static int load_recipes(Recipe **list)
{
    int n = 0, cap = 0;
    const char *dev = getenv("RECOMP_CARVE_RECIPES");

    *list = NULL;
    parse_recipes(s_builtin, 0, list, &n, &cap);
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
        if (r[i].out[0])
            h = fnv(h, r[i].out, strlen(r[i].out) + 1);
    }
    return h;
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
        " \"recipes\": \"%016llX\",\n \"inventory\": %d,\n \"sharp\": %d,\n \"outputs\": [\n",
        s->format, s->packages, (unsigned long long)s->sources,
        (unsigned long long)s->recipes, s->inventory, s->sharp);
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
        || (sharp && s.sharp != SHARP_FORMAT))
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
            if (rc || (d = caff_find(k, r[j].resource)) < 0
                || caff_write_loose(k, d, &buf, &len)) {
                fprintf(stderr, "[CAFF] %s: %s from %s failed\n", r[j].feature,
                        r[j].resource, r[j].package);
                ok = 0;
            } else if (r[j].milk && !milk_glass_make(buf, len)) {
                fprintf(stderr, "[CAFF] %s: %s from %s is not the glass the Milk Fix was made "
                        "for: no glass of milk\n", r[j].feature, r[j].resource, r[j].package);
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

void caff_cache_start(const char *game, const char *save, int (*on)(const char *))
{
    Recipe *r;
    int n = load_recipes(&r), i, want = 0, packages, sharp = on && on("sharp"), make_sharp;

    for (i = 0; i < n; i++)
        want += feature_on(&r[i], on);
    if (!want && !sharp) {          /* nothing on needs the cache: no wait */
        free(r);
        return;
    }
    /* Only the recipes of features that are on must be there. */
    for (i = 0; i < n; i++)
        if (!feature_on(&r[i], on))
            r[i--] = r[--n];
    if (fresh(game, save, r, n, 0, sharp, &packages) == CAFF_CACHE_OK) {
        free(r);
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
}
