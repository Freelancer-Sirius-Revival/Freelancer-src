// The text caret of an input box: visibility and blinking.
//
// Retail: imeui.dll, class CCaret.

#include "IMEUI/IMEUI.h"
#include "IMEUICore.h"
#include <cstring>

Caret::Caret(HWND hWnd)
{
    Visible = false;
    Blink = false;
    BlinkTimestamp = 0;
    CaretState = false;
}

Caret::~Caret()
{
}

Caret& Caret::operator=(const Caret& other) = default;

void Caret::Show(bool value)
{
    Visible = value;
}

bool Caret::SetPos(int x, int y)
{
    IMEUI_SetCaretPosition(x, y);
    return true;
}

bool Caret::UpdateCaret()
{
    if (!IMEUI_IsCompositionEmpty() || !Visible) return false;
    if (!Blink)
        return CaretState;

    DWORD currentTime = GetTickCount();
    if (currentTime < BlinkTimestamp) BlinkTimestamp = 0;
    if (GetCaretBlinkTime() < currentTime - BlinkTimestamp)
    {
        BlinkTimestamp = currentTime;
        CaretState = !CaretState;
    }
    return CaretState;
}

void Caret::SetBlink(bool value)
{
    CaretState = true;
    Blink = value;
}
