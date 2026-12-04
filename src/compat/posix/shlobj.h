/* Native Linux build (N3.10): <shlobj.h> for the photo folder (overlay.cpp):
 * SHCreateDirectoryExW makes a wide path's folders (src/compat/winui_posix.cpp);
 * SHCreateDirectoryExA is the toolkit's. 0 = made or already there. */
#ifndef CONKER_POSIX_SHLOBJ_H
#define CONKER_POSIX_SHLOBJ_H
#include "windows.h"
#if defined(__cplusplus)
int SHCreateDirectoryExW(HWND hwnd, LPCWSTR path, const void *sa);
#endif
#endif
