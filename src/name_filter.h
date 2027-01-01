/* The offensive-name filter (to-do 406; name_filter.c). */
#ifndef NAME_FILTER_H
#define NAME_FILTER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* in with each word of the list in it as '*' into out (outn bytes): 1 = something was hidden. Any thread. */
int name_filter_censor(const char *in, char *out, size_t outn);
/* The same for a sentence (to-do 428, text chat; UTF-8): word by word, and letters spaced out. */
int name_filter_censor_text(const char *in, char *out, size_t outn);
/* settings.ini [display] mp_name_filter (F2, the Multiplayer page): on by default. */
int name_filter_on(void);
/* 0x00299D60's wrapper (recomp_manual.c, the game thread): the name it returned for machine entry's player j, or
 * our censored copy of it. */
uint32_t name_filter_player_name(uint32_t entry, uint32_t j, uint32_t name);

#ifdef __cplusplus
}
#endif

#endif
