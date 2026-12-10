/* Detailed multiplayer characters (to-do 314, docs/research/mp/314-plan.md): a match draws
 * each class with its class-select model. F2 Graphics "Detailed multiplayer characters"
 * (settings.ini mp_detail, RECOMP_MP_DETAIL; on by default); console `mpdetail` (--debug). */
#ifndef MP_DETAIL_H
#define MP_DETAIL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MP_DETAIL_UNSET (-3)        /* the console hasn't overridden the option */
#define MP_DETAIL_NONE  (-2)
#define MP_DETAIL_ALL   (-1)

/* After the match's class packages are queued (wrapper on 0x002B6690): the select models' too. */
void mp_detail_queue(void);
/* Each frame's start (game thread): build / drop the select models of the characters asked for. */
void mp_detail_frame(void);
/* The character draw 0x0007FB00: how many runs of its body (2 for a Thermophile: the match model's
 * head after ours), then each run (index, run): 1 = ours (or run 1's head) until _end; _extra = a
 * later run (its attachments are drawn by the first). run -1: the kind 8 pass (one run). */
int mp_detail_draw_runs(uint32_t index);
int mp_detail_draw_begin(uint32_t index, int run);
int mp_detail_draw_extra(void);
void mp_detail_draw_end(void);
/* The kind 8 pass of 0x0007F4D0: begins at its 0x0007F850 call (eax = the character), ends
 * when 0x0007F4D0 returns. */
void mp_detail_kind8_begin(uint32_t c);
void mp_detail_kind8_end(void);
/* The game removed a character (0x002F50C0). */
void mp_detail_char_removed(uint32_t c);

/* F2's checkbox (overlay thread). */
void mp_detail_set_option(int on);
/* The console (--debug): who (MP_DETAIL_UNSET = the option, NONE, ALL or an index), loading
 * (-1 = the option, 0 / 1), the research switches, the status line. */
void mp_detail_want(int who);
void mp_detail_set_load(int on);
int mp_detail_research(const char *what, const char *value, char *reply, int size);
void mp_detail_status(char *buf, int size);

#ifdef __cplusplus
}
#endif

#endif
