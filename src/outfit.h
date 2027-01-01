/* The outfit picker (to-do 59, docs/outfits.md). Step 1: Conker drawn with
 * another outfit's model, his own animation driving it, only for the draw
 * (an outfit is only visual: his type, moves and sounds stay his). */
#ifndef OUTFIT_H
#define OUTFIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The outfits, in the menu's order. OUTFIT_GAME = the one the game gives him. */
enum {
    OUTFIT_GAME = -1,
    OUTFIT_DEFAULT = 0,     /* characters\Conker */
    OUTFIT_HUNTER,          /* characters\ConkerHelsing (Spooky) */
    OUTFIT_SOLDIER,         /* characters\ConkerWar (It's War) */
    OUTFIT_THE_ONE,         /* characters\ConkerMatrix (Heist) */
    OUTFIT_COUNT,
    OUTFIT_CUSTOM = OUTFIT_COUNT,   /* step 5: outfit_get when the parts come from different outfits */
    /* W-1 (the user 2026-12-07): the Vault suit, a whole character put on him (outfit_suit.c),
     * not a look drawn over his model: no parts, no accessories. Its parts stay Story meanwhile. */
    OUTFIT_SUIT
};

/* Step 5, mix and match (docs/outfits.md decisions 21-24): his three parts, each from
 * any outfit (or OUTFIT_GAME, the chapter's). The long coats go with the Body. */
enum {
    OUTFIT_PART_HEAD = 0,
    OUTFIT_PART_BODY,       /* the top half, hands, a long coat's tail */
    OUTFIT_PART_LEGS,
    OUTFIT_PART_COUNT
};

/* Once a frame at its start (frame_timer_update's hook): builds or drops the
 * outfits' model copies for the player. Game thread. */
void outfit_frame(void);

/* char_render_pass (0x0007FB00): how many times to run its body for character
 * `index` this time (1 = once, as the game; more when his parts come from
 * several models), then around each run k: the model of that run in the
 * player's drawn slot, only its parts shown (some runs with joints folded, or an
 * extra pass of a part: outfit.c run_rules). begin returns flags (0 = nothing
 * of ours; then no end): OUTFIT_DRAW_SWAPPED, OUTFIT_DRAW_HEAD (this run draws
 * his head: the eye fix's), OUTFIT_DRAW_EXTRA (not the attachments' run: his
 * attachments are left out, drawn once). */
#define OUTFIT_DRAW_SWAPPED 1
#define OUTFIT_DRAW_HEAD    2
#define OUTFIT_DRAW_EXTRA   4
int outfit_draw_runs(uint32_t index);
int outfit_draw_begin(uint32_t index, int run);
void outfit_draw_end(void);
/* A run after the first is under way: the attachment draw leaves his pieces out. */
int outfit_draw_extra(void);

/* char_remove (0x002F50C0) of any character: the player's copy goes with him. */
void outfit_char_removed(uint32_t c);

/* The models of ours built for character c (another outfit's head, body or legs): up to max
 * (instance, copy) pairs, for the pupils his own copies get (recomp_manual.c, the pupil
 * wrapper sub_0008CDF0). Game thread. */
int outfit_pupil_copies(uint32_t c, uint32_t *inst, uint32_t *copy, int max);

/* The outfit asked for (any thread); OUTFIT_GAME = the game's own. set: all three
 * parts to it (OUTFIT_SUIT: the suit, the parts Story); get: OUTFIT_CUSTOM when the parts
 * differ, OUTFIT_SUIT while the suit is picked. */
void outfit_set(int outfit);
int outfit_get(void);
/* One part (OUTFIT_PART_*): OUTFIT_GAME or OUTFIT_*. Not saved (the console's). */
void outfit_set_part(int part, int outfit);
int outfit_get_part(int part);
/* The menu's: one part picked and saved (settings.ini [game] outfit_head / _body /
 * _legs; outfit = custom while they differ). */
int outfit_pick_part(int part, int outfit);
/* "head", "body", "legs" -> OUTFIT_PART_* (-1 none); the menu's name (N_). */
int outfit_part_parse(const char *name);
const char *outfit_part_word(int part);
const char *outfit_part_title(int part);
/* The console's (debug): parts whose name holds one of these words left out of his
 * draw (n = 0: none); the drawn models' parts in one line. */
void outfit_hide_parts(const char *const *words, int n);
void outfit_parts_line(char *out, int size);
/* Research: a model's node tree to the log (OUTFIT_GAME: his own; else that built outfit's). */
void outfit_tree_log(int outfit);
/* Research: that outfit's visibility node whose range starts at `start` pointed at part bit
 * `bit` (bit < 0: every one put back). 1 = done. */
int outfit_vis_try(int outfit, uint32_t start, int bit);
/* Research: these joints (bit j = joint j) folded to a point while he draws (0 = none). */
void outfit_collapse_joints(uint32_t mask);
/* Research: the waist pulls (decision 28: legs under another top `pull`, the coats' tucked fills
 * `tuck`; the joints in `mask`), whether the coats' fill passes are drawn and how far they are pushed
 * back along the camera's view (`push`, world units). */
void outfit_waist_set(uint32_t mask, float pull, float tuck, int fills, float push);
void outfit_waist_get(uint32_t *mask, float *pull, float *tuck, int *fills, float *push);
/* Research (decision 25): that outfit's model's nodes (their first bytes) and recordings saved in
 * `dir` (<outfit>_nodes.txt, <outfit>_rec0.bin / _rec1.bin); outfit_dump_mem: `n` bytes at `va`
 * to `path`. Bytes written, -1 = nothing (no such model, a file not made). */
long outfit_dump(int outfit, const char *dir);
/* 1 when `va` is in the blocks that draw the hunter's coat, trousers and belt apart (decision 25):
 * a recorded strip of his jumps there (recomp_manual.c's [MRUN] check). */
int outfit_ht_block(uint32_t va);
long outfit_dump_mem(uint32_t va, uint32_t n, const char *path);

/* "default", "hunter", "soldier", "theone" (and the chapters' names), "off":
 * OUTFIT_* or -2 when not a name. */
int outfit_parse(const char *name);
const char *outfit_name(int outfit);

/* For the console: what is drawn now, one line. */
void outfit_state(char *out, int size);

/* ---- Step 3: the picks saved, the unlocks, the Outfits menu ---------------
 * The pick (settings.ini [game] outfit: story, default, hunter, soldier,
 * theone; story = OUTFIT_GAME) is one for every save; set from the menu and
 * saved at once (any thread). */
int outfit_pick(int outfit);
/* The menu's name for an outfit (English, N_: translate it), OUTFIT_GAME = "Story". */
const char *outfit_title(int outfit);

/* Unlocks (docs/outfits.md section 3): shared by every save and kept for good
 * in <save dir>\outfits.txt. Default is always unlocked; the others the moment
 * the game puts Conker in them (outfit_frame) or when a save is already past
 * that point (outfit_unlocks_from_saves). Any thread. */
int outfit_unlocked(int outfit);
/* 1 when it was locked until now (then written to the file, with why). */
int outfit_unlock(int outfit, const char *why);
/* The console's: lock one again (OUTFIT_GAME = all of them); the file follows. */
void outfit_lock(int outfit);
/* Reads the saves (menu_layout.c's list, rescanned) and unlocks what they are
 * past: Spooky reached = the hunter, It's War = the soldier, Heist's "Enter The
 * Vertex" = The One. Returns how many it unlocked. Not on the window thread. */
int outfit_unlocks_from_saves(void);

/* The Outfits menu (outfit_menu.c; outfit_menu_ok in outfit.c): a game-style
 * page, offered outside a multiplayer match. open: from no menu of ours (the O key); open_over: from
 * the Back + Start list, which gives way to it. Nonzero when asked. */
/* What the Outfits page and photo mode's panel offer (to-do 517): Story, then every outfit unlocked or in use; the
 * Vault suit last (suit = 1 asks for it), OUTFIT_COUNT + 2 at most. The hats: -1 (None), then each unlocked, ACC_COUNT
 * + 1 at most. Return how many. */
int outfit_pick_list(int *pick, int suit);
int outfit_acc_hat_list(int *hats);

int outfit_menu_ok(void);
int outfit_menu_open(const char *from);
int outfit_menu_open_over(const char *from);
/* The Outfits page is the game page up now. */
int outfit_menu_up(void);
/* The page's column's right edge in back-buffer pixels (0 = no page this frame), and the
 * picture's width; for the mouse's drags right of it (outfit_cam). Any thread. */
int outfit_menu_col_px(int *width);
/* outfit.c: the player record while he is Conker in one of his outfits in single player
 * (not the bat or the Vault suit); 0 else. */
uint32_t outfit_story_conker(void);
/* The same, or the player in the Vault suit outfit (outfit_suit_worn): whom the menu's camera frames. */
uint32_t outfit_menu_conker(void);

/* ---- W-1: the Vault suit as an outfit (outfit_suit.c) ---------------------------------
 * Game thread, once a frame from outfit_frame: into the suit while it is the pick and it is
 * safe (on the ground, nothing in his hands, no scene), out of it when the pick changes. */
void outfit_suit_frame(void);
/* c is the player in the Vault suit outfit (anywhere but The Vault, the game's own suit's
 * level), single player. Reads guest memory: any thread. */
int outfit_suit_worn(uint32_t c);
/* He walks the Pub Crawl main menu in the suit: the game gets only the sticks, Start and
 * Back (the user: "save for the main menu where you can only walk"). */
int outfit_suit_walk_only(void);

/* ---- Step 3b: the menu's camera (outfit_cam.c; docs/outfits.md 1b) ----------
 * Game thread, from 0x00064B00's entry (early = 1, after the cameras' update and before
 * the game's visibility passes) and the draw's top (0: only when the early call did not
 * run this frame; then with the passes). */
void outfit_cam_view(int early);
/* May the menu open now, and how (any thread): 2 = with the camera (he stands on the
 * ground in single player play), 1 = without it (the main menu's boards: no Conker on
 * screen), 0 = not now (*why says why). */
int outfit_cam_ready(const char **why);
/* The page asks for the camera (1) or lets it go (0: it glides back). Any thread. */
void outfit_cam_want(int on);
/* The camera is on him (gliding or held). */
int outfit_cam_on(void);
/* The mouse's drags right of the page (window thread, back-buffer pixels): takes = 1
 * when the press is the camera's (kind 1 left, 2 right); drag: each move's x / y;
 * end: let go. */
int outfit_cam_takes(float x, float y, int kind);
int outfit_cam_drag(int kind, float dx, float dy);
void outfit_cam_end(int kind);
/* The console's (tests): the view turned round him by deg (+ = to his left side, as a drag
 * left), from the next frame; 0 = the camera isn't on him. */
int outfit_cam_turn(float deg);

/* outfit.c: the outfit his head is drawn from now (ours, or the one the game gave him;
 * OUTFIT_*; step 5: the head decides the hats, the sunglasses and the Soldier's cigar),
 * -1 when he isn't Conker in one of his outfits. Game thread. */
int outfit_drawn(void);
/* The same for one part (OUTFIT_PART_*). */
int outfit_drawn_part(int part);
/* The head follows the chapter (its part is Story): the story's pieces show (decision 15). */
int outfit_head_story(void);

/* ---- Step 4: the accessories (outfit_acc.c; docs/outfits.md decisions 12-19) ----------
 * The game's attachments hung on his neck bone, looks only. In story order. */
enum {
    ACC_GASMASK = 0,        /* attach\gasmask, type 23 (Windy) */
    ACC_MINER,              /* effects_models_mine_helmet, type 60 (Bat's Tower) */
    ACC_WOLFHAT,            /* effects_models_conker_ugga_hat, type 124 (Uga Buga) */
    ACC_ARMYHAT,            /* effects_models_army_hat, type 35 (It's War) */
    ACC_CIGAR,              /* effects_models_conker_cigar, type 68 (It's War) */
    ACC_SUNGLASSES,         /* effects_models_matrix_sunglasses, type 48 (Heist) */
    ACC_CROWN,              /* effects_models_conker_crown, type 62 (the end) */
    ACC_COUNT
};
/* "gasmask", "minershelmet", ... (settings, outfits.txt, the console); the menu's name
 * (English, N_: translate it); a name -> ACC_* or -1. */
const char *outfit_acc_word(int a);
const char *outfit_acc_title(int a);
int outfit_acc_parse(const char *name);
int outfit_acc_is_hat(int a);
/* The player's choices (saved in settings.ini at once; any thread). The Hats row picks
 * one hat (-1 none). The Cigar row is the Soldier's own cigar while he is drawn, else the
 * other outfits' (decision 19). Turning one on turns off what clashes (decision 14). */
int outfit_acc_hat(void);
int outfit_acc_set_hat(int a);
int outfit_acc_on(int a);               /* the row's value: CIGAR as above, a hat = picked */
int outfit_acc_set(int a, int on);
/* Picking the Soldier turns his cigar on (decision 13); outfit_pick calls it. */
void outfit_acc_soldier_picked(void);
/* The Sunglasses row (decision 29): 0 Off, 1 The One's head (his goggles: read from the head, set
 * by picking it), 2 our pair over his eyes. Setting 1 picks The One's head; leaving 1 puts the
 * Head on Default. Picking The One's head (outfit_pick / _part call it) is 1: our pair and the
 * gas mask off. */
int outfit_acc_glasses(void);
int outfit_acc_set_glasses(int v);
void outfit_acc_the_one_picked(void);
/* Hats on this outfit? (not on the hunter's or the soldier's own headgear, decision 16) */
int outfit_acc_hats_fit(void);
/* Our pair drawn on this outfit? (not on The One, who wears his own goggles: that is option 1) */
int outfit_acc_glasses_fit(void);
/* The outfit drawn on him as of the game thread's last frame (any thread; -1 none). */
int outfit_acc_drawn(void);
/* Unlocks, shared with the outfits in outfits.txt (outfit.c). */
int outfit_acc_unlocked(int a);
int outfit_acc_unlock(int a, const char *why);
void outfit_acc_lock(int a);            /* -1 = all of them */
int outfit_acc_any_unlocked(void);
/* Game thread: once a frame from outfit_frame (c = the player while he is Conker in one
 * of his outfits, else 0): hangs ours, the unlocks seen in play, the cigar's smoke. */
void outfit_acc_frame(uint32_t c);
/* The attachment draw (0x000780E0, rec = the record): 1 = leave this one undrawn (the
 * game's own piece the player has not turned on, decision 15). */
int outfit_acc_hidden(uint32_t rec);
/* Around the attachment draw (game thread): our sunglasses moved over his eyes for it
 * (1 = moved; outfit_acc_draw_end puts his bone's matrix back). */
int outfit_acc_draw_begin(uint32_t rec);
void outfit_acc_draw_end(void);
/* The console's: try another place for the sunglasses: v[0..2] along his head bone's axes
 * (x, y up, z), v[3] size, v[4..6] turns about x, y, z (degrees), v[7..9] the point they turn about. */
void outfit_acc_glasses_try(const float v[10]);
/* attach_add_type (0x002B37D0) asked for: the game puts a piece on a character. */
void outfit_acc_game_adds(uint32_t c, uint32_t type);
/* The player record removed (his effects go with him). */
void outfit_acc_char_removed(uint32_t c);
/* The Soldier's own cigar (his model's _PART_CIGAR) drawn this frame? */
int outfit_acc_soldier_cigar_shown(void);
/* For the console: one line. */
void outfit_acc_state(char *out, int size);

#ifdef __cplusplus
}
#endif

#endif
