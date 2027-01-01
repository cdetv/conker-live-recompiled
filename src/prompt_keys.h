/* The keyboard's keys for the game's button pictures (to-do 292, its second
 * layer; prompt_keys.c). */
#ifndef PROMPT_KEYS_H
#define PROMPT_KEYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One button picture of the game's and the key picture that takes its place:
 * file = the picture's name in a set's folder ("C6BBCBD6733AA0EE_A_BUTT.png"),
 * key = a picture of <sets>/Keyboard/keys without ".png" (a key's
 * settings.ini name: "e", "space", "mouse1"; "wasd", "arrows", "mousemove"). */
typedef struct {
    const char *file;
    const char *key;
} PromptKey;
#define PROMPT_KEYS_MAX 40

/* The keys of the screen that is up now, for player 1 on the keyboard: how
 * many (0: this screen shows no key; the buttons stay). Reads the game's
 * memory; any thread. The strings stay good until the next call. */
int prompt_keys_now(PromptKey *out, int max);

/* The buttons a line of text can show (a speech bubble, a loading tip). */
enum { PROMPT_A, PROMPT_B, PROMPT_X, PROMPT_Y, PROMPT_L, PROMPT_R, PROMPT_STICK, PROMPT_BUTTONS };

/* The game looked up a cutscene line's text (the lookup 0x003F9CB0 called
 * from 0x00055810; key = its wide key, "cutscene_<level>_<scene>_<line>"). */
void prompt_keys_cutscene(uint32_t key);

/* The game put the button pictures into a text (0x001F3110, after it; ret =
 * its caller's return address, text = the wide text): a line of ours gets
 * one picture per key it names (the same button can stand for two keys in
 * one line), and is the line that is up from now on. */
void prompt_keys_text(uint32_t ret, uint32_t text);

/* A dialogue line's words round its pictures, while key pictures show (to-do 292: "pull the ... trigger" is a key's
 * "press ..."): the text looked up by this wide key -> the text to show in its place, 0 = the game's. */
uint32_t prompt_keys_reword(uint32_t wkey, uint32_t text);

/* A reminder bubble that ends in a Yes / No question is up, and E / Q answer
 * it (the game's thread). */
int prompt_keys_question_up(void);

/* Are the key pictures what shows now (the Keyboard set is there and the
 * keyboard was used last)? Our own hints then write the game's picture codes
 * (follow_cam.c). showing: prompt_set.c says so. */
int prompt_keys_pictures(void);
void prompt_keys_showing(int on);

/* The first key of an F3 row now ("story_jump" of CONTROLS_STORY ...) as a
 * key picture's name, NULL when it has none. A few static buffers in turn. */
const char *prompt_keys_row(int set, const char *row);

#ifdef __cplusplus
}
#endif

#endif
