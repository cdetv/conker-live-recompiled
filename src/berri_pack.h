/* .berri packages (berri_pack.c): a zip with a manifest that holds our own
 * pictures and shapes (buttons.berri, pads.berri). */
#ifndef BERRI_PACK_H
#define BERRI_PACK_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Once at start, before the first texture: the toolkit's replacement
 * textures read through berri_read / list through berri_list. */
void berri_start(void);

/* 1 when path goes into a package ("<folders>/pads.berri/textures/..."). */
int berri_inside(const char *path);

/* A whole file, from malloc, *size its bytes: out of the package when path
 * goes into one, else from the disk. NULL when there is none. */
void *berri_slurp(const char *path, size_t *size);

/* 1 when berri_slurp would find the file. */
int berri_has(const char *path);

/* A package's manifest value (berri.json, a string or a number at its top
 * level) as text; "" and 0 when the package or the key is missing. */
int berri_info(const char *package, const char *key, char *out, size_t out_size);

/* The packages open now are closed (a package was replaced on disk). */
void berri_forget(void);

#ifdef __cplusplus
}
#endif
#endif
