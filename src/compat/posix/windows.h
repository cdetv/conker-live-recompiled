/* Native Linux build: what the game's sources get for <windows.h>. Only on the
 * POSIX include path (root CMakeLists.txt); Windows uses the real one.
 * The toolkit's Win32-on-POSIX layer, the MSVC runtime names, and the window
 * message / key constants the game's input code reads (the SDL3 window
 * produces these messages). */
#ifndef CONKER_POSIX_WINDOWS_H
#define CONKER_POSIX_WINDOWS_H
/* The F2 / F3 menu's files with the GPU renderer (CONKER_UI_DXVK, root
 * CMakeLists.txt; N3.10): DXVK-native's <windows.h> first, as the toolkit's
 * renderer takes it (host_d3d11.h), so its d3d11.h / dxgi headers find their
 * base types (interface, WINBOOL, THIS_ ...); the toolkit's layer then leaves
 * DXVK the types both define (XBOX_WINNT_DXVK, xbox_winnt.h). */
#if defined(CONKER_UI_DXVK) && !defined(XBOX_WINNT_DXVK)
#define XBOX_WINNT_DXVK 1
#endif
#if defined(CONKER_UI_DXVK)
#include_next <windows.h>
#endif
#include "win32_compat.h"
#include "compat_msvc.h"
#include "winuser_posix.h"
#if defined(CONKER_UI_DXVK)
#include "winui_posix.h"
#endif
#endif
