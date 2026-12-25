// CClientIMEFocus, which draws the windows of the Windows input method (IME) with the renderer of
// the game.
//
// Retail: freelancer.exe, the client's IMEFocus.

#pragma once

#include "IMEUI/IMEUI.h"

#include <stddef.h>

class CFontStringChild;

#pragma pack(push, 4)
struct CClientIMEFocus : public IMEFocus
{
    explicit CClientIMEFocus(HWND hwnd);
    ~CClientIMEFocus() override;

    void DrawRect(int x1, int y1, int x2, int y2, DWORD color) override;
    void DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex const* layout,
                   unsigned count) override;

private:
    CFontStringChild* m_ConfirmText; // used by DrawTextW
};
#pragma pack(pop)

// Creates the object. Returns null when Windows has no input method.
IMEFocus* EnsureClientIMEFocus();

void ReleaseClientIMEFocus();

class IFont;

// The font "ConfirmPlayerText".
IFont* ClientConfirmPlayerFont();

// CRCs of "IMEbkground" and "IMEtext", the materials of the two layers.
unsigned long ClientIMEBackgroundKey();
unsigned long ClientIMETextKey();

// Sets the material of the font atlas. The previous one goes to outPrev.
void ClientIMESwapFontMaterialKey(unsigned* outPrev, unsigned newKey);

// Draws the input method over the windows.
void IMEFocusDrawPass();
