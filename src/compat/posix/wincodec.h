/* Native Linux build (N3.10): <wincodec.h>. WIC's PNG writer and reader are
 * Windows-only in overlay.cpp; Linux uses src/png_write.c and SDL_LoadPNG
 * (conker_png_write_bgr / conker_png_read_rgba, winui_posix.h). */
#ifndef CONKER_POSIX_WINCODEC_H
#define CONKER_POSIX_WINCODEC_H
#include "windows.h"
#endif
