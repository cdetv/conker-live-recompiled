/**
 * Quick Options (to-do 376): between the game side (quick_options.c: the rows in the pause's own list) and the
 * overlay side (quick_options_page.cpp: the settings the rows show and change; settings_set / options_set run on
 * the overlay thread only).
 */
#ifndef CONKER_QUICK_OPTIONS_PAGE_H
#define CONKER_QUICK_OPTIONS_PAGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* The rows, in the user's order and words (Aim Assist after Aim Sensitivity: to-do 378, the user 2026-12-06). */
enum { QO_INVERT, QO_AIM, QO_ASSIST, QO_KILLS, QO_TAGS, QO_VIB,
       QO_VSKIP, QO_VKICK,              /* to-do 430: only in a game whose host allows it */
       QO_ALL, QO_ROWS };

/* The settings' rows as the overlay last read them. */
typedef struct {
    unsigned done;                      /* the last change applied (the game side's numbering) */
    int mouse;                          /* Aim Sensitivity is the mouse's (else the controller slot's) */
    int aim_idx, aim_count;             /* Aim Sensitivity: its step (5 %) and the steps there are */
    char aim_words[24];                 /* its value, "110 %" */
    int kills, tags;                    /* Kill List Size, Name Tag Size: 0 Off, 1 50 % ... 5 150 % */
} QoSnap;

/* Game thread. */
void qo_post(int row, int dir, unsigned seq);   /* a step of QO_AIM / QO_KILLS / QO_TAGS (-1 left, 1 right) */
int qo_snapshot(QoSnap *out);                   /* 1 = there is one */

/* Overlay thread, every frame (overlay.cpp): applies the posted steps, reads the values again. */
void qo_overlay_tick(void);

/* quick_options.c, for the overlay side. */
unsigned qo_beat_age(void);             /* ms since the game last drew the rows */
int qo_player(void);                    /* the local player who paused (0, 1) */

#ifdef __cplusplus
}
#endif

#endif
