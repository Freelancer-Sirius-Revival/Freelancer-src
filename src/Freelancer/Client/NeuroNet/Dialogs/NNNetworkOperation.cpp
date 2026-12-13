// The waiting-for-server notice: building it and its Draw, key and property handling. See
// NNNetworkOperation.h.
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#include "NNNetworkOperation.h"

#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Resources/StringIDs.h"

CWinfactory<CNNNetworkOperation> g_NNNetworkOperationFactory("NN_NetworkOperation");

// Constants local to this file.
namespace
{
    char const EXIT_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";
} // namespace

CNNNetworkOperation::CNNNetworkOperation()
    : m_ResultFn(nullptr)
    , m_ResultArg(nullptr)
{
    PushClientTimingPause();
    ++g_ModalCaptureCount;
}

// Retail: 0x004721a0
CNNNetworkOperation::~CNNNetworkOperation()
{
    --g_ModalCaptureCount;
    Win3DSetKeyFocus(nullptr);
    HUDPopInputFocus(this);
    PopClientTimingPause();
}

// Reuse the quit dialog's frame for the wait message and take key and HUD input focus.
// Retail: 0x00472230
bool CNNNetworkOperation::Create(CWin3D* newParent, void* data)
{
    MouseSetCursor("Arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector framePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "ExitFrame", EXIT_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    Vector textPosition = {0.0f, 0.059f, -1.0f};
    m_WaitText = CreateTextControl("ExitText", "Normal", &textPosition, nullptr, 0.36f, 0.03f,
                                   1.25f, IDS_MP_PLEASE_WAIT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                   TEXT_ANCHOR_CENTER);

    // The text's FontString goes multi-line (re-laid out). No null test on the text.
    FontString* const font = m_WaitText->GetFontString();
    font->EnableMultiLine();

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    HUDPushInputFocus(this);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data);
}

void CNNNetworkOperation::Close()
{
    NNModalResumeGame(m_CursorDrawFlag);
    if (m_ResultFn != nullptr)
        m_ResultFn(m_ResultArg, 0);
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x00488960
void CNNNetworkOperation::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x00472450
bool CNNNetworkOperation::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // Escape with WIN3D_KEY_PRESSED clear cancels the wait.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
        return false;
    if (key != VK_ESCAPE)
        return false;
    Close();
    return true;
}

// Retail: 0x00472390
intptr_t CNNNetworkOperation::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // WIN_PROP_PLACE_AT_OFFSET recentres; every message returns 0 without reaching
    // WinControl's switch.
    (void)b;
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&Placement.translation);
    }
    return 0;
}

// Retail: 0x004723d0
bool CNNNetworkOperation::OnEvent(unsigned msgID)
{
    // USER_CANCEL closes the dialog; USER_ENTER is swallowed.
    if (msgID == USER_CANCEL)
    {
        Close();
        return true;
    }
    if (msgID == USER_ENTER)
        return true;
    return false;
}

// Retail: 0x00473ad0
void NNNetworkOperationOpen(unsigned ids)
{
    if (Win3DFindByClassName("NN_NetworkOperation") != nullptr)
        return;
    CWin3D* const created =
        WinFactoryCreate("NN_NetworkOperation", "NN_NetworkOperation", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNNetworkOperation* const dialog = static_cast<CNNNetworkOperation*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    if (dialog->GetWaitText() != nullptr)
        dialog->GetWaitText()->SetProperty(TEXT_PROP_SET_IDS, ids, 0);
    dialog->CaptureMouse();
}

// Retail: 0x00473b60
void NNNetworkOperationClose()
{
    CWin3D* const found = Win3DFindByClassName("NN_NetworkOperation");
    if (found == nullptr)
        return;
    static_cast<CNNNetworkOperation*>(found)->Close();
}

// Retail: 0x00473be0
bool NNNetworkOperationIsOpen()
{
    return Win3DFindByClassName("NN_NetworkOperation") != nullptr;
}
