/* Voice chat in online play (to-do 429; voice_chat.c; docs/research/mp/voice-chat.md). */
#ifndef VOICE_CHAT_H
#define VOICE_CHAT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 = voice chat runs in this start of the game (the engine must be told before the boot's voice set-up). */
int voice_on(void);

/* ---- the wrappers in recomp_manual.c (each returns at once when voice chat is off) ---- */
int  voice_mode_pick(uint32_t ret);             /* 0x00420110: 1 = answer "yes" to the voice mode pickers */
void voice_peek(uint32_t type);                 /* XPeekDevices 0x0055A4D6, before it */
int  voice_create(const uint32_t a[7]);         /* XVoiceCreateMediaObjectEx 0x0055A11D: 1 = ours (g_eax set) */
int  voice_process(uint32_t self, uint32_t in, uint32_t out);   /* the media objects' Process: the same */
int  voice_release(uint32_t self);              /* ... their Release */
void voice_pump(void);                          /* XHV's 20 ms timer DPC 0x00434533, before it */
void voice_encoded(void);                       /* the game queued one encoded packet (0x0028B890) */
int  voice_send_begin(uint32_t player);         /* 0x0028B8F0 "the queued packets out", before it: how many to keep */
void voice_send_end(uint32_t player, int keep);
uint32_t voice_channel_begin(uint32_t player);  /* 0x0028A2F0 "does this player talk on that channel": White is ours */
void voice_channel_end(uint32_t token);
void voice_received(uint32_t msg);              /* a VoiceD message 0x0028B620, after it */
void voice_decoded(uint32_t talker);            /* XHV decoded 20 ms of a remote talker (0x00436E54), after it */

/* The game thread, every frame: the keys and the pad, the devices, the talkers' distances. */
void voice_frame(void);

/* The HUD mark (any thread): 0 = the microphone is closed, else 'T' team, 'W' world, 'P' the players near you; *heard
 * 1 while your voice is going out. */
int  voice_mark(int *heard);

/* The other players in this lobby or match (bots can't talk; any thread): talking = heard here at this moment. */
#define VOICE_NAME 36           /* 16 letters, as UTF-8 */
typedef struct { char name[VOICE_NAME]; int id, talking, muted; } VoicePerson;
int  voice_people(VoicePerson *out, int max);
int  voice_mute(int id, int on);        /* only here, by the name, until the game is closed; 0 = no such player */
int  voice_name_muted(const char *raw); /* the name as the game has it (Latin-1); any thread (to-do 428: his text too) */

/* The pause's or the results' board (mp_board_draw 0x0022AD60, after it) covers the HUD's place: the letter and the
 * names go under it. */
void voice_board_drawn(void);
int  voice_board_up(void);

/* The microphones plugged in (F2's list, the overlay's thread): their names, kept until the next call. */
int  voice_devices(const char **names, int max);

#ifdef __cplusplus
}
#endif

#endif
