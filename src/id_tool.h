/* The ID Tool (to-do 173, --debug only; src/id_tool.c): what is in the middle of the picture. The toolkit tries every
 * draw of one frame at that pixel (NV_HOST_FX_PROBE); this names the answer. */
#ifndef CONKER_ID_TOOL_H
#define CONKER_ID_TOOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What a draw belongs to (NV_HOST_FX_WHO's first number) and what its second one is. */
enum {
    ID_WHO_NONE,
    ID_WHO_CHAR,        /* the character's number, as `chars` and `tp` count */
    ID_WHO_ATTACH,      /* the attachment's model | its owner's number << 16 (0xFFFF: not known) */
    ID_WHO_OBJECT,      /* the placed object's number in the level's list */
    ID_WHO_LEVEL,       /* the level's pass: 0 solid, 1 see-through, 2 water and glass */
    ID_WHO_EFFECT       /* the effects' draw layer */
};

#define ID_LINES 5
#define ID_LINE  160

/* Game thread, from the draw hooks in recomp_manual.c. */
void id_tool_draw_begin(void);          /* a frame's draw starts */
int  id_tool_poll(void);                /* 1 = send the "fetch it" mark */
int  id_tool_begin(uint32_t prm[3]);    /* after it: 1 = send the start mark */
void id_tool_view(void);                /* a view's world starts: where the first one is */
int  id_tool_end(void);                 /* ... is done: 1 = send the end mark */
int  id_tool_marking(void);             /* between the two: the who marks are wanted */

/* Any thread. */
void id_tool_ask(void);                 /* one answer, for the console */
void id_tool_set(int on);               /* the box on the screen */
int  id_tool_get(void);
int  id_tool_text(char out[ID_LINES][ID_LINE], float at[2]);    /* lines; at: the place, 0..1 of the frame */

/* Overlay thread, once a frame: the console's answer and the clipboard. */
void id_tool_console_frame(void);
void id_tool_draw(float w, float h);    /* src/id_tool_draw.cpp */

#ifdef __cplusplus
}
#endif

#endif
