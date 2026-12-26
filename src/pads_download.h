/* The context pads' download from inside the game (pads_download.c): the
 * first-time setup's page (setup_pages.c). */
#ifndef PADS_DOWNLOAD_H
#define PADS_DOWNLOAD_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PADS_DL_IDLE = 0,
    PADS_DL_FINDING,            /* asking which release has them */
    PADS_DL_FOUND,              /* they can be downloaded (pads_download_size) */
    PADS_DL_NONE,               /* no answer, or no release has them: nothing to offer */
    PADS_DL_GETTING,
    PADS_DL_DONE,               /* installed: they show from the next pad drawn */
    PADS_DL_FAILED,             /* pads_download_error says why; FOUND again after pads_download_again */
};

/* 1 when <textures>/pads.berri is there. */
int pads_download_installed(void);

/* Starts asking where the downloads are (once; a worker thread). */
void pads_download_find(void);

int pads_download_state(void);

/* A download's size in bytes (small: the 256-colour one), 0 when not known. */
long long pads_download_size(int small);

/* Downloads and installs one (from FOUND). */
void pads_download_start(int small);

/* The running download: bytes so far and in all. */
void pads_download_progress(long long *done, long long *total);

/* Ends the running download (it fails with "cancelled"). */
void pads_download_cancel(void);

const char *pads_download_error(void);

/* FAILED -> FOUND, for another try. */
void pads_download_again(void);

#ifdef __cplusplus
}
#endif
#endif
