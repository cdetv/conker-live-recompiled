/* Game modes of our own for multiplayer matches (game_modes.c): Free for All (to-do 427, docs/game-modes.md),
 * later Gun Game (to-do 425, docs/gun-game.md). */
#ifndef GAME_MODES_H
#define GAME_MODES_H

#include <stddef.h>
#include <stdint.h>

enum { GM_MAP = 0, GM_TDM = 1, GM_FFA = 2, GM_GG = 3 };

/* The mode this copy picked for the matches it hosts or plays alone (GM_*), and Free for All's Kill Limit (0 = Off). */
void gm_choose(int mode, int kill_limit);
int  gm_chosen(void);
int  gm_kill_limit_chosen(void);
/* Gun Game's settings (to-do 425): Weapon Order (0 Normal, 1 Reverse) and Abilities (1 On); -1 = unchanged. */
void gm_gg_choose(int reverse, int abilities);
int  gm_gg_reverse_chosen(void);
int  gm_gg_abilities_chosen(void);
const char *gm_mode_name(int mode);   /* "Map", "Team Deathmatch", "Free for All", "Gun Game" */

/* Free for All / Gun Game is in force in the match running now (the host's choice when this copy joined one);
 * gm_no_teams: either (the groundwork both share: no teams, spawns, one list, the end). */
int  gm_ffa(void);
int  gm_gg(void);
int  gm_no_teams(void);
int  gm_gg_next(int tdm);   /* Gun Game is picked for the next match (menus, loading); tdm: see game_modes.c */

/* KIND_RULES (net_xnet.c): the host's mode and Kill Limit after its flags byte; a joiner hears them. */
void gm_rules_fill(uint8_t *mode, uint8_t *kill_limit);
void gm_rules_heard(uint8_t mode, uint8_t kill_limit);
/* To-do 467: the host left (net_host_migrate 0x0025DD40, before / after it): its mode stays on the copy that takes
 * the game over; gm_session_frame (the multiplayer menus' frame): while that match lasts, its results board included. */
void gm_host_moving(int in_match);
void gm_host_moved(void);
void gm_session_frame(int in_match);

/* Wrappers in recomp_manual.c call these (each returns at once outside Free for All). */
uint32_t gm_kill_begin(uint32_t hitter, uint32_t victim);     /* mp_kill_bookkeeping 0x00241000 */
void     gm_kill_end(uint32_t token);
void     gm_event_points(uint32_t event, uint32_t pkills);    /* mp_event_points 0x00344F50, after it */
void     gm_char_died(uint32_t ch, uint32_t was_alive);       /* char_die 0x002CC0A0, after it */
uint32_t gm_char_alive_before(uint32_t ch);                   /* ... before it */
uint32_t gm_aim_begin(uint32_t team_arg);                     /* aim_assist_list_enemies 0x002FA7B0 */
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
void     gm_state_frame(void);                                /* player_state_machine's wrapper, before the call */
void     gm_mp_frame(void);                                   /* task_mp_update's wrapper, after the call */
void     gm_lives_back(void);                                 /* the multiplayer menus' frame: Number of Lives back */
void     gm_match_setup(void);                                /* mp_match_setup's wrapper, before the call */
int      gm_end_check(void);                                  /* mp_round_end_check 0x00241760: -1 = the game's */
int      gm_hit_ignored(uint32_t victim);                     /* char_take_hit 0x002EDDD0: 1 = no hit (the end) */
void     gm_class_built(uint32_t inv);                        /* mpclass_build 0x0032DE20, after it: no Med Gun */
void     gm_class_new_begin(uint32_t ch, uint32_t flag);      /* mpclass_new 0x0032D650 (class, char, flag) */
void     gm_class_new_end(uint32_t inv);                      /* ... after it (eax = the inventory): Gun Game's */
uint32_t gm_score_begin(uint32_t scorer);                     /* mp_score_event 0x00242BC0, before it: his row */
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
void     gm_text_line(const char *utf8, int y, float scale);   /* one centred gold line this frame (task_mp_update) */
void     gm_death_recap_frame(void);                           /* to-do 509: the death recap (task_mp_update) */
void     gm_death_recap_draw(int view);                        /* ... its line and picture (mp_hud_draw, after it) */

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

#endif
