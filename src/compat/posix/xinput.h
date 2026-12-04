/* Native Linux build: <xinput.h>. XINPUT_STATE, XINPUT_GAMEPAD and
 * XInputGetState come from the toolkit's Win32 layer (win32_compat.h); the
 * pads themselves are SDL3's there (toolkit src/input). */
#ifndef CONKER_POSIX_XINPUT_H
#define CONKER_POSIX_XINPUT_H
#include "windows.h"
#ifndef XUSER_MAX_COUNT
#define XUSER_MAX_COUNT 4
#endif
#ifndef XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE
#define XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE  7849
#define XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE 8689
#define XINPUT_GAMEPAD_TRIGGER_THRESHOLD    30
#endif
#endif
