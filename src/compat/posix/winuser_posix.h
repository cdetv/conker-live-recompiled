/* Native Linux build: Win32 window-message, key and misc constants the game's
 * input / menu code reads. The SDL3 window turns its events into these
 * messages and VK codes (r5-linux-n3-plan.md 2.4), so the consumers stay as
 * they are. Standard Win32 values, each guarded on its own: the toolkit's
 * Win32 layer defines some of them too. */
#ifndef CONKER_WINUSER_POSIX_H
#define CONKER_WINUSER_POSIX_H
#include <stdint.h>

/* ---- virtual keys ---- */
#ifndef VK_LBUTTON
#define VK_LBUTTON                   0x01
#endif
#ifndef VK_RBUTTON
#define VK_RBUTTON                   0x02
#endif
#ifndef VK_CANCEL
#define VK_CANCEL                    0x03
#endif
#ifndef VK_MBUTTON
#define VK_MBUTTON                   0x04
#endif
#ifndef VK_XBUTTON1
#define VK_XBUTTON1                  0x05
#endif
#ifndef VK_XBUTTON2
#define VK_XBUTTON2                  0x06
#endif
#ifndef VK_BACK
#define VK_BACK                      0x08
#endif
#ifndef VK_TAB
#define VK_TAB                       0x09
#endif
#ifndef VK_RETURN
#define VK_RETURN                    0x0D
#endif
#ifndef VK_SHIFT
#define VK_SHIFT                     0x10
#endif
#ifndef VK_CONTROL
#define VK_CONTROL                   0x11
#endif
#ifndef VK_MENU
#define VK_MENU                      0x12
#endif
#ifndef VK_PAUSE
#define VK_PAUSE                     0x13
#endif
#ifndef VK_CAPITAL
#define VK_CAPITAL                   0x14
#endif
#ifndef VK_ESCAPE
#define VK_ESCAPE                    0x1B
#endif
#ifndef VK_SPACE
#define VK_SPACE                     0x20
#endif
#ifndef VK_PRIOR
#define VK_PRIOR                     0x21
#endif
#ifndef VK_NEXT
#define VK_NEXT                      0x22
#endif
#ifndef VK_END
#define VK_END                       0x23
#endif
#ifndef VK_HOME
#define VK_HOME                      0x24
#endif
#ifndef VK_LEFT
#define VK_LEFT                      0x25
#endif
#ifndef VK_UP
#define VK_UP                        0x26
#endif
#ifndef VK_RIGHT
#define VK_RIGHT                     0x27
#endif
#ifndef VK_DOWN
#define VK_DOWN                      0x28
#endif
#ifndef VK_SNAPSHOT
#define VK_SNAPSHOT                  0x2C
#endif
#ifndef VK_INSERT
#define VK_INSERT                    0x2D
#endif
#ifndef VK_DELETE
#define VK_DELETE                    0x2E
#endif
#ifndef VK_LWIN
#define VK_LWIN                      0x5B
#endif
#ifndef VK_RWIN
#define VK_RWIN                      0x5C
#endif
#ifndef VK_APPS
#define VK_APPS                      0x5D
#endif
#ifndef VK_NUMPAD0
#define VK_NUMPAD0                   0x60
#endif
#ifndef VK_NUMPAD1
#define VK_NUMPAD1                   0x61
#endif
#ifndef VK_NUMPAD2
#define VK_NUMPAD2                   0x62
#endif
#ifndef VK_NUMPAD3
#define VK_NUMPAD3                   0x63
#endif
#ifndef VK_NUMPAD4
#define VK_NUMPAD4                   0x64
#endif
#ifndef VK_NUMPAD5
#define VK_NUMPAD5                   0x65
#endif
#ifndef VK_NUMPAD6
#define VK_NUMPAD6                   0x66
#endif
#ifndef VK_NUMPAD7
#define VK_NUMPAD7                   0x67
#endif
#ifndef VK_NUMPAD8
#define VK_NUMPAD8                   0x68
#endif
#ifndef VK_NUMPAD9
#define VK_NUMPAD9                   0x69
#endif
#ifndef VK_MULTIPLY
#define VK_MULTIPLY                  0x6A
#endif
#ifndef VK_ADD
#define VK_ADD                       0x6B
#endif
#ifndef VK_SEPARATOR
#define VK_SEPARATOR                 0x6C
#endif
#ifndef VK_SUBTRACT
#define VK_SUBTRACT                  0x6D
#endif
#ifndef VK_DECIMAL
#define VK_DECIMAL                   0x6E
#endif
#ifndef VK_DIVIDE
#define VK_DIVIDE                    0x6F
#endif
#ifndef VK_F1
#define VK_F1                        0x70
#endif
#ifndef VK_F2
#define VK_F2                        0x71
#endif
#ifndef VK_F3
#define VK_F3                        0x72
#endif
#ifndef VK_F4
#define VK_F4                        0x73
#endif
#ifndef VK_F5
#define VK_F5                        0x74
#endif
#ifndef VK_F6
#define VK_F6                        0x75
#endif
#ifndef VK_F7
#define VK_F7                        0x76
#endif
#ifndef VK_F8
#define VK_F8                        0x77
#endif
#ifndef VK_F9
#define VK_F9                        0x78
#endif
#ifndef VK_F10
#define VK_F10                       0x79
#endif
#ifndef VK_F11
#define VK_F11                       0x7A
#endif
#ifndef VK_F12
#define VK_F12                       0x7B
#endif
#ifndef VK_NUMLOCK
#define VK_NUMLOCK                   0x90
#endif
#ifndef VK_SCROLL
#define VK_SCROLL                    0x91
#endif
#ifndef VK_LSHIFT
#define VK_LSHIFT                    0xA0
#endif
#ifndef VK_RSHIFT
#define VK_RSHIFT                    0xA1
#endif
#ifndef VK_LCONTROL
#define VK_LCONTROL                  0xA2
#endif
#ifndef VK_RCONTROL
#define VK_RCONTROL                  0xA3
#endif
#ifndef VK_LMENU
#define VK_LMENU                     0xA4
#endif
#ifndef VK_RMENU
#define VK_RMENU                     0xA5
#endif
#ifndef VK_OEM_1
#define VK_OEM_1                     0xBA
#endif
#ifndef VK_OEM_PLUS
#define VK_OEM_PLUS                  0xBB
#endif
#ifndef VK_OEM_COMMA
#define VK_OEM_COMMA                 0xBC
#endif
#ifndef VK_OEM_MINUS
#define VK_OEM_MINUS                 0xBD
#endif
#ifndef VK_OEM_PERIOD
#define VK_OEM_PERIOD                0xBE
#endif
#ifndef VK_OEM_2
#define VK_OEM_2                     0xBF
#endif
#ifndef VK_OEM_3
#define VK_OEM_3                     0xC0
#endif
#ifndef VK_OEM_4
#define VK_OEM_4                     0xDB
#endif
#ifndef VK_OEM_5
#define VK_OEM_5                     0xDC
#endif
#ifndef VK_OEM_6
#define VK_OEM_6                     0xDD
#endif
#ifndef VK_OEM_7
#define VK_OEM_7                     0xDE
#endif
#ifndef VK_OEM_102
#define VK_OEM_102                   0xE2
#endif
#ifndef VK_PACKET
#define VK_PACKET                    0xE7
#endif

/* ---- window messages ---- */
#ifndef WM_DESTROY
#define WM_DESTROY                   0x0002
#endif
#ifndef WM_MOVE
#define WM_MOVE                      0x0003
#endif
#ifndef WM_SIZE
#define WM_SIZE                      0x0005
#endif
#ifndef WM_ACTIVATE
#define WM_ACTIVATE                  0x0006
#endif
#ifndef WM_SETFOCUS
#define WM_SETFOCUS                  0x0007
#endif
#ifndef WM_KILLFOCUS
#define WM_KILLFOCUS                 0x0008
#endif
#ifndef WM_CLOSE
#define WM_CLOSE                     0x0010
#endif
#ifndef WM_QUIT
#define WM_QUIT                      0x0012
#endif
#ifndef WM_ACTIVATEAPP
#define WM_ACTIVATEAPP               0x001C
#endif
#ifndef WM_SETCURSOR
#define WM_SETCURSOR                 0x0020
#endif
#ifndef WM_SETFONT
#define WM_SETFONT                   0x0030
#endif
#ifndef WM_KEYDOWN
#define WM_KEYDOWN                   0x0100
#endif
#ifndef WM_KEYUP
#define WM_KEYUP                     0x0101
#endif
#ifndef WM_CHAR
#define WM_CHAR                      0x0102
#endif
#ifndef WM_DEADCHAR
#define WM_DEADCHAR                  0x0103
#endif
#ifndef WM_SYSKEYDOWN
#define WM_SYSKEYDOWN                0x0104
#endif
#ifndef WM_SYSKEYUP
#define WM_SYSKEYUP                  0x0105
#endif
#ifndef WM_SYSCHAR
#define WM_SYSCHAR                   0x0106
#endif
#ifndef WM_COMMAND
#define WM_COMMAND                   0x0111
#endif
#ifndef WM_TIMER
#define WM_TIMER                     0x0113
#endif
#ifndef WM_GESTURE
#define WM_GESTURE                   0x0119
#endif
#ifndef WM_CHANGEUISTATE
#define WM_CHANGEUISTATE             0x0127
#endif
#ifndef WM_CTLCOLORSTATIC
#define WM_CTLCOLORSTATIC            0x0138
#endif
#ifndef WM_MOUSEFIRST
#define WM_MOUSEFIRST                0x0200
#endif
#ifndef WM_MOUSEMOVE
#define WM_MOUSEMOVE                 0x0200
#endif
#ifndef WM_LBUTTONDOWN
#define WM_LBUTTONDOWN               0x0201
#endif
#ifndef WM_LBUTTONUP
#define WM_LBUTTONUP                 0x0202
#endif
#ifndef WM_LBUTTONDBLCLK
#define WM_LBUTTONDBLCLK             0x0203
#endif
#ifndef WM_RBUTTONDOWN
#define WM_RBUTTONDOWN               0x0204
#endif
#ifndef WM_RBUTTONUP
#define WM_RBUTTONUP                 0x0205
#endif
#ifndef WM_RBUTTONDBLCLK
#define WM_RBUTTONDBLCLK             0x0206
#endif
#ifndef WM_MBUTTONDOWN
#define WM_MBUTTONDOWN               0x0207
#endif
#ifndef WM_MBUTTONUP
#define WM_MBUTTONUP                 0x0208
#endif
#ifndef WM_MBUTTONDBLCLK
#define WM_MBUTTONDBLCLK             0x0209
#endif
#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL                0x020A
#endif
#ifndef WM_XBUTTONDOWN
#define WM_XBUTTONDOWN               0x020B
#endif
#ifndef WM_XBUTTONUP
#define WM_XBUTTONUP                 0x020C
#endif
#ifndef WM_XBUTTONDBLCLK
#define WM_XBUTTONDBLCLK             0x020D
#endif
#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL               0x020E
#endif
#ifndef WM_MOUSELAST
#define WM_MOUSELAST                 0x020E
#endif
#ifndef WM_EXITSIZEMOVE
#define WM_EXITSIZEMOVE              0x0232
#endif
#ifndef WM_TOUCH
#define WM_TOUCH                     0x0240
#endif
#ifndef WM_POINTERUPDATE
#define WM_POINTERUPDATE             0x0245
#endif
#ifndef WM_POINTERDOWN
#define WM_POINTERDOWN               0x0246
#endif
#ifndef WM_POINTERUP
#define WM_POINTERUP                 0x0247
#endif
#ifndef WM_USER
#define WM_USER                      0x0400
#endif
#ifndef WM_APP
#define WM_APP                       0x8000
#endif

/* ---- mouse, message boxes, show states, std handles, files ---- */
#ifndef MK_LBUTTON
#define MK_LBUTTON                   0x0001
#endif
#ifndef MK_RBUTTON
#define MK_RBUTTON                   0x0002
#endif
#ifndef MK_SHIFT
#define MK_SHIFT                     0x0004
#endif
#ifndef MK_CONTROL
#define MK_CONTROL                   0x0008
#endif
#ifndef MK_MBUTTON
#define MK_MBUTTON                   0x0010
#endif
#ifndef MK_XBUTTON1
#define MK_XBUTTON1                  0x0020
#endif
#ifndef MK_XBUTTON2
#define MK_XBUTTON2                  0x0040
#endif
#ifndef XBUTTON1
#define XBUTTON1                     0x0001
#endif
#ifndef XBUTTON2
#define XBUTTON2                     0x0002
#endif
#ifndef WHEEL_DELTA
#define WHEEL_DELTA                  120
#endif
#ifndef MB_YESNO
#define MB_YESNO                     0x00000004L
#endif
#ifndef MB_ICONERROR
#define MB_ICONERROR                 0x00000010L
#endif
#ifndef MB_ICONINFORMATION
#define MB_ICONINFORMATION           0x00000040L
#endif
#ifndef MB_SETFOREGROUND
#define MB_SETFOREGROUND             0x00010000L
#endif
#ifndef MB_TOPMOST
#define MB_TOPMOST                   0x00040000L
#endif
#ifndef IDOK
#define IDOK                         1
#endif
#ifndef IDCANCEL
#define IDCANCEL                     2
#endif
#ifndef IDYES
#define IDYES                        6
#endif
#ifndef IDNO
#define IDNO                         7
#endif
#ifndef SW_HIDE
#define SW_HIDE                      0
#endif
#ifndef SW_SHOWNORMAL
#define SW_SHOWNORMAL                1
#endif
#ifndef SW_SHOW
#define SW_SHOW                      5
#endif
#ifndef SW_SHOWNA
#define SW_SHOWNA                    8
#endif
#ifndef STD_INPUT_HANDLE
#define STD_INPUT_HANDLE             ((DWORD)-10)
#endif
#ifndef STD_OUTPUT_HANDLE
#define STD_OUTPUT_HANDLE            ((DWORD)-11)
#endif
#ifndef STD_ERROR_HANDLE
#define STD_ERROR_HANDLE             ((DWORD)-12)
#endif
#ifndef FILE_BEGIN
#define FILE_BEGIN                   0
#endif
#ifndef FILE_CURRENT
#define FILE_CURRENT                 1
#endif
#ifndef FILE_END
#define FILE_END                     2
#endif
#ifndef FILE_ATTRIBUTE_TEMPORARY
#define FILE_ATTRIBUTE_TEMPORARY     0x00000100
#endif
#ifndef FILE_ATTRIBUTE_REPARSE_POINT
#define FILE_ATTRIBUTE_REPARSE_POINT 0x00000400
#endif
#ifndef MOVEFILE_REPLACE_EXISTING
#define MOVEFILE_REPLACE_EXISTING    0x00000001
#endif
#ifndef MOVEFILE_WRITE_THROUGH
#define MOVEFILE_WRITE_THROUGH       0x00000008
#endif
#ifndef ERROR_PIPE_CONNECTED
#define ERROR_PIPE_CONNECTED         535L
#endif
#ifndef KF_EXTENDED
#define KF_EXTENDED                  0x0100
#endif
#ifndef KF_DLGMODE
#define KF_DLGMODE                   0x0800
#endif
#ifndef KF_MENUMODE
#define KF_MENUMODE                  0x1000
#endif
#ifndef KF_ALTDOWN
#define KF_ALTDOWN                   0x2000
#endif
#ifndef KF_REPEAT
#define KF_REPEAT                    0x4000
#endif
#ifndef KF_UP
#define KF_UP                        0x8000
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

/* ---- message parameters ---- */
#ifndef LOWORD
#define LOWORD(l)                    ((WORD)(((uintptr_t)(l)) & 0xFFFF))
#endif
#ifndef HIWORD
#define HIWORD(l)                    ((WORD)((((uintptr_t)(l)) >> 16) & 0xFFFF))
#endif
#ifndef MAKELONG
#define MAKELONG(a, b)               ((LONG)(((WORD)(((uintptr_t)(a)) & 0xFFFF)) | ((DWORD)((WORD)(((uintptr_t)(b)) & 0xFFFF))) << 16))
#endif
#ifndef MAKELPARAM
#define MAKELPARAM(l, h)             ((LPARAM)(DWORD)MAKELONG(l, h))
#endif
#ifndef MAKEWPARAM
#define MAKEWPARAM(l, h)             ((WPARAM)(DWORD)MAKELONG(l, h))
#endif
#ifndef GET_X_LPARAM
#define GET_X_LPARAM(lp)             ((int)(short)LOWORD(lp))
#endif
#ifndef GET_Y_LPARAM
#define GET_Y_LPARAM(lp)             ((int)(short)HIWORD(lp))
#endif
#ifndef GET_WHEEL_DELTA_WPARAM
#define GET_WHEEL_DELTA_WPARAM(wp)   ((short)HIWORD(wp))
#endif
#ifndef GET_KEYSTATE_WPARAM
#define GET_KEYSTATE_WPARAM(wp)      (LOWORD(wp))
#endif
#ifndef GET_XBUTTON_WPARAM
#define GET_XBUTTON_WPARAM(wp)       (HIWORD(wp))
#endif
#ifndef GET_POINTERID_WPARAM
#define GET_POINTERID_WPARAM(wp)     (LOWORD(wp))
#endif

#endif
