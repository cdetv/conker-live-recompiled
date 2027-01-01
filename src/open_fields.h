/* Free for All and Gun Game: every automatic door opens for everybody and the force fields are down (open_fields.c; the
 * user 2026-12-15, docs/game-modes.md 8). Game thread only. */
#ifndef OPEN_FIELDS_H
#define OPEN_FIELDS_H

#include <stdint.h>

void open_fields_objects(int on);               /* the level's multiplayer objects are being made (mode on / off) */
int open_fields_surface(uint32_t at);          /* is that row of the surface table a team's force field (opened now or not) */
void open_fields_object(uint32_t rec);          /* ... one object's record, after it: a door opens for both sides */
uint32_t open_fields_cmd_begin(uint32_t cmd, uint32_t args, int on);    /* the level scripts' commands 0x003674B0 */
void open_fields_cmd_end(uint32_t token, uint32_t args);
void open_fields_routes(int on);                /* the bots' routes are in: no link closed by a field */
/* A route link's flags as the level had them: the spawn spots were picked by them. */
uint16_t open_fields_link_was(int node, int link, uint16_t now);
void open_fields_frame(int on);                 /* every match frame: the fields' pictures */

#endif
