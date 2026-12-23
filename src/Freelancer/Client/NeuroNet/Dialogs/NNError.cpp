// The error box and its message loops.
//
// Retail: freelancer.exe, class NN_Error.

#include "NNError.h"

#include "Core/RenderMgr.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "Resources/StringIDs.h"

#include <stdlib.h>
#include <windows.h>

CWinfactory<CNNError> g_NNErrorFactory("NN_Error");

namespace
{
    char const ERROR_FRAME_MESH[] = "Interface\\NeuroNet\\errorexplanation.cmp";

    constexpr DWORD MODAL_FRAME_SLEEP_MS = 10;
} // namespace

CNNError::CNNError()
{
    PushClientTimingPause();
    ++g_ModalCaptureCount;
}

// Retail: 0x00472520
CNNError::~CNNError()
{
    --g_ModalCaptureCount;
    Win3DSetKeyFocus(nullptr);
    HUDPopInputFocus(this);
    PopClientTimingPause();
}

// Retail: 0x004725b0
bool CNNError::Create(CWin3D* newParent, void* data)
{
    MouseSetCursor("Arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector framePosition = {0.0f, 0.0f, -1.7f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER, "Frame",
        ERROR_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    Vector textPosition = {0.0f, 0.0f, -1.0f};
    m_Text = CreateTextControl("Text", "SubHeader", &textPosition, nullptr, 0.53f, 0.1335f, 1.25f,
                               NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    FontString* const textFont = m_Text->GetFontString();
    textFont->EnableMultiLine();

    Vector buttonPosition = {-0.012f, -0.075f, -1.0f};
    Vector buttonExtents = {0.133f, 0.026f, 0.0f};
    m_OkayButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "ErrorOkayButton", "ui_select_item",
                                           &buttonPosition, &buttonExtents, NO_TOOL_TIP, NO_COMMAND,
                                           WIRE_EDGE_DEFAULT);

    Vector okayPosition = {-0.023f, -0.09f, -1.0f};
    CreateTextControl("ErrorOkayText", "ButtonText", &okayPosition, nullptr, 0.158f,
                      0.06f, 1.25f, IDS_OK, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                      TEXT_ANCHOR_CENTER);

    Vector titlePosition = {-0.231f, 0.117f, -1.0f};
    m_Title = CreateTextControl("ErrorDialogTitle", "PageHeader", &titlePosition, nullptr, 0.45f,
                                0.06f, 1.2f, IDS_NEURAL_NET_PROPERTIES, FONT_ALIGN_CENTER,
                                NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    FontString* const titleFont = m_Title->GetFontString();
    titleFont->EnableMultiLine();

    m_Title->SetText(L"Freelancer Encountered an Error");

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    HUDPushInputFocus(this);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data);
}

void CNNError::Dismiss()
{
    if (m_Parent != nullptr)
        m_Parent->ProcessMessage(WIN_MSG_CONFIRM_ANSWER, 0, 0);
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x00488960
void CNNError::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x00472940
bool CNNError::KeyEvent(unsigned key, unsigned char* modifiers)
{
    if ((*modifiers & WIN3D_KEY_PRESSED) == 0)
        return false;
    if (key != VK_ESCAPE && key != VK_RETURN)
        return false;
    Dismiss();
    return true;
}

// Retail: 0x00472880
intptr_t CNNError::SetProperty(int msg, uintptr_t control, uintptr_t /*extra*/)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (control == reinterpret_cast<uintptr_t>(m_OkayButton))
            Dismiss();
        return 0;
    }
    return 0;
}

// Retail: 0x004727f0
bool CNNError::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL && msgID != USER_ENTER)
        return false;
    Dismiss();
    return true;
}

namespace
{
    // Shows text, or the string ids when text is null. Does nothing when an error box is open.
    void RaiseErrorDialog(wchar_t const* text, unsigned ids, CWin3D* parent)
    {
        if (Win3DFindByClassName("NN_Error") != nullptr)
            return;
        CWin3D* const created = WinFactoryCreate("NN_Error", "NN_Error", parent, nullptr);
        if (created == nullptr)
            return;
        CNNError* const dialog = static_cast<CNNError*>(created);
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->PlaceAtOffset(zero);
        if (dialog->GetTitle() != nullptr)
            dialog->GetTitle()->HideAndDeactivate();
        if (dialog->GetText() != nullptr)
        {
            if (text != nullptr)
                dialog->GetText()->SetText(text);
            else
                dialog->GetText()->SetTextIDs(ids);
        }
        dialog->CaptureMouse();
    }

    void RaiseWithIDs(unsigned ids, CWin3D* parent)
    {
        RaiseErrorDialog(nullptr, ids, parent);
    }

    // Runs frames until the box is closed or the program ends.
    void PumpUntilErrorDismissed(bool updateServer)
    {
        int exitCode = 0;
        if (Win3DFindByClassName("NN_Error") == nullptr)
            return;
        do
        {
            Sleep(MODAL_FRAME_SLEEP_MS);
            if (!PumpMessages(&exitCode))
                return;
            if (updateServer)
            {
                if (g_Server != nullptr)
                    g_Server->Update();
            }
            else
            {
                WaitForClientRunPermission();
            }
            Win3DUpdateAll(GetClientFrameTimeCapped());
            if (BeginClientRenderFrame())
            {
                Win3DDrawAll();
                EndClientRenderFrame();
            }
            if (!updateServer)
                GiveServerRunPermission();
        } while (Win3DFindByClassName("NN_Error") != nullptr);
    }
} // namespace

// Retail: 0x00473c00
void CNNError::Open(unsigned ids, CWin3D* parent)
{
    RaiseWithIDs(ids, parent);
}

// Retail: 0x00473ca0
CWin3D* CNNError::Find()
{
    return Win3DFindByClassName("NN_Error");
}

// Retail: 0x00473cb0
void CNNError::RunModal(unsigned ids, bool updateServer, CWin3D* parent)
{
    RaiseWithIDs(ids, parent);
    PumpUntilErrorDismissed(updateServer);
}

void CNNError::RunModalText(wchar_t const* text, bool updateServer, CWin3D* parent)
{
    RaiseErrorDialog(text, 0, parent);
    PumpUntilErrorDismissed(updateServer);
}

// Updates all windows but draws only the error box and the cursor.
// Retail: 0x00473e00
bool CNNError::RunModalMessage(char const* message)
{
    if (Win3DFindByClassName("NN_Error") != nullptr)
        return true;

    CWin3D* const created = WinFactoryCreate("NN_Error", "NN_Error", nullptr, nullptr);
    if (created != nullptr)
    {
        CNNError* const dialog = static_cast<CNNError*>(created);
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->PlaceAtOffset(zero);
        if (dialog->GetTitle() != nullptr)
            dialog->GetTitle()->ShowAndActivate();
        wchar_t wide[0x400] = {};
        mbstowcs(wide, message, sizeof(wide) / sizeof(wide[0]) - 1);
        if (dialog->GetText() != nullptr)
            dialog->GetText()->SetText(wide);
        dialog->CaptureMouse();
    }

    int exitCode = 0;
    Sleep(MODAL_FRAME_SLEEP_MS);
    if (!PumpMessages(&exitCode))
        return true;

    do
    {
        Win3DUpdateAll(GetClientFrameTimeCapped());
        CWin3D* const live = Win3DFindByClassName("NN_Error");
        if (live == nullptr)
            break;
        if (BeginClientRenderFrame())
        {
            Win3DBeginDraw();
            live->Draw();
            Win3DFlushBeforeOverlayDraw();
            MouseFrameUpdate();
            EndClientRenderFrame();
        }
        Sleep(MODAL_FRAME_SLEEP_MS);
    } while (PumpMessages(&exitCode));

    return true;
}
