/* The custom multiplayer maps' files (to-do 444, docs/berri-exe.md 3), found and read line by line: map_files.c. */
#ifndef MAP_FILES_H
#define MAP_FILES_H

#include <stddef.h>
#include <stdint.h>

#define MAP_PATH_CAP 1024

/* An open map text. map_text_gets is fgets; a line that starts with '@' is the editor's and is left out. */
typedef struct { char *text; const char *p; } MapText;

/* path: a file on the disk (a .berriproj, .mpmap, .recipe, a route's .txt), or a file inside a map package:
 * "pack:<package on the disk>|<package in it, "" = none>|/<file>". 1 = open. */
int   map_text_open(MapText *t, const char *path);
char *map_text_gets(char *buf, int n, MapText *t);
void  map_text_close(MapText *t);

/* Any file beside an open-able map's text (its path as above), whole and malloc'd; NULL = not there. */
uint8_t *map_file_take(const char *map_path, const char *name, size_t *n);

/* Looks for maps again: maps\mp.berri (the official ones). A build with CONKER_ANY_MAPS (the Berri branch's: the editor's Test) also looks into addons\maps\multi\*.berrimp, *.berri beside the program,
 * then the folders of the developer switch RECOMP_CUSTOM_MAPS (';' between them; also .berriproj, .mpmap and .recipe
 * files, there and one folder down). A file that can't be read is one log line. Returns how many. */
int map_files_scan(void);
const char *map_files_path(int i);              /* map i for map_text_open, NULL past the last */
/* The same for the single-player maps: addons\maps\single\*.berrisp (a zip with a *.spmap), *.berri, the folders of RECOMP_USER_MAPS. A list of
 * their own: nothing of the multiplayer's list sees them. */
int map_files_single_scan(void);
const char *map_files_single_path(int i);
int map_files_mods_scan(void);                  /* and the Story Edits: addons\mods\*.berrimod (a zip with a *.spedit), the folders of RECOMP_USER_MODS */
const char *map_files_mods_path(int i);

/* The story levels the found maps play in, each once (a "world <name>" line), up to max. */
int map_files_worlds(char (*names)[32], int max);
int map_files_rules(const char *world); /* which other original's rules the "modes" lines name of the maps on that world (NULL = of all): 1 One Flag, 2 Tower Hold */

/* ---- zips (also for the test, tests/caff) ---- */
/* The file `name` ("" = the first that ends with `ending`) of a zip in memory, malloc'd with a 0 after it; NULL = none. */
uint8_t *zip_take(const uint8_t *zip, size_t n, const char *name, const char *ending, size_t *n_out);
/* Name i of the zip's list: 0 = past the last or no zip. */
int zip_name(const uint8_t *zip, size_t n, int i, char *out, size_t cap);
/* Raw deflate data to exactly n_out bytes; 0 = fine. */
int zip_inflate(const uint8_t *in, size_t n, uint8_t *out, size_t n_out);

#endif
