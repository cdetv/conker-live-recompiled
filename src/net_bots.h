/* Dumbots in online (System Link) matches (to-do 66; plan docs/research/mp/66-online-bots-plan.md).
 * Step 1: the host runs bots in the free slots; other machines do not see them yet. */
#ifndef NET_BOTS_H
#define NET_BOTS_H

#include <stdint.h>

int net_bots_on(void);                  /* RECOMP_ONLINE_BOTS=1 (off by default while being built) */

/* Hooks (recomp_manual.c wrappers): */
void net_bots_match_start(int begin);   /* around mp_match_start 0x0025B170 */
void net_bots_match_setup(void);        /* mp_match_setup 0x002408C0's entry */
void net_bots_level_init(void);         /* after task_mp_init 0x003692F0 */
void net_bots_classes_frame(void);      /* a custom map's class limits: a bot makes room for a person */
void net_bots_frame(void);              /* after task_mp_update 0x00369590 */
void net_bots_level_exit(void);         /* before task_mp_exit 0x003694A0 */
uint32_t net_bots_type_begin(void);     /* around bots_routes_setup 0x00341330 */
void net_bots_type_end(uint32_t saved);
uint32_t net_bots_range_begin(void);    /* around bots_set_player_range 0x0036FC80 */
void net_bots_range_end(uint32_t saved);
/* To-do 439: the same for a living bot too (he falls uncounted), and in solo Dumbots. */
int net_bots_change_side(int slot, int cls);
int net_bots_flip_side(int slot, int cls);  /* host: a dead bot to the other side as that class (to-do 434); 1 done */
void net_bots_strategy_done(void);      /* after the team strategy 0x00371160 */
void net_bots_no_opposition(void);      /* after lobby_no_opposition 0x0028FA80 (g_eax) */
uint32_t net_bots_name_begin(uint32_t ch); /* around the HUD name 0x00348480 (end: net_bots_type_end) */
void net_bots_script_query(uint32_t q); /* after the scripts' question 0x00378020 (g_eax = the answer) */
void net_bots_script_cmd(uint32_t cmd, uint32_t args); /* the scripts' multiplayer command 0x003674B0's entry
                                        * (RECOMP_BOTS_LOG probe, to-do 386) */
void net_bots_migrating(void);          /* before net_host_migrate 0x0025DD40: the leaving host's players (to-do 386) */
void net_bots_migrated(int was_host);   /* after net_host_migrate 0x0025DD40: a new host takes the old host's bots
                                         * over (to-do 386) */
int net_bots_controls(uint32_t ch);     /* the host's own bot: "controlled here" (0x00281B00) */

/* Step 2: the host's bots on the other machines. */
void net_bots_plrtick_frame(void);      /* after net_plrtick_send_all 0x0027D8D0 */
void net_bots_tick(void);               /* every frame (frame_timer_update): the host's roster */
int net_bots_bot_id(uint32_t ch, uint16_t *id, uint32_t from); /* host: a bot's network id (from: the caller) */
int64_t net_bots_char_of_id(uint16_t id, uint32_t j);   /* -1 = not a bot's id; 0 = unknown */
uint32_t net_bots_puppet_entry(uint32_t ch);            /* client: a stand-in's machine entry */
uint32_t net_bots_machine_of_id(uint16_t id, uint32_t from); /* client: a bot's id -> the host's entry */
uint32_t net_bots_apply_entry(uint32_t conn);           /* during our apply: the bot's entry */
uint32_t net_bots_slot_netid(int p);                    /* [NETPOS]: a bot's id by its slot here */

/* Step 3: kills by and of the host's bots. */
int net_bots_hold_death(uint32_t ch, uint32_t kind);    /* char_die's entry: 1 = a client's stand-in's death held */
uint32_t net_bots_fire_begin(uint32_t ch);              /* the projectile fire's entry: a host bot queues its nodes */
void net_bots_fire_end(uint32_t ctl);                   /* ... and its exit (the value fire_begin gave) */
uint32_t net_bots_shot_begin(uint32_t ch);              /* the shot 0x000AC710's entry: a host bot as a local shooter */
void net_bots_shot_end(uint32_t ctl, uint32_t ch);      /* ... and its exit (the value shot_begin gave) */
void net_bots_char_died(uint32_t ch, uint32_t from, uint32_t kind); /* after char_die 0x002CC0A0 */
void net_bots_dead_state(uint32_t ch, uint32_t from, uint32_t kind); /* after char_set_dead 0x002CB810 (to-do 477) */
int net_bots_informkiller(uint32_t dead, uint32_t rec); /* net_informkiller_send's entry: 1 = done */
int net_bots_iter_next(uint32_t it, uint32_t from);     /* after mp_player_iter_next said no more: 1 = a bot */
int net_bots_local_iter_next(uint32_t it, uint32_t from, uint32_t from2); /* the same, a local game without a
                                                                           * Dumbots setup (the kill list's names) */
uint32_t net_bots_kill_owner(uint32_t obj, uint32_t res); /* after 0x00240F70: a bot in a vehicle / gun seat owns its hit */
void net_bots_probe_hit(uint32_t victim, uint32_t attacker, uint32_t from, int after); /* RECOMP_BOTS_LOG: char_take_hit */
/* To-do 503: the character that owns x (a bolt's, a grenade's or a blast's scratch character: its shooter), by the
 * owner handles +0x23C as the game walks them (0x00315260); x itself when it owns itself. Story and matches. */
uint32_t net_bots_owner_root(uint32_t x);
void net_bots_probe_death(uint32_t ch, uint32_t from, uint32_t kind);  /* RECOMP_BOTS_LOG: char_die's entry */
void net_bots_probe_weapon(int what, uint32_t a, uint32_t res);  /* RECOMP_BOTS_LOG: 0 stance step (a = character,
                                        res = al), 1 ammo check (a = the slots' base), 2 gun flash (a = shooter) */

#endif
