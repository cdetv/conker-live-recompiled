/* The pieces of other levels that custom maps bring ("asset" lines), kept in the player's cache: asset_pieces.c. */
#ifndef ASSET_PIECES_H
#define ASSET_PIECES_H

#include "asset_cut.h"

/* At the game's start, before the game runs: every found map's pieces that aren't there yet are made, files no map needs go. */
void asset_pieces_start(const char *game_dir, const char *save_dir);
/* While the game runs (a level's load, on the game's thread): line i's piece into out[i] (malloc'd; the same pointer for lines of the
 * same piece; NULL = it can't be, the log says why), made now when it isn't there. */
void asset_pieces_get(const CutLine *line, int n, CutPiece **out);

#endif
