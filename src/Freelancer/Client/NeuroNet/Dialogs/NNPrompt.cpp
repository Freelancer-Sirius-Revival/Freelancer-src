// The prompt box: building it for each mode, its blocking message loop and the button and text
// entry handling. See NNPrompt.h.
//
// Retail: freelancer.exe, class NN_Prompt.

#include "NNPrompt.h"

#include "Core/ClientState.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"
#include "Resources/StringIDs.h"

#include <wchar.h>
#include <windows.h>

CWinfactory<CNNPrompt> g_NNPromptFactory("NN_Prompt");

// Constants local to this file.
namespace
{
    char const PROMPT_FRAME_MESH[] = "Interface\\NeuroNet\\errorexplanation.cmp";
    char const PROMPT_EXIT_MESH[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    wchar_t const PROMPT_EDIT_SEED[] = L" ";

    // The text style of the text-entry prompt's question.
    constexpr unsigned short TEXT_STYLE_PROMPT_ENTRY = 0x5c12;

    // The wait between two frames of the prompt's blocking loop.
    constexpr DWORD MODAL_FRAME_SLEEP_MS = 10;
} // namespace

CNNPrompt::CNNPrompt()
    : m_Result(nullptr)
    , m_EditText(nullptr)
    , m_Mode(PROMPT_MODE_TEXT_ENTRY)
    , m_PromptText(nullptr)
    , m_PromptEdit(nullptr)
    , m_PromptExit(nullptr)
    , m_PromptNo(nullptr)
    , m_PromptYes(nullptr)
{
    ++g_ModalCaptureCount;
}

// Retail: 0x00472a20
CNNPrompt::~CNNPrompt()
{
    --g_ModalCaptureCount;
    Win3DSetKeyFocus(nullptr);
}

// Text entry uses a masked edit control. Only the Yes/No prompt registers both answer keys.
// Retail: 0x00472ab0
bool CNNPrompt::Create(CWin3D* newParent, void* data)
{
    // CWin3D::Create runs first, with a null payload.
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    MouseSetCursor("Arrow", false);

    NNPromptPayload const* const payload = static_cast<NNPromptPayload const*>(data);
    // The payload is not null-tested.
    m_Mode = payload->Mode;

    // (0, 0, -1.7), NN_Error's frame mesh and argument list.
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector framePosition = {0.0f, 0.0f, -1.7f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "PromptFrame", PROMPT_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    Vector textOffset = {-0.35f, 0.12f, -1.0f};
    m_PromptText = CreateRichTextWin("PromptText", 0.7f, 0.15f, &textOffset,
                                     RICH_TEXT_AUTO_SCROLLBAR);

    if (m_Mode == PROMPT_MODE_TEXT_ENTRY)
        m_PromptEdit = static_cast<CRichTextEditWin*>(
            WinFactoryCreate("PromptEdit", "RichTextEditWin", this, nullptr));
    else
        m_PromptEdit = nullptr;

    if (m_PromptEdit != nullptr)
    {
        m_PromptEdit->SetNormSize(0.6f, 0.03f);
        Vector editOffset = {-0.3f, -0.015f, -1.0f};
        m_PromptEdit->SetAttachOffset(&editOffset);
        m_PromptEdit->SetDrawFrame(false);
        m_PromptEdit->SetPasswordMode(true);
        m_PromptEdit->SetFixedStyle(true);
        m_PromptEdit->SetIMEEnabled(false);

        // The body style, onto the fixed-style list.
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            RdlAppendClone(m_PromptEdit->GetFixedStyle(), style);
        }

        // The prefix list.
        RdlClear(m_PromptEdit->GetPrefix());

        {
            CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(m_PromptEdit->GetPrefix(), justify);
        }

        {
            CTextPtrNode const space(PROMPT_EDIT_SEED, -1);
            RdlAppendClone(m_PromptEdit->GetPrefix(), space);
        }

        m_PromptEdit->RebuildDisplay();
        m_PromptEdit->Activate();
    }

    // A non-zero YesToolTipIDs replaces the default OK / Yes tool tip.
    int yesToolTip = (m_Mode == PROMPT_MODE_TEXT_ENTRY) ? IDS_TIP_ACCEPT_PASSWORD : NO_TOOL_TIP;
    if (payload->YesToolTipIDs != 0)
        yesToolTip = payload->YesToolTipIDs;
    int const noToolTip = payload->NoToolTipIDs;

    // The boxes, half extents {0.05, 0.017, 0}.
    Vector const buttonExtents = {0.05f, 0.017f, 0.0f};
    if (m_Mode == PROMPT_MODE_TEXT_ENTRY)
    {
        Vector okPosition = {0.0f, -0.065f, -1.0f};
        m_PromptYes = CreateRichTextWireButtonControl(WIRE_FLAGS_NONE, "PromptOk", "ui_select_item",
                                                      &okPosition, &buttonExtents, yesToolTip,
                                                      IDS_OK, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }
    else if (m_Mode == PROMPT_MODE_YES_NO || m_Mode == PROMPT_MODE_CHOICE)
    {
        Vector yesPosition = {-0.07f, -0.065f, -1.0f};
        unsigned const yesCaption = (m_Mode == PROMPT_MODE_YES_NO) ? IDS_YES : NO_TEXT;
        m_PromptYes = CreateRichTextWireButtonControl(
            WIRE_FLAGS_NONE, "PromptYes", "ui_select_item", &yesPosition, &buttonExtents,
            yesToolTip, yesCaption, NO_COMMAND, WIRE_EDGE_DEFAULT);

        Vector noPosition = {0.07f, -0.065f, -1.0f};
        unsigned const noCaption = (m_Mode == PROMPT_MODE_YES_NO) ? IDS_NO : NO_TEXT;
        m_PromptNo = CreateRichTextWireButtonControl(WIRE_FLAGS_NONE, "PromptNo", "ui_select_item",
                                                     &noPosition, &buttonExtents, noToolTip,
                                                     noCaption, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    Vector exitPosition = {0.345f, 0.105f, -1.0f};
    Vector exitExtents = {0.02f, 0.02f, 0.0f};
    m_PromptExit = CreateButtonControl(BUTTON_FLAGS_NONE, "PromptExit", PROMPT_EXIT_MESH, nullptr,
                                       "ui_select_item", nullptr, &exitPosition, nullptr,
                                       &exitExtents, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 6;

    if (m_Mode == PROMPT_MODE_YES_NO)
    {
        RegisterEvent(USER_YES);
        RegisterEvent(USER_NO);
        RegisterEvent(USER_CANCEL);
    }
    else if (m_Mode == PROMPT_MODE_CHOICE)
    {
        RegisterEvent(USER_CANCEL);
    }

    Win3DSetKeyFocus(this);
    return true;
}

// Retail: 0x00488960
void CNNPrompt::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

void CNNPrompt::CopyEditText()
{
    // The copy every close path makes: *m_EditText becomes the edit's text.
    if (m_PromptEdit == nullptr || m_EditText == nullptr)
        return;
    wchar_t buffer[0x400];
    m_PromptEdit->GetText(buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
    m_EditText->assign(buffer, wcslen(buffer));
}

void CNNPrompt::Close()
{
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// No and Cancel return the same answer. Only a button click selects the second choice.
// Retail: 0x00473070
bool CNNPrompt::OnEvent(unsigned msgID)
{
    PromptAnswer answer = PROMPT_ANSWER_CANCEL;
    if (msgID == USER_YES)
        answer = PROMPT_ANSWER_YES;
    else if (msgID != USER_CANCEL && msgID != USER_NO)
        return false;

    CopyEditText();
    if (m_Result != nullptr)
        *m_Result = answer;
    Close();
    return true;
}

// Enter reports Yes even for a prompt with custom choices.
// Retail: 0x00473240
bool CNNPrompt::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    PromptAnswer answer = PROMPT_ANSWER_CANCEL;
    if (msg == WIN_MSG_ENTER)
        answer = PROMPT_ANSWER_YES;
    else if (msg != WIN_MSG_ESCAPE)
        return CWinControl::ProcessMessage(msg, param2, param3);

    CopyEditText();
    if (m_Result != nullptr)
        *m_Result = answer;
    Close();
    return true;
}

// The choice buttons return distinct answers so the caller can tell either from Cancel.
// Retail: 0x00473420
intptr_t CNNPrompt::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Every path returns 0 and none reaches WinControl's switch.
    (void)param3;
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        Vector const& offset = *reinterpret_cast<Vector const*>(param2);
        SetOffset(offset.x, offset.y, offset.z);
        SetPosition(&Placement.translation);
        return 0;
    }
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    if (param2 == reinterpret_cast<uintptr_t>(m_PromptExit))
    {
        CopyEditText();
        if (m_Result != nullptr)
            *m_Result = PROMPT_ANSWER_CANCEL;
        Close();
        return 0;
    }

    if (param2 == reinterpret_cast<uintptr_t>(m_PromptNo))
    {
        CopyEditText();
        if (m_Result != nullptr)
            *m_Result = (m_Mode == PROMPT_MODE_CHOICE) ? PROMPT_ANSWER_SECOND_CHOICE : PROMPT_ANSWER_CANCEL;
    }
    else if (param2 == reinterpret_cast<uintptr_t>(m_PromptYes))
    {
        // The left choice button returns the first choice, while Enter returns Yes.
        CopyEditText();
        if (m_Mode == PROMPT_MODE_CHOICE)
        {
            if (m_Result != nullptr)
                *m_Result = PROMPT_ANSWER_FIRST_CHOICE;
            Close();
            return 0;
        }
        if (m_Result != nullptr)
            *m_Result = PROMPT_ANSWER_YES;
    }
    else
    {
        return 0;
    }

    // Close's steps.
    ReleaseMouse();
    CWin3D::DeleteTree(this);
    return 0;
}

// Retail: 0x00473770
void CNNPrompt::SetPromptIDs(unsigned ids, unsigned short styleID)
{
    if (m_PromptText == nullptr || ids == 0)
        return;

    RenderDisplayList text;
    CStyleNode style(styleID);
    RdlAppendNode(text, style.Clone());

    // No trailing-paragraph trim.
    if (LoadIDsIntoRdl(ids, text))
    {
        m_PromptText->ClearContent();
        m_PromptText->AppendContent(text);
    }
}

// Retail: 0x004738e0
void CNNPrompt::SetPromptRdl(RenderDisplayList const* text, unsigned short styleID)
{
    // text is not null-tested.
    if (m_PromptText == nullptr)
        return;
    m_PromptText->ClearContent();
    CStyleNode style(styleID);
    m_PromptText->AppendNode(style);
    m_PromptText->AppendContent(*text);
}

// Retail: 0x00473970
void CNNPrompt::SetButtonRdl(PromptButton which, RenderDisplayList const* caption)
{
    // Neither the box nor its caption window is null-tested.
    CRichTextWireButtonControl* button = nullptr;
    if (which == PROMPT_BUTTON_YES)
        button = m_PromptYes;
    else if (which == PROMPT_BUTTON_NO)
        button = m_PromptNo;
    else
        return;

    CRichTextWin* const captionWin = *button->GetTextWinRef();
    captionWin->ClearContent();
    CStyleNode style(TEXT_STYLE_BUTTON);
    captionWin->AppendNode(style);
    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    captionWin->AppendNode(justify);
    captionWin->AppendContent(*caption);
}

// Helpers local to this file.
namespace
{
    // The head the three entry points share. A prompt that is already up is reused as it is;
    // the payload then goes nowhere.
    CNNPrompt* RaisePrompt(NNPromptPayload* payload)
    {
        CWin3D* found = Win3DFindByClassName("NN_Prompt");
        if (found == nullptr)
            found = WinFactoryCreate("NN_Prompt", "NN_Prompt", nullptr, payload);
        return static_cast<CNNPrompt*>(found);
    }

    void CentrePrompt(CNNPrompt* dialog)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    }

    // The modal pump the three entry points share.
    bool PumpWhilePromptUp(bool updateServer)
    {
        int exitCode = 0;
        if (Win3DFindByClassName("NN_Prompt") == nullptr)
            return true;
        do
        {
            Sleep(MODAL_FRAME_SLEEP_MS);
            UpdateClientTiming();
            if (!PumpMessages(&exitCode))
                return false;
            if (updateServer)
                g_Server->Update();
            else
                WaitForClientRunPermission();
            double const delta = GetClientFrameTimeCapped();
            Win3DUpdateAll(delta);
            CallClientStateUpdateSlot((float)delta);
            if (!updateServer)
                GiveServerRunPermission();
        } while (Win3DFindByClassName("NN_Prompt") != nullptr);
        return true;
    }
} // namespace

// The edit starts with the caller's text and copies it back even when the user cancels.
// Retail: 0x00473f70
bool CNNPrompt::RunTextEntry(unsigned ids, std::wstring* text, bool updateServer,
                             int okToolTipIDs)
{
    NNPromptPayload payload = {okToolTipIDs, NO_TOOL_TIP, PROMPT_MODE_TEXT_ENTRY};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptIDs(ids, TEXT_STYLE_PROMPT_ENTRY);
        // Text is not null-tested.
        wchar_t const* const seed = text->c_str();
        if (dialog->GetPromptEdit() != nullptr)
            dialog->GetPromptEdit()->SetText(seed, nullptr);
        dialog->SetEditText(text);
        dialog->SetResult(&result);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;
    return result == PROMPT_ANSWER_YES;
}

// Retail: 0x004740f0
bool CNNPrompt::RunYesNo(unsigned ids, unsigned short styleID, bool updateServer,
                         int yesToolTipIDs, int noToolTipIDs)
{
    NNPromptPayload payload = {yesToolTipIDs, noToolTipIDs, PROMPT_MODE_YES_NO};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptIDs(ids, styleID);
        dialog->SetResult(&result);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;
    return result == PROMPT_ANSWER_YES;
}

// Only button answers write outChoice. Enter can return success without writing it.
// Retail: 0x00474260
bool CNNPrompt::RunChoice(RenderDisplayList const* text, unsigned short styleID,
                          RenderDisplayList const* yesCaption, RenderDisplayList const* noCaption,
                          int* outChoice, bool updateServer)
{
    NNPromptPayload payload = {NO_TOOL_TIP, NO_TOOL_TIP, PROMPT_MODE_CHOICE};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptRdl(text, styleID);
        dialog->SetResult(&result);
        dialog->SetButtonRdl(PROMPT_BUTTON_YES, yesCaption);
        dialog->SetButtonRdl(PROMPT_BUTTON_NO, noCaption);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;

    if (result == PROMPT_ANSWER_CANCEL)
        return false;
    if (result == PROMPT_ANSWER_FIRST_CHOICE)
    {
        *outChoice = 0;
        return true;
    }
    if (result == PROMPT_ANSWER_SECOND_CHOICE)
        *outChoice = 1;
    return true;
}
