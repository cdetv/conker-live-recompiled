/* One X config for every map (to-do 324; the user 2026-12-03 "a universal config", 2026-12-04: the Dumbots bot
 * setup too, "shared, cut to fit" on T.M.S. Spamono). mp_shared_config.c; SPEC 10.7 "One X config for every map". */
#ifndef MP_SHARED_CONFIG_H
#define MP_SHARED_CONFIG_H

#include <stdint.h>

int mpcfg_on(void);                     /* RECOMP_MP_SHARED_CONFIG=0 = per map (original) */

/* Hooks (recomp_manual.c wrappers): */
/* mp_map_record_find 0x00352A50 found rec (map's own, in profile prof): bring every map's record in step */
/* To-do 512 (presets, online_menus.c): map's 26-byte block of Configure rows as the profile holds it now (0 = no such
 * record); written: the bytes in mask, for every map while the shared settings are on, else this map's alone. A class the
 * map lacks: read and written in the shared block only. Game thread. */
int mpcfg_block_read(uint32_t prof, int map, uint8_t out[26]);
int mpcfg_block_write(uint32_t prof, int map, const uint8_t in[26], uint32_t mask);
void mpcfg_record_seen(uint32_t prof, int32_t map, uint32_t rec, uint32_t caller);
/* dumbots_setup_load 0x0023B4B0 / dumbots_setup_save 0x0023B5D0: the key to use (the shared entry's map) */
uint32_t mpcfg_bots_key(int32_t map);
void mpcfg_bots_loaded(int32_t map);    /* after a load: fit the working copy 0x008626F8 to the map */
void mpcfg_bots_save_begin(int32_t map);
void mpcfg_bots_save_end(int32_t map);

#endif
