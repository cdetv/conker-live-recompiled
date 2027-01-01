/* Custom multiplayer maps (to-do 444): custom_maps.c, its bot graph custom_maps_nav.c. Called from the game's wrappers in
 * recomp_manual.c unless it says otherwise. */
#ifndef CUSTOM_MAPS_H
#define CUSTOM_MAPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the menus: the map list's custom maps, their rows in the game's map table ---- */
void cmap_menus_frame(void);                    /* the multiplayer menus, every frame, before them */
void cmap_maplist_before(void);                 /* round mp_map_list_run 0x0023FAD0 */
void cmap_maplist_after(void);
void cmap_maplist_rows(void);                   /* before the list's rows 0x0020C570 */
void cmap_picture(uint32_t ret);                /* at the picture panel's start and end, with the return address */
void cmap_lookup_begin(void);                   /* round the two lookups of a map's id from the network */
void cmap_lookup_end(void);
int  cmap_map_players(int index);               /* the most players of the custom map index means (or of the one hovered / picked on it); 0 = none */
int  cmap_map_donor(int index);                 /* a map index -> its donor's, the original map whose rules it uses */
const char *cmap_map_name(int index);           /* a custom map's name, NULL = not one */
int  cmap_no_brief(void);                        /* the map picked is a custom one: no Mission Brief movie of its own */
int  cmap_modes(int index);                     /* the modes a map offers: a bit a value of the Gamemode row (1 Map, 2 Team Deathmatch ... 32 Juggernaut) */
#define CMAP_ONEFLAG 6                  /* the Gamemode row's values after the port's own: the Map mode under Spamono's, The Ditch's rules */
#define CMAP_TOWER   7
#define CMAP_PADS    8                  /* ... Castle Von's (Front Line), Three Towers' */
#define CMAP_THREE   9
#define CMAP_ATTACK 10          /* a mode of ours with a value after those four, as it is offered on custom maps only */
void cmap_rules_want(int v);            /* ... picked: one of them, 0 = Capture the Flag */
int  cmap_rules_here(int map);          /* does that map's row have them? */
int  cmap_rules_wanted(void);
void cmap_rules_sync(void);             /* the map index on the row of the rules picked (host, alone) */
/* Attack and Defend (attack.c): the map's goals in their order, which side attacks, the gates and level parts as they are after so many have
 * fallen, the bots' node (its index) nearest a place. */
typedef struct {
    float p[3], r, secs;
    int blow;                           /* a charge that burns first, else it falls at once */
    char name[40];
} CmapGoal;
int  cmap_live_ask(const char *path);    /* the map's text again, for the match that is on (the Berri Editor); 0 = one is under way */
const char *cmap_live_answer(void);     /* its answer, NULL = not yet */
int  cmap_info_lines(int index, uint32_t *text, int max);       /* a map with an author or a description: what the map list's panel says, a guest wide string a line; 0 = not one */
int cmap_mule(void);                            /* 1 = a terminal of this map has the Mule 52 (sub_0032DAE0) */
void cmap_object_name(uint32_t name, uint32_t rec);     /* mp_object_init_from_name, after it: the Mule's record is only there to make them from */
uint32_t cmap_base_text(const char *key);       /* a base's name for the respawn pane, by its spawn group ("FORTSUBT"), 0 = not ours */
int  cmap_goals(const CmapGoal **g);
int  cmap_gate_tris(int goal, void (*cb)(void *, const float *), void *ctx);     /* what is solid of the gates that goal opens; 0 = it opens none */
int  cmap_attackers(void);
void cmap_gates(int stage);
int  cmap_node_near(const float *p);
int  cmap_class_limit(uint32_t kind);   /* how many of that kind of class a side may have on the map picked, 16 = any number */
void cmap_settings_on(int test);        /* the map's own lives, minutes, radar into the match's settings; ..._back: the host's again */
void cmap_settings_back(void);
int  cmap_respawn_ticks(void);          /* how long the dead wait on this map, in 60ths; 0 = as the game has it */
int  cmap_mode_top(int index);                  /* the last of them */
int  cmap_mode_row(const char *word);           /* the row's value for it, -1 none */
int  cmap_mode_by_word(const char *word);       /* "ctf" ... "jug" as a map's file writes them -> GM_*, -1 none */
const char *cmap_mode_word(int gm);
int  cmap_mode_fit(int index, int v, int dir);  /* mode v (0-3), or the nearest one the map offers */
int  cmap_find_again(const char *name);         /* the map files read again; the index of the map with this name, -1 none */
int  cmap_map_known(uint32_t id);               /* this copy has the custom map with this id */

/* ---- a match: a story level's world under the donor's rules ---- */
void cmap_level_change(int level);              /* the level change's entry, before the packages are registered */
void cmap_level_loading(int level);             /* the load's start ... */
void cmap_level_loaded(void);                   /* ... and end */
void cmap_objects(int level);                   /* the level's objects are about to be made */
void cmap_frame(void);                          /* every frame */
void cmap_parts_now(void);                      /* the map's "part" lines, for a single-player map (story_map.c) */
void cmap_drown(uint32_t c);                    /* he drowns, when this copy runs him */
void cmap_swim_air(uint32_t c, float air[2]);
int  cmap_swim_top(uint32_t c, float *top);     /* the character swims in water "To swim in": the surface over him */
uint32_t cmap_level_name(uint32_t level);
uint32_t cmap_donor_package(uint32_t folder, uint32_t name);
int  cmap_surface_off(void);
uint32_t cmap_donor_level(void);
void cmap_surface_make(void);
int  cmap_nav_after(void);                      /* 1 = our bot graph is in */
void cmap_nav_frame(void);
int  cmap_part_resting(uint32_t inst);
/* 1 = the level's objects are being made and some have their model in a loose file: in a match the game doesn't wait for one by itself. */
int cmap_models_wait(void);
/* A "levelbit" or "levelpart" line as an object's record at dst (0x48 bytes) for a single-player map; name: 128 bytes for its model's name. How many (0, 1). */
#include "map_doors.h"
int cmap_object_record(const char *line, int world, uint32_t dst, uint32_t name, MapDoor *door);
void cmap_object_moved(uint32_t ob);            /* its place was changed: its matrix and sphere made anew */
int cmap_object_middle(uint32_t ob, float mid[3], float *half);      /* the middle of what is solid of it, half its height (or NULL); 0 = nothing is */
int  cmap_job_areas(uint32_t job, uint32_t bot);
void cmap_job_after(uint32_t job, uint32_t bot);
int  cmap_guard_link(uint32_t a, uint32_t b);
int  cmap_guard_job(uint32_t job, uint32_t bot);
int  cmap_job_placeless(uint32_t job);          /* a bot's job whose places the map doesn't have */
void cmap_sky(void);
void cmap_fog(void);
float cmap_big(void);                          /* how many times as big as in the story the level is ("scale") */
void cmap_zones(uint32_t records, uint32_t n);
void cmap_placed(uint32_t n);
uint32_t cmap_lighting_name(uint32_t name);
int  cmap_custom_world(void);                   /* 1 = the match plays on a story level's world */
int  cmap_story_level(void);                    /* which (0 = BullPaddock), -1 none */
void cmap_land_begin(uint32_t c);               /* round floor_contact 0x002EC0F0: a long fall onto the story's soft ground */
void cmap_land_anim(uint32_t c, uint32_t sp);   /* an animation asked for (0x002F1790's entry, its stack) */
void cmap_land_end(uint32_t c);
int  cmap_ffa_spot(int n, float p[3], float *heading);   /* the map's own n-th spawn spot without teams, 1 = there is one */
int  cmap_match_package(const char *level);     /* Level\<level> belongs to the match under way (caff_redirect.c) */
const char *cmap_armed_path(void);              /* that map's file (map_files.h), NULL = none */
int  cmap_armed(void);                          /* a custom map picked in the list loads or plays */

/* ---- for developer tools: a map set up without the list ---- */
int  cmap_world_set(int world, uint32_t rules); /* a story world under a multiplayer level's rules without the list */
void cmap_text_reset(void);                     /* a map's text line by line, without the list */
int  cmap_line(const char *kw, const char *line, const char *path);
const char *cmap_in_mode(const char *line, char kw[16]);    /* "in <modes> <line>": the line, NULL = not in the mode that runs */
float cmap_level_scale(void);
uint32_t cmap_level_mesh(void);                 /* the collision mesh that takes added parts */
void cmap_parts_adding(uint32_t have);          /* ... called before that, with how many it has */
#define CMAP_PARTS_MAX 256
int cmap_level_parts(uint32_t *e, int max);     /* the level's own collision parts, all its meshes */
void cmap_tris(void (*cb)(void *, const float *), void *ctx);    /* every collision triangle, world units */
void cmap_walls(void (*cb)(void *, const float *), void *ctx);
int cmap_solid_objects(void (*cb)(void *, const float *), void *ctx);   /* the story objects that never move; how many */
extern void (*cmap_more_walls)(void (*cb)(void *, const float *), void *ctx);
extern int (*cmap_tri_gone)(const float *q);   /* 1 = that collision triangle won't be there in the match */
extern int cmap_dev_packages;                   /* a folder of the developer's serves the level packages */
const float *cmap_nav_nodes(int *n, const uint16_t (**links)[8]);       /* the last bot graph: x y z radius a node */

#ifdef __cplusplus
}
#endif
#endif
