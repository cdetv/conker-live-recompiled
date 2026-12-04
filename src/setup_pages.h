/*
 * The first-time setup's preset pages (to-do 320; docs/menus-1.0.0.md sections
 * 1, 4 and 7), behind first_setup.c's "Yeah, alright": Gameplay Experience
 * (Updated / Original / Custom), Custom's list, "Would you like to customize
 * your gameplay look?", Gameplay Look's list and the last page. Overlay
 * thread, inside the setup's page builder. Behind settings_preview
 * (on since 0.9.0), as the setup.
 */
#ifndef SETUP_PAGES_H
#define SETUP_PAGES_H

#ifdef __cplusplus
extern "C" {
#endif

/* The setup opened: nothing chosen yet (the look's values before it are taken
 * again at its first Yes). */
void setup_pages_reset(void);
/* "Yeah, alright" was chosen: the pages start at Gameplay Experience (the cursor
 * on the answer chosen before, if the player came back to the question). */
void setup_pages_start(void);

/* One frame of the pages. */
enum {
    SETUP_PAGES_UP = 0,         /* still up */
    SETUP_PAGES_BACK,           /* B on Gameplay Experience: back to the first question */
    SETUP_PAGES_DONE            /* the last page's answer: first_setup.c ends the setup */
};
int  setup_pages_frame(unsigned w, unsigned h);

/* What was chosen, for the log ("Updated, look untouched"). */
const char *setup_pages_summary(void);

/* Every setup page's place (the user, 2026-12-02: "move the black part/text more to
 * the left side of the screen, so you can actually see berri dancing on the right in
 * all screen dimensions"): draws the game's backdrop on the left, fading out before
 * Berri, and sets the kit's column (gp_page_column) between the picture's left edge
 * and her, from the picture's shape (w x h) and her spot there. `list` = a list
 * page (a wider column, its letters a little smaller where the picture is narrow).
 * Inside the setup page's builder, before anything of the page is drawn. */
void setup_column(unsigned w, unsigned h, int list, float alpha);
/* The column's right edge in page units of the whole picture (0 = the middle), as
 * the last setup_column set it; 1e9 before the first (to-do 351: the mouse camera
 * takes presses right of it). Overlay thread. */
float setup_column_right(void);

#ifdef __cplusplus
}
#endif

#endif /* SETUP_PAGES_H */
