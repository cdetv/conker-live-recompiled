/* A custom multiplayer map's own picture in the map list (to-do 444): map_picture.c. */
#ifndef MAP_PICTURE_H
#define MAP_PICTURE_H

#include <stddef.h>
#include <stdint.h>

/* The picture file (PNG, any size) beside a map's text (its path as map_files.h gives it) made ready for the game, in the
 * asset cache: its folder's name below MPlevelpictures into out (11 bytes), or 0 = none that can be read (the log says
 * why once). Costs a hash when it is there already. */
int map_picture_folder(const char *map_path, const char *file, char out[11]);

/* For the editor too: 8-bit PNG (grey, RGB, palette, with or without alpha, not interlaced) to RGBA rows, malloc'd; NULL = not
 * one. Any picture to any size (the mean of what each pixel covers). */
uint8_t *png_read(const uint8_t *png, size_t n, uint32_t *w, uint32_t *h);
void picture_resize(const uint8_t *rgba, uint32_t w, uint32_t h, uint8_t *out, uint32_t ow, uint32_t oh);

#endif
