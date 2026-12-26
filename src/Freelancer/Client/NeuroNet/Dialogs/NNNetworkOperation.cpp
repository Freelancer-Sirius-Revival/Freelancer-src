// The notice that the game waits for the server.
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#include "NNNetworkOperation.h"

#include "Common/Fonts/FontString.h"
#include "Common/Mouse.h"
#include "Interface/Controls/NNTextControl.h"
#include "Resources/StringIDs.h"

namespace
{
    CWinfactory<CNNNetworkOperation> s_NNNetworkOperationFactory("NN_NetworkOperation");

    const char EXIT_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";
} // namespace

// Retail: 0x004721a0
CNNNetworkOperation::~CNNNetworkOperation()
{
    Win3DSetKeyFocus(nullptr);
    HUDPopInputFocus(this);
}

// Retail: 0x00472230
bool CNNNetworkOperation::Create(CWin3D* newParent, void* data)
{
    MouseSetCursor("Arrow", false);

    CreateFrame("ExitFrame", EXIT_FRAME_MESH, {0.0f, 0.0f, -1.0f});

    Vector textPosition = {0.0f, 0.059f, -1.0f};
    m_WaitText = CreateTextControl("ExitText", "Normal", &textPosition, nullptr, 0.36f, 0.03f,
                                   IDS_MP_PLEASE_WAIT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                   TEXT_ANCHOR_CENTER);

    FontString* const font = m_WaitText->GetFontString();
    font->EnableMultiLine();

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 6;
    PauseGame();
    Win3DSetKeyFocus(this);
    HUDPushInputFocus(this);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data);
}

// Retail: 0x00472450
bool CNNNetworkOperation::KeyEvent(unsigned key, const unsigned char* modifiers)
{
    // Escape closes the notice when the key is released.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
        return false;
    if (key != VK_ESCAPE)
        return false;
    ResumeAndDelete();
    return true;
}

// Retail: 0x004723d0
bool CNNNetworkOperation::OnEvent(unsigned msgID)
{
    if (msgID == USER_CANCEL)
    {
        ResumeAndDelete();
        return true;
    }
    if (msgID == USER_ENTER)
        return true;
    return false;
}

// Retail: 0x00473ad0
void NNNetworkOperationOpen(unsigned ids)
{
    CNNNetworkOperation* const dialog =
        OpenDialog<CNNNetworkOperation>("NN_NetworkOperation", nullptr, nullptr);
    if (dialog != nullptr)
        dialog->GetWaitText()->SetTextIDs(ids);
}

// Retail: 0x00473b60
void NNNetworkOperationClose()
{
    CWin3D* const found = Win3DFindByClassName("NN_NetworkOperation");
    if (found == nullptr)
        return;
    static_cast<CNNNetworkOperation*>(found)->ResumeAndDelete();
}

// Retail: 0x00473be0
bool NNNetworkOperationIsOpen()
{
    return Win3DFindByClassName("NN_NetworkOperation") != nullptr;
}
