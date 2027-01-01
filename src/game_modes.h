/* Game modes of our own for multiplayer matches (game_modes.c): Free for All (to-do 427, docs/game-modes.md),
 * later Gun Game (to-do 425, docs/gun-game.md). */
#ifndef GAME_MODES_H
#define GAME_MODES_H

#include <stddef.h>
#include <stdint.h>
#include "attack.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The numbers go over the network (KIND_RULES) and are fixed: 4 Infection (to-do 439), 5 King of the Hill (521), 6 Hold the
 * Bat (522), 7 Juggernaut (523), 8 Attack and Defend (custom maps only); 5 and 6 are kept for them until they are built (gm_mode_known). */
enum { GM_MAP = 0, GM_TDM = 1, GM_FFA = 2, GM_GG = 3, GM_INF = 4, GM_KOTH = 5, GM_BAT = 6, GM_JUG = 7, GM_ATTACK = 8 };
int  gm_mode_in_play(void);             /* the mode of the match being loaded or played: GM_* */
int  gm_mode_picked(void);              /* the mode the next match of this copy will have */
int  gm_mode_known(int mode);           /* a mode this version has */
const char *gm_mode_word(int mode);     /* its word in settings.ini and the console: "ffa", "infection" ... */
int  gm_of_row(int v);                  /* the Gamemode row's value (0 Map ... 5 Juggernaut) -> GM_*, and back; how many there are */
int  gm_row_of(int gm);
int  gm_rows(void);
int  gm_mode_parse(const char *s);      /* ... and back, -1 = none of them */

/* The mode this copy picked for the matches it hosts or plays alone (GM_*), and Free for All's Kill Limit (0 = Off). */
void gm_choose(int mode, int kill_limit);
int  gm_chosen(void);
int  gm_kill_limit_chosen(void);
/* Team Deathmatch's own Kill Limit, the host's: the kills of a whole team that win, 0 = Off (the default), 5-100. With one
 * there is no Number of Lives. */
void gm_team_limit_choose(int kills);
int  gm_team_limit_chosen(void);
/* Gun Game's settings (to-do 425): Weapon Order (0 Normal, 1 Reverse) and Abilities (1 On); -1 = unchanged. */
void gm_gg_choose(int reverse, int abilities);
int  gm_gg_reverse_chosen(void);
int  gm_gg_abilities_chosen(void);
const char *gm_mode_name(int mode);   /* "Map", "Team Deathmatch", "Free for All", "Gun Game" */

/* Party mutators (to-do 511), the host's choice, in every mode: bits of gm_mut_choose / gm_mut_chosen (this copy's own
 * pick) and of gm_mut_now (in force in the match running now: the host's on a joiner, 0 outside a match). */
enum { GM_MUT_BIG_HEADS = 1, GM_MUT_LOW_GRAVITY = 2, GM_MUT_ONE_SHOT = 4, GM_MUT_VAMPIRE = 8, GM_MUT_ALL = 15 };
#define GM_MUTS 4
void gm_mut_choose(int bits);
int  gm_mut_chosen(void);
int  gm_mut_now(void);
int  gm_mut(int which);
int  gm_mut_parse(const char *s);      /* "off", "all", a number 0-15 or bigheads,lowgravity,oneshot,vampire; -1 = neither */
void gm_mut_text(int bits, char *out, size_t n);       /* the same words back ("off" for none) */

/* Weapon sets (to-do 438), the host's choice for Free for All and Team Deathmatch: every class carries the set's weapons.
 * gm_set_now = the set in force in the match running now (the host's on a joiner), GM_SET_NORMAL = the classes' own. */
enum { GM_SET_NORMAL, GM_SET_SNIPERS, GM_SET_MELEE, GM_SET_EXPLOSIVES, GM_SET_PISTOLS, GM_SET_AUTOMATICS, GM_SETS };
void gm_set_choose(int set);
int  gm_set_chosen(void);
int  gm_set_now(void);
unsigned gm_set_weapon(int k);         /* the set in force: 0, 1 its weapons, 2 its grenade; 0 = none */
const char *gm_set_name(int set);      /* "Normal", "Snipers" ... (any thread) */
int  gm_set_parse(const char *s);      /* that name, any case; -1 = none of them */
/* One Shot around char_take_hit 0x002EDDD0 (key = the hit's damage key; mul = its multiplier, handed back as it must be)
 * and inside it at the damage itself 0x002F7D20. begin returns what end puts back (a hit can lead to another). */
typedef struct { uint32_t victim; uint16_t sum; uint8_t sum_put; } GmOneShot;
GmOneShot gm_one_shot_begin(uint32_t victim, uint32_t attacker, uint32_t key, float *mul);
void      gm_one_shot_end(GmOneShot before);
int32_t   gm_one_shot_damage(uint32_t ch, int32_t damage);

/* Free for All / Gun Game is in force in the match running now (the host's choice when this copy joined one);
 * gm_no_teams: either (the groundwork both share: no teams, spawns, one list, the end). */
int  gm_ffa(void);
int  gm_gg(void);
void gm_one_base_pane(uint32_t c);       /* to-do 444: the respawn-point pane of a map with one base a team */
int  gm_no_teams(void);
/* Any mode of ours, Infection too, which has teams (SHC against Tediz): the end, the winner shown, open doors, no automatic
 * turrets. gm_now: which one (GM_*), 0 none. gm_mode_next: as gm_gg_next below, for any of them. */
int  gm_ours(void);
int  gm_now(void);
int  gm_infection(void);
int  gm_jug(void);
int  gm_attack(void);
int  gm_mode_next(int mode, int tdm);
int  gm_teams_next(void);               /* Capture the Flag and its kind, Team Deathmatch: a side's classes are its own business */
int  gm_unlimited_lives(int mode);      /* Number of Lives means nothing in it */
int  gm_no_lives_next(int tdm);         /* ... and it is the next match's */
/* Infection's own setting, the host's: how many start as Tediz (0 one player, 1 one in four, 2 one in three, 3 half). */
void gm_inf_choose(int start);
int  gm_inf_start_chosen(void);
int  gm_inf_start_now(void);            /* in this match (the host's on a joiner) */
/* Instant Infection (the user 2026-12-26: "toggle one hit dagger kills on and off (this is only for infected players)"). */
void gm_inf_instant_choose(int on);
int  gm_inf_instant_chosen(void);
/* Juggernaut's own setting, the host's: the points that win (0 = Off, 5-50). */
void gm_jug_choose(int points);
int  gm_jug_points_chosen(void);
int  gm_win_limit(void);                /* this match's: Free for All's or a team's kills, or Juggernaut's points that win, 0 = Off or none of them */
/* Friendly Fire (to-do 550), the host's, for the modes with friends in them; on by default. */
void gm_ff_choose(int on);
int  gm_ff_chosen(void);
uint32_t gm_tag_name(uint32_t ch, uint32_t name);      /* a name tag's words (guest, wide): the Juggernaut's are ours */
int  gm_tag_gold(uint32_t ch);          /* ... and its colour: 1 = gold */
int  gm_sides_held(void);               /* tag_is_friend must not put sides back to the Dumbots setup's */
/* The weapons a mode gives a player whatever his class: 0xFFFF = none for him, else the id of number k (0 past the end). */
unsigned gm_mode_weapon(uint32_t ch, int k);
int  gm_gg_next(int tdm);   /* Gun Game is picked for the next match (menus, loading); tdm: see game_modes.c */

/* KIND_RULES (net_xnet.c): the host's mode and Kill Limit after its flags byte; a joiner hears them. */
void gm_rules_fill(uint8_t *mode, uint8_t *kill_limit);
void gm_rules_heard(uint8_t mode, uint8_t kill_limit);
/* To-do 467: the host left (net_host_migrate 0x0025DD40, before / after it): its mode stays on the copy that takes
 * the game over; gm_session_frame (the multiplayer menus' frame): while that match lasts, its results board included. */
void gm_host_moving(int in_match);
void gm_host_moved(void);
void gm_session_frame(int in_match);
void gm_lobby_frame(void);              /* to-do 444: hosting, in the lobby: a mode the map picked does not offer gives way at once */

/* Wrappers in recomp_manual.c call these (each returns at once outside Free for All). */
uint32_t gm_kill_begin(uint32_t hitter, uint32_t victim);     /* mp_kill_bookkeeping 0x00241000 */
void     gm_kill_end(uint32_t token);
void     gm_event_points(uint32_t event, uint32_t pkills, uint32_t pdead);    /* mp_event_points 0x00344F50, after it */
void     gm_char_died(uint32_t ch, uint32_t was_alive);       /* char_die 0x002CC0A0, after it */
uint32_t gm_char_alive_before(uint32_t ch);                   /* ... before it */
uint32_t gm_aim_begin(uint32_t team_arg, uint32_t looker);                   /* aim_assist_list_enemies 0x002FA7B0 */
uint32_t gm_aim_end(uint32_t token, uint32_t list, uint32_t n);
uint32_t gm_swap_begin(uint32_t cand, uint32_t other);        /* a player's team made the other's opposite */
void     gm_swap_end(uint32_t token);
uint32_t gm_tag_friend(uint32_t target, uint32_t viewer, uint32_t was);   /* tag_is_friend 0x003488E0, after */
void     gm_kill_line_args(uint32_t args);                    /* 0x0027A1F0 from the kill line (return 0x002606EF) */
void     gm_kill_line_added(void);                            /* 0x0027A1F0, after it: no '%' / '#' from a name */
int      gm_turret_idle(uint32_t sentry);                     /* sentry_ground_target_pick 0x003BBFE0: 1 = no target */
int      gm_team_greyed_off(void);                            /* dumbots_team_greyed 0x0023BD70: 1 = no side greyed */
int      gm_even_teams_off(void);                             /* a joiner's lobby: 1 = read Even Teams as off */
int      gm_gg_stage_force(int player, int stage);            /* console ggstage: -1 no Gun Game, -2 not ours */
void     gm_gg_stages_text(char *out, size_t n);              /* "player:stage/kills ..." */
int      gm_one_side_ok(void);                                /* lobby_no_opposition 0x0028FA80: 1 = one side may start */
uint32_t gm_head_count(uint32_t team, uint32_t n);            /* team_head_count 0x002278E0 as mp_kill_event asks it */
void     gm_spawn_point(uint32_t esp_at_entry, uint32_t gen_ret);   /* mp_spawn_point_get 0x002B6FD0, after it */
void     gm_board_team_kills(uint32_t board, uint32_t args);     /* Team Deathmatch: each team's kills for its score, args = (Tediz, SHC) */
int      gm_out_view(int view);                              /* 1 = that view's player lost the last life of a tie's showdown */
void     gm_state_frame(void);                                /* player_state_machine's wrapper, before the call */
void     gm_mp_frame(void);                                   /* task_mp_update's wrapper, after the call */
void     gm_lives_back(void);                                 /* the multiplayer menus' frame: Number of Lives back */
int      gm_jug_headshot(uint32_t victim, uint32_t rec, uint32_t key);
int      gm_head_stays(uint32_t victim);                        /* 0x00132AA0, a headshot takes the head off: 1 = not his */
int      gm_reload_walks(uint32_t ch);                          /* the Strayfur's reload doesn't hold him in place */
int      gm_bot_tk_stats(uint32_t kind, uint32_t victim);       /* 0x00345F90 for a teammate who is a bot: 1 = left out */
void     gm_match_setup(void);                                /* mp_match_setup's wrapper, before the call */
void     gm_skip_match(void);                                /* the host, in every mode: a vote skipped it (to-do 430) */
int      gm_host_can_end(void);                               /* to-do 576: this PC hosts a networked match not decided yet */
void     gm_host_end_match(void);                             /* ... and ends it now: a draw, the results board, the lobby */
int      gm_end_check(void);                                  /* mp_round_end_check 0x00241760: -1 = the game's */
/* char_take_hit 0x002EDDD0: 1 = no hit (the end; a teammate's with Friendly Fire off) */
int      gm_hit_ignored(uint32_t victim, uint32_t attacker, uint32_t key);
int      gm_foes(int a, int b);                               /* two slots are enemies, in every mode */
void     gm_class_built(uint32_t inv);                        /* mpclass_build 0x0032DE20, after it: no Med Gun */
void     gm_class_new_begin(uint32_t ch, uint32_t flag);      /* mpclass_new 0x0032D650 (class, char, flag) */
void     gm_class_new_end(uint32_t inv);                      /* ... after it (eax = the inventory): Gun Game's */
uint32_t gm_score_begin(uint32_t scorer, uint32_t other, uint32_t event);     /* mp_score_event 0x00242BC0, before it: his row */
void     gm_score_event(uint32_t scorer, uint32_t event, uint32_t row_before);  /* ... after it */
void     gm_kill_args(uint32_t esp);                          /* mp_kill_bookkeeping's arguments, before it */
uint32_t gm_ammo_begin(uint32_t mode, uint32_t rec, uint32_t ch);  /* weapon_ammo_spend 0x00331BF0: Gun Game's ammo */
void     gm_hit_taken(uint32_t victim, uint32_t attacker, int before);  /* char_take_hit, after it (energy before) */
void     gm_ammo_end(uint32_t token);
void     gm_objects_name(uint32_t name, uint32_t rec);        /* mp_object_init_from_name, after it */
uint32_t gm_objects_begin(void);                              /* mp_object_init_from_name 0x002B5870: no ordnance */
void     gm_objects_end(uint32_t token);
void     gm_board_row_push(uint32_t ret, uint32_t row, uint32_t elem);  /* 0x0022D760, before it */
void     gm_name_seen(uint32_t ch, uint32_t wname);           /* hud_char_name 0x00348480, after it */
void     gm_results_title(void);                              /* the results' title list 0x0020C200 from 0x001FA336, after it */
int      gm_board_begin(uint32_t flag_at);                    /* mp_board_fill_compare 0x002281A0, before it */
uint32_t gm_board_end(uint32_t list_a, uint32_t list_b, uint32_t pwin, uint32_t ptie, uint32_t al);   /* after */
uint32_t gm_board_draw_begin(void);                           /* mp_board_draw 0x0022AD60: the header's text */
void     gm_board_draw_swap(uint32_t text, int put);
int      gm_board_team_scores_off(void);                      /* 0x002284F0: 1 = skipped */
void     gm_hud_view(uint32_t hud);                           /* mp_hud_draw 0x001C7C60, before it */
int      gm_hud_scores_off(void);                             /* mp_hud_team_scores_draw 0x001CB330: 1 = skipped */
void     gm_bots_sight_after(void);                           /* bots_team_strategy 0x00371160, after it */
uint32_t gm_bot_foes_begin(uint32_t bot);                     /* a bot's friend checks (end: gm_swap_end) */
uint32_t gm_char(uint32_t slot);                              /* a player's character by its slot, 0 none */
int      gm_mode_icon_off(void);                              /* 0x001CC770 from 0x001C9196 (the mode by L): skip */
void     gm_radar_person(uint32_t n);                         /* the radar's per-person callback 0x0037A5E0, after */
float    gm_hit_scale(uint32_t victim, uint32_t attacker);    /* char_take_hit: the hit's multiplier, 0 = as it is */
int      gm_winner_camera(uint32_t cam);                      /* camera_update_view_matrix: 1 = our view */
int      gm_showing_winner(void);                             /* the winner is being shown (the follow cam's hint off) */
/* Gun Game's class change while alive (to-do 456): the class list's request 0x00296520 from 0x001F86D1 (ecx = the
 * local player, [esp+4] = the class): 1 = held for the question box (skip the call); the pause's pad word just read
 * (sub_002161C0, return 0x001F7F31): the box's A / B, and the box drawn. */
int      gm_class_pick(uint32_t local, uint32_t cls);
void     gm_class_picked(uint32_t local);                       /* ... and after the game's own answer to it */
int      gm_class_locked(void);                                 /* Infection after its countdown: no class change */
int      gm_class_free(uint32_t ret, int was);                  /* 0x00292E10 "is this class free", after it */
void     gm_text_line(const char *utf8, int y, float scale);   /* one centred gold line this frame (task_mp_update) */
void     gm_death_recap_frame(void);                           /* to-do 509: the death recap (task_mp_update) */
void     gm_death_recap_draw(int view);                        /* ... its line and picture (mp_hud_draw, after it) */

/* Match awards (to-do 510, match_awards.c): a slot (0-15) of the match, in any mode; the game thread. */
int      gm_match_live(void);                  /* a match runs (its results not begun) */
int      gm_slot_there(int p);                 /* a player or bot holds it */
int      gm_slot_alive(int p);
int      gm_slot_kills(int p);                 /* the boards' number */
int      gm_slot_killer(int p);                /* a dead one's killer (maybe himself), -1 none */
int      gm_slot_class_change(int p);          /* he is "dead" of a class change (the kill list says so too) */
int      gm_slot_same_side(int a, int b);      /* 0 always without teams */
void     gm_slot_name(int p, char *out, size_t n);     /* UTF-8, the name filter applied; "" unknown */
void     gm_slot_name_forget(int p);           /* the slot is another player's now */
void     gm_slot_keys(uint32_t keys[16]);      /* bit 31 | id << 8 | local player, as the host sends them; 0 none */
void     gm_kill_list_say(const char *utf8);   /* a line of ours in the kill list */

/* For the modes in files of their own (infection.c); the game thread. */
int      gm_joiner(void);              /* a joiner of a network game: the host decides */
int      gm_slot_owned(int p);         /* this machine runs him (a human here, or a bot of its own) */
int      gm_slot_side(int p);          /* 0 SHC, 1 Tediz: the side of his next spawn */
int      gm_slot_key(int p, uint8_t k[3]);     /* his network key, as the host's messages name him; 0 none */
int      gm_key_slot(const uint8_t k[3]);      /* ... and back, -1 nobody here has it */
int      gm_weapons_rebuild(int p);    /* a living player's weapons built again (mode_weapons); 0 = not now */
int      gm_showdown(void);            /* the tied players play it off */
float    gm_clock(void);               /* the match's seconds */
int      gm_out_of_seat(int p, int guns);  /* own player in a vehicle (guns: or at a mounted gun): put out, 1 = he was */
const char *gm_tr(const char *en);     /* our words in the game's language */
/* The mode block in the match's state (host_tx): [0] the mode it belongs to, the rest that mode's own. */
#define GM_MODE_BLOCK 14

int      gm_class_respawn(int i);       /* 1 = player i is dead of Gun Game's Change Now: straight to the respawn */
void     gm_pause_input(void);
/* The Sinurator's flames for every class in Gun Game (to-do 449): the flame effect's emitter 0x000D1DB0 ([esp+4] = the
 * effect) tests the holder's class for the Thermophile: begin = a token for end (0 = nothing changed). */
uint32_t gm_flame_begin(uint32_t eff);
void     gm_flame_end(uint32_t token);

/* KIND_RULES after the mode (net_xnet.c): the match's state, the host's to its joiners. At most GM_RULES_EXT_MAX
 * bytes (16 players: 215; the first build's 160 held 15 at most, and a full match sent none of it). */
#define GM_RULES_EXT_MAX 256
int      gm_rules_fill_ext(uint8_t *out, int cap);
void     gm_rules_heard_ext(const uint8_t *p, int len);

/* The score line (to-do 465, score_line.cpp): what one local player's view shows, worked out once a frame on the game
 * thread. 0 = no such view. place: 1 + the players ahead of him by the boards' ranking; limit: the Kill Limit (0 = Off)
 * or Gun Game's weapons; value: his kills or his weapon; lead_age: seconds since he took (lead_won) or lost the lead,
 * -1 none lately; shown: not under the pause board, dead, or once the match is decided. */
typedef struct {
    int views, shown, gun_game;
    int mode;                           /* GM_*; Infection: value = the SHC left, the rest unused; Juggernaut: points */
    AttackView atk;                     /* Attack and Defend: the open goal as this view's player sees it */
    int is_jug;                         /* Juggernaut: he is it himself */
    char who[48];                       /* ... else who is (UTF-8), "" nobody */
    int slot, place, players, value, limit, tied;
    int lead_won;
    float lead_age;
} GmStanding;
#define GM_LEAD_SHOW_S 2.0f
int      gm_standing(int view, GmStanding *out);
int      score_line_up(void);                /* any thread: something to draw */
void     score_line_draw(void *dev, unsigned w, unsigned h);
void     score_line_place(int top);          /* the console: 1 = at the top middle, to compare */

/* The console's ffaspots: the map's spawn spots of our own. */
int      gm_spot_count(void);
int      gm_spot_get(int n, float *x, float *y, float *z, float *heading);
int      gm_spot_go(int n, float face);     /* face: a heading to try (degrees), < 0 = the spot's own */
void     gm_spots_redo(void);

/* The console's spawns (spawn_tour.c, to-do 474): a spot's yaw byte; the map's own spawn points, closed ones too (side 0
 * SHC, 1 Tediz, 2 both, 3 closed); player 1 put at p facing as a spawn with that yaw faces (the game thread, a few frames
 * in a row); its matches are Free for All whatever the pick (1 / 0 sets, -1 asks). */
uint8_t  gm_spot_yaw(int n);
int      gm_point_count(void);
int      gm_point_get(int n, float p[3], float *heading, uint8_t *yaw, int *side, char *name, size_t size);
void     gm_place_player(const float p[3], uint8_t yaw);
float    gm_player_looks(void);              /* where player 1 looks (degrees, as a spawn's heading), -1 none */
uint8_t  gm_heading_yaw(float heading);      /* that heading as a spawn's yaw byte */
void     gm_points_turn(void);               /* the map's own points that faced a wall (k_point_heading) */
int      gm_tour_mode(int on);

#ifdef __cplusplus
}
#endif

#endif
