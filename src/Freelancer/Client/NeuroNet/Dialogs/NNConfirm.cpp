// The confirmation box: building its frame, text and Yes / No buttons, and posting the answer to
// the parent. See NNConfirm.h.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_Confirm.

#include "NNConfirm.h"

#include "Common/Fonts/FontString.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"

#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <wchar.h>

CWinfactory<CNNConfirm> g_NNConfirmFactory("NN_Confirm");

// Constants local to this file.
namespace
{
    char const CONFIRM_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";
} // namespace

CNNConfirm::CNNConfirm()
    : m_Frame(nullptr)
    , m_Text(nullptr)
    , m_YesBox(nullptr)
    , m_NoBox(nullptr)
    , m_YesText(nullptr)
    , m_NoText(nullptr)
{
    // Create writes every field before anything reads it; here they also start null.
}

// Retail: 0x00488320
CNNConfirm::~CNNConfirm()
{
    // No HUDPopInputFocus here -- Create pushed no input focus.
    --g_ModalCaptureCount;
    Win3DSetKeyFocus(nullptr);
}

// Retail: 0x004883b0
bool CNNConfirm::Create(CWin3D* newParent, void* data)
{
    NNConfirmPayload const* const payload = static_cast<NNConfirmPayload const*>(data);
    wchar_t const* const question = payload->Text;

    // The frame position, a component-wise sum.
    float const base[3] = {-0.018f, 0.0f, -1.0f};
    float const delta[3] = {0.02f, 0.015f, 0.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const framePosition = {base[0] + delta[0], base[1] + delta[1], base[2] + delta[2]};
    m_Frame = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "Confirm_deleteBox", CONFIRM_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    float const ROW_OFFSET_Y = 0.05f;
    float const TEXT_OFFSET_X = 0.025f;
    float const YES_OFFSET_X = 0.085f;
    float const NO_OFFSET_X = 0.13f;

    Vector const textPosition = {base[0] + TEXT_OFFSET_X, base[1] + ROW_OFFSET_Y, base[2]};
    m_Text = CreateTextControl("Confirm_delTxt", payload->Style, &textPosition, nullptr, 0.4f,
                               0.12f, 1.0f, IDS_ACCEPT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                               TEXT_ANCHOR_CENTER);

    // The text's FontString goes multi-line (re-laid out) unless it already is.
    FontString* const font = m_Text->GetFontString();
    font->EnableMultiLine();
    m_Text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(question), 0);

    Vector const buttonExtents = {0.09f, 0.021f, 0.0f};
    Vector const yesPosition = {base[0] - YES_OFFSET_X, base[1] - ROW_OFFSET_Y, base[2]};
    m_YesBox = CreateWireButtonControl(WIRE_FLAGS_NONE, "Confirm_delBtnYes", nullptr, &yesPosition,
                                       &buttonExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);

    Vector const noPosition = {base[0] + NO_OFFSET_X, base[1] - ROW_OFFSET_Y, base[2]};
    m_NoBox = CreateWireButtonControl(WIRE_FLAGS_NONE, "Confirm_delBtnNo", nullptr, &noPosition,
                                      &buttonExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);

    // The captions on the boxes' positions.
    m_YesText = CreateTextControl("Confirm_delBtnYesText", "ButtonText", &yesPosition, nullptr,
                                  0.27f, 0.03f, 1.0f, IDS_YES, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                  TEXT_ANCHOR_CENTER);
    m_NoText = CreateTextControl("Confirm_delBtnNoText", "ButtonText", &noPosition, nullptr, 0.27f,
                                 0.03f, 1.0f, IDS_NO, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                 TEXT_ANCHOR_CENTER);

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 7;
    RegisterEvent(USER_YES);
    RegisterEvent(USER_NO);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);
    Win3DSetKeyFocus(this);
    ++g_ModalCaptureCount;

    return CWin3D::Create(newParent, data);
}

// Notify the parent while the dialog still owns the mouse, then delete the dialog.
void CNNConfirm::Answer(ConfirmAnswer answer)
{
    if (m_Parent != nullptr)
        m_Parent->ProcessMessage(WIN_MSG_CONFIRM_ANSWER, answer, 0);
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x00488960
void CNNConfirm::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x004887d0
bool CNNConfirm::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    // WIN_MSG_ESCAPE / WIN_MSG_ENTER go on to SetProperty with param2 and param3; always false.
    if (msg == WIN_MSG_ESCAPE || msg == WIN_MSG_ENTER)
        SetProperty((int)msg, param2, param3);
    return false;
}

// Clicks answer directly. Escape goes through the Cancel command.
// Retail: 0x00488800
intptr_t CNNConfirm::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Every path returns 0; nothing reaches WinControl's switch.
    (void)param3;
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (param2 == reinterpret_cast<uintptr_t>(m_YesBox))
        {
            Answer(CONFIRM_ANSWER_YES);
            return 0;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_NoBox))
        {
            Answer(CONFIRM_ANSWER_NO);
            return 0;
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Invalid button in confirmation dialog\n");
        return 0;
    }
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        Vector const& offset = *reinterpret_cast<Vector const*>(param2);
        SetOffset(offset.x, offset.y, offset.z);
        SetPosition(&Placement.translation);
        return 0;
    }
    if (msg == WIN_MSG_ESCAPE)
    {
        // Escape answers "no".
        OnEvent(USER_CANCEL);
        return 0;
    }
    return 0;
}

// Enter confirms and Cancel answers No. Both answers destroy the dialog.
// Retail: 0x00488700
bool CNNConfirm::OnEvent(unsigned msgID)
{
    switch (msgID)
    {
    case USER_CANCEL:
    case USER_NO:
        Answer(CONFIRM_ANSWER_NO);
        return true;
    case USER_ENTER:
    case USER_YES:
        Answer(CONFIRM_ANSWER_YES);
        return true;
    default:
        return false;
    }
}

// Helpers local to this file.
namespace
{
    // The tail NNConfirmOpen and NNConfirmOpenFormatted share.
    CWin3D* RaiseConfirm(CWin3D* parent, NNConfirmPayload* payload)
    {
        if (Win3DFindByClassName("NN_Confirm") != nullptr)
            return nullptr;
        CWin3D* const created = WinFactoryCreate("NN_Confirm", "NN_Confirm", parent, payload);
        if (created == nullptr)
            return nullptr;
        CNNConfirm* const dialog = static_cast<CNNConfirm*>(created);
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
        dialog->CaptureMouse();
        return created;
    }
} // namespace

// Retail: 0x004889e0
CWin3D* NNConfirmOpen(CWin3D* parent, wchar_t const* text, char const* style)
{
    NNConfirmPayload payload;
    payload.Text = text;
    payload.Style = style;
    if (style == nullptr)
        payload.Style = "ConfirmText";
    return RaiseConfirm(parent, &payload);
}

// Retail: 0x00488a80
void NNConfirmOpenFormatted(CWin3D* parent, wchar_t const* name, char const* style)
{
    wchar_t format[0x400];
    wchar_t formatted[0x400];
    GetIDsStringWWithRawFallback(IDS_CONFIRM_DELETE_FORMAT, format,
                                 (int)(sizeof(format) / sizeof(format[0])));
    swprintf(formatted, sizeof(formatted) / sizeof(formatted[0]), format, name);

    // A null style becomes "ConfirmPlayerText".
    NNConfirmPayload payload;
    payload.Text = formatted;
    payload.Style = style;
    if (payload.Style == nullptr)
        payload.Style = "ConfirmPlayerText";
    RaiseConfirm(parent, &payload);
}
