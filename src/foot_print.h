/* The footprints the game's disc lacks (to-do 444; foot_print.c). */
#ifndef CONKER_FOOT_PRINT_H
#define CONKER_FOOT_PRINT_H

#include <stddef.h>
#include <stdint.h>

/* A footprint picture (its carved bytes, changed in place) in the colours of what `out`'s name ends in: "_honey" or
 * "_snot". 1, or 0 when the file is not a picture of the kind this was made for. */
int foot_print_make(uint8_t *file, size_t size, const char *out);

#endif
