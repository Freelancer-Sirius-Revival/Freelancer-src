// The confirmation box with a question and the buttons Yes and No.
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

namespace
{
    char const CONFIRM_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";
} // namespace

CNNConfirm::CNNConfirm()
    : m_Text(nullptr)
    , m_YesBox(nullptr)
    , m_NoBox(nullptr)
{
}

// Retail: 0x00488320
CNNConfirm::~CNNConfirm()
{
    --g_ModalCaptureCount;
    Win3DSetKeyFocus(nullptr);
}

// Retail: 0x004883b0
bool CNNConfirm::Create(CWin3D* newParent, void* data)
{
    NNConfirmPayload const* const payload = static_cast<NNConfirmPayload const*>(data);
    wchar_t const* const question = payload->Text;

    Vector const base = {-0.018f, 0.0f, -1.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const framePosition = base + Vector{0.02f, 0.015f, 0.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "Confirm_deleteBox", CONFIRM_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    float const ROW_OFFSET_Y = 0.05f;
    float const TEXT_OFFSET_X = 0.025f;
    float const YES_OFFSET_X = 0.085f;
    float const NO_OFFSET_X = 0.13f;

    Vector const textPosition = base + Vector{TEXT_OFFSET_X, ROW_OFFSET_Y, 0.0f};
    m_Text = CreateTextControl("Confirm_delTxt", payload->Style, &textPosition, nullptr, 0.4f,
                               0.12f, 1.0f, IDS_ACCEPT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                               TEXT_ANCHOR_CENTER);

    FontString* const font = m_Text->GetFontString();
    font->EnableMultiLine();
    m_Text->SetText(question);

    Vector const buttonExtents = {0.09f, 0.021f, 0.0f};
    Vector const yesPosition = base + Vector{-YES_OFFSET_X, -ROW_OFFSET_Y, 0.0f};
    m_YesBox = CreateWireButtonControl(WIRE_FLAGS_NONE, "Confirm_delBtnYes", nullptr, &yesPosition,
                                       &buttonExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);

    Vector const noPosition = base + Vector{NO_OFFSET_X, -ROW_OFFSET_Y, 0.0f};
    m_NoBox = CreateWireButtonControl(WIRE_FLAGS_NONE, "Confirm_delBtnNo", nullptr, &noPosition,
                                      &buttonExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);

    CreateTextControl("Confirm_delBtnYesText", "ButtonText", &yesPosition, nullptr,
                      0.27f, 0.03f, 1.0f, IDS_YES, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                      TEXT_ANCHOR_CENTER);
    CreateTextControl("Confirm_delBtnNoText", "ButtonText", &noPosition, nullptr, 0.27f,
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

// The parent is told first, because DeleteTree ends this object.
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
bool CNNConfirm::ProcessMessage(unsigned msg, unsigned value, unsigned extra)
{
    if (msg == WIN_MSG_ESCAPE || msg == WIN_MSG_ENTER)
        SetProperty((int)msg, value, extra);
    return false;
}

// Retail: 0x00488800
intptr_t CNNConfirm::SetProperty(int msg, uintptr_t control, uintptr_t /*extra*/)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (control == reinterpret_cast<uintptr_t>(m_YesBox))
        {
            Answer(CONFIRM_ANSWER_YES);
            return 0;
        }
        if (control == reinterpret_cast<uintptr_t>(m_NoBox))
        {
            Answer(CONFIRM_ANSWER_NO);
            return 0;
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Invalid button in confirmation dialog\n");
        return 0;
    }
    if (msg == WIN_MSG_ESCAPE)
    {
        OnEvent(USER_CANCEL);
        return 0;
    }
    return 0;
}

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

namespace
{
    // Returns null when a confirmation is already open.
    CWin3D* RaiseConfirm(CWin3D* parent, NNConfirmPayload* payload)
    {
        if (Win3DFindByClassName("NN_Confirm") != nullptr)
            return nullptr;
        CWin3D* const created = WinFactoryCreate("NN_Confirm", "NN_Confirm", parent, payload);
        if (created == nullptr)
            return nullptr;
        CNNConfirm* const dialog = static_cast<CNNConfirm*>(created);
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->PlaceAtOffset(zero);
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

    NNConfirmPayload payload;
    payload.Text = formatted;
    payload.Style = style;
    if (payload.Style == nullptr)
        payload.Style = "ConfirmPlayerText";
    RaiseConfirm(parent, &payload);
}
