/* Native Linux build (N3.10): <shellapi.h> for the photo panel's Open Folder
 * (overlay.cpp folder_job): ShellExecuteW "open" hands the folder or link to
 * the desktop (xdg-open; src/compat/winui_posix.cpp). Above 32 = started. */
#ifndef CONKER_POSIX_SHELLAPI_H
#define CONKER_POSIX_SHELLAPI_H
#include "windows.h"
#if defined(__cplusplus)
HINSTANCE ShellExecuteW(HWND hwnd, LPCWSTR verb, LPCWSTR file, LPCWSTR params,
                        LPCWSTR dir, int show);
#endif
#endif
