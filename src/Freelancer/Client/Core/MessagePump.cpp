// The window message loop. The IME and the key map see a message before Windows does.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "FrameTimer.h"
#include "Common/Mouse.h"
#include "Interface/KeyMap.h"

#include "IMEUI/IMEUI.h"

#include <windows.h>

// False for WM_QUIT, with its exit code in exitCode. Windows sends WM_QUIT only once, and a modal
// loop can receive it, so every later call returns false too.
// Retail: 0x005b0b60
bool PumpMessages(int* exitCode)
{
    static bool s_QuitRetrieved = false;
    static int s_QuitCode = 0;

    MouseDispatchEvents();
    MSG msg;
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE))
    {
        if (!GetMessageA(&msg, nullptr, 0, 0))
        {
            s_QuitCode = (int)msg.wParam;
            s_QuitRetrieved = true;
            break;
        }

        const IMEFocus* const ime = IMEFocus::GetSingleton();
        if ((ime == nullptr || !ime->IgnoreHotKey(&msg)) &&
            !KeyMapRouteInputMessage(msg.message, (unsigned)msg.wParam,
                                     (unsigned)msg.lParam))
        {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    if (s_QuitRetrieved)
        *exitCode = s_QuitCode;
    return !s_QuitRetrieved;
}
