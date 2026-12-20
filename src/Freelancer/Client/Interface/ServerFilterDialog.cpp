// CServerFilterDialog: building, drawing and message handling of the server filter box. Declared
// in ServerFilterDialog.h.
//
// Retail: freelancer.exe, class ServerFilterDialog.

#include "ServerFilterDialog.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtWtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Core/ClientState.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Win3D.h"
#include "WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"

#include "Resources/StringIDs.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

CWinfactory<CServerFilterDialog> g_ServerFilterDialogFactory("ServerFilterDialog");

// Helpers local to this file.
namespace
{
    // -0.2f + 0.03f, the exact sum rounded once, as the x87 does.
    float const FILTER_LABEL_X =
        (float)((double)(-0.200000003f) + (double)0.0299999993f);

    // Both sums are exact in double, so the one rounding to float matches the x87's.
    float const FILTER_DATA_X = (float)((double)0.280000001f +
                                                   (double)FILTER_LABEL_X +
                                                   (double)0.0299999993f);

    // The height of a row's label and edit box; both are centred on the row's y.
    constexpr float FILTER_ROW_HEIGHT = 0.0299999993f;

    // The rows' label and tool tip string ids, one pair per CServerFilter flag.
    constexpr unsigned IDS_FILTER_PING = 0x60078;
    constexpr unsigned IDS_FILTER_KNOWN = 0x60074;
    constexpr unsigned IDS_FILTER_VERSION = 0x60073;
    constexpr unsigned IDS_FILTER_PASSWORD = 0x60077;
    constexpr unsigned IDS_FILTER_LAN = 0x60075;
    constexpr unsigned IDS_TIP_FILTER_PING = 0x1b58;
    constexpr unsigned IDS_TIP_FILTER_KNOWN = 0x1b59;
    constexpr unsigned IDS_TIP_FILTER_VERSION = 0x1b5a;
    constexpr unsigned IDS_TIP_FILTER_PASSWORD = 0x1b5c;
    constexpr unsigned IDS_TIP_FILTER_LAN = 0x1b5d;

    // The rows are, in order, FilterPing, FilterKnown, FilterVersion, FilterPassword and
    // FilterLan.
    ServerFilterRowDesc const SERVER_FILTER_ROWS[SERVER_FILTER_ROW_COUNT] = {
        {0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, 0.119999997f, 1, IDS_FILTER_PING,
         IDS_TIP_FILTER_PING},
        {0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_KNOWN,
         IDS_TIP_FILTER_KNOWN},
        {0.0f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_VERSION,
         IDS_TIP_FILTER_VERSION},
        {-0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_PASSWORD,
         IDS_TIP_FILTER_PASSWORD},
        {-0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_LAN,
         IDS_TIP_FILTER_LAN},
    };

    // The number in the rows' names ("FilterCheck%d" ...), starts at 1 and is raised by every
    // Build; nothing resets it, so each dialog gets fresh names.
    int s_ServerFilterRowCounter = 1;

    char const* const SERVER_FILTER_DIALOG_CLASS = "ServerFilterDialog";

    char const CHECK_MESH[] = "Interface\\NeuroNet\\Inventory\\check.3db";
    char const CHECK_ALT_MESH[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";
    char const CHECK_SOUND[] = "ui_shipview_select";
    char const BACK_PLANE_MESH[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";
    char const BACKGROUND_MESH[] = "Interface\\intro\\objects\\MULTI_attentionreq'd.cmp";
    char const CANCEL_MESH[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const SELECT_SOUND[] = "ui_select_item";
} // namespace

CServerFilterDialog::CServerFilterDialog()
    : m_OkButton(nullptr)
    , m_CancelButton(nullptr)
    , m_Title(nullptr)
    , m_Target(nullptr)
{
}

// Retail: 0x00562f60
CServerFilterDialog::~CServerFilterDialog()
{
    // m_Backup has no destructor.
}

// Give all controls in a row the same numeric suffix, then advance the shared counter.
// Retail: 0x00562a60
void ServerFilterDialogRow::Build(CWinControl* dialog, ServerFilterRowDesc const& desc)
{
    // The names go through a 0x2000-byte buffer.
    char name[0x2000];
    Vector const* const dialogOffset = &dialog->Offset;

    // The row's tool tip twice, then BUTTON_PROP_GLOW = 1.
    Vector const checkOffset = {desc.x, desc.y, desc.z};
    Vector const checkHalfExtents = {0.0120000001f, 0.0120000001f, 0.0f};
    _snprintf(name, sizeof(name), "FilterCheck%d", s_ServerFilterRowCounter);
    Check = dialog->CreateToggleButtonControl(BUTTON_FLAGS_NONE, name, CHECK_MESH, CHECK_ALT_MESH,
                                              CHECK_SOUND, nullptr, &checkOffset, nullptr,
                                              &checkHalfExtents, desc.ToolTipIDs, desc.ToolTipIDs);
    Check->SetProperty(BUTTON_PROP_GLOW, 1, 0);

    _snprintf(name, sizeof(name), "FilterLabel%d", s_ServerFilterRowCounter);
    Label = static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", dialog, nullptr));
    {
        RenderDisplayList text;
        LoadIDsIntoRdl(desc.LabelIDs, text); // result ignored
        Label->ClearContent();
        {
            CStyleNode const style(TEXT_STYLE_PAGE_LABEL);
            Label->AppendNode(style);
        }
        Label->AppendContent(text);
    }

    // Summed in double in this order and rounded to float.
    Vector const labelOffset = {
        (float)((double)desc.LabelX +
                           (double)dialogOffset->x),
        (float)((FILTER_ROW_HEIGHT * 0.5 + (double)desc.y) +
                           (double)dialogOffset->y),
        (float)((double)desc.z + (double)dialogOffset->z)};
    Label->SetAttachOffset(&labelOffset);

    Label->SetNormSize(desc.HasData != 0 ? 0.280000001f : 0.379999995f, FILTER_ROW_HEIGHT);

    Label->GetToolTipHoverInfo()->IDsAlt = desc.ToolTipIDs;
    Label->SetToolTipEnabled(true);
    Label->SetAlignMode(RICH_ALIGN_MIDDLE);

    if (desc.HasData == 0)
    {
        Edit = nullptr;
    }
    else
    {
        // The edit box: fixed style TEXT_STYLE_BODY, no IME, a centred one-space prefix, four characters.
        _snprintf(name, sizeof(name), "FilterData%d", s_ServerFilterRowCounter);
        Edit = static_cast<CRichTextEditWin*>(
            WinFactoryCreate(name, "RichTextEditWin", dialog, nullptr));
        Vector const dataOffset = {
            (float)((double)desc.DataX +
                               (double)dialogOffset->x),
            (float)((FILTER_ROW_HEIGHT * 0.5 + (double)desc.y) +
                               (double)dialogOffset->y),
            (float)((double)desc.z +
                               (double)dialogOffset->z)};
        Edit->SetAttachOffset(&dataOffset);
        Edit->SetNormSize(0.100000001f, FILTER_ROW_HEIGHT);
        Edit->SetFixedStyle(true);
        Edit->SetIMEEnabled(false);
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            RdlAppendClone(Edit->GetFixedStyle(), style);
        }
        {
            CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(Edit->GetPrefix(), justify);
        }
        {
            CTextNode const space(L" ", -1);
            RdlAppendClone(Edit->GetPrefix(), space);
        }
        Edit->SetMaxLength(4);
        Edit->SetDrawFrame(true);
        Edit->SetFrameColor(g_HUDChromeColorRGBA);
        Edit->SetAlignMode(RICH_ALIGN_MIDDLE);
    }

    ++s_ServerFilterRowCounter;
}

// Apply the five toggles and ping limit to the live filter. Toggle state zero means checked.
// Retail: 0x00562fd0
void CServerFilterDialog::ReadControls()
{
    // Toggle state 0 is "on" (BUTTON_TOGGLE_PROP_GET_STATE reads it). The five rows write
    // FilterPing, FilterKnown, FilterVersion, FilterPassword and FilterLan;
    // FilterAllowNewPlayers is never edited by the dialog (nor shown by WriteControls).
    if (m_Target == nullptr)
        return;
    int state = 0;
    m_Rows[SERVER_FILTER_PING].Check->SetProperty(
        BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterPing = (unsigned char)(state == 0);
    m_Rows[SERVER_FILTER_KNOWN].Check->SetProperty(
        BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterKnown = (unsigned char)(state == 0);
    m_Rows[SERVER_FILTER_VERSION].Check->SetProperty(
        BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterVersion = (unsigned char)(state == 0);
    m_Rows[SERVER_FILTER_PASSWORD].Check->SetProperty(
        BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterPassword = (unsigned char)(state == 0);
    m_Rows[SERVER_FILTER_LAN].Check->SetProperty(
        BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterLan = (unsigned char)(state == 0);

    // The ping box's first 15 characters into the maximum; the minimum back to 0.
    wchar_t text[0x10];
    m_Rows[SERVER_FILTER_PING].Edit->GetText(text, _countof(text));
    m_Target->PingMax = (unsigned)MsvcrtWtoi(text);
    m_Target->PingMin = 0;
}

// Retail: 0x005630f0
void CServerFilterDialog::WriteControls()
{
    // BUTTON_TOGGLE_PROP_SET_STATE with the enable flag (the toggle turns a zero into state 1).
    if (m_Target == nullptr)
        return;
    m_Rows[SERVER_FILTER_PING].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterPing, 0);
    m_Rows[SERVER_FILTER_KNOWN].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterKnown, 0);
    m_Rows[SERVER_FILTER_VERSION].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterVersion, 0);
    m_Rows[SERVER_FILTER_PASSWORD].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterPassword, 0);
    m_Rows[SERVER_FILTER_LAN].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterLan, 0);

    wchar_t text[0x10];
    _ultow(m_Target->PingMax, text, 10);
    m_Rows[SERVER_FILTER_PING].Edit->SetText(text, nullptr);
}

// Release capture before deleting the entire dialog, including this object.
void CServerFilterDialog::Close()
{
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Save the caller's filter for cancellation and give the ping field initial focus.
// Retail: 0x005631c0
bool CServerFilterDialog::Create(CWin3D* newParent, void* data)
{
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    Offset.z = -1.0f;
    SetMesh(BACK_PLANE_MESH, nullptr);

    // "Filter_BG" 0.01 behind the plane; not kept.
    Vector const backgroundOffset = {Offset.x, Offset.y, Offset.z + 0.00999999978f};
    Vector const zeroHalfExtents = {0.0f, 0.0f, 0.0f};
    Vector const backgroundStartYpr = {0.0f, 0.0f, 0.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "Filter_BG", BACKGROUND_MESH, &backgroundOffset, nullptr, &zeroHalfExtents, &backgroundStartYpr);

    m_Target = static_cast<CServerFilter*>(data);
    m_Backup = *m_Target;

    m_Title = static_cast<CRichTextWin*>(WinFactoryCreate("FilterTitle", "RichTextWin", this, nullptr));
    Vector const titleOffset = {Offset.x + -0.150000006f, Offset.y + 0.189999998f, Offset.z};
    m_Title->SetAttachOffset(&titleOffset);
    m_Title->SetNormSize(0.300000012f, 0.0399999991f);
    {
        RenderDisplayList text;
        LoadIDsIntoRdl(IDS_SELECT_FILTER_OPTIONS, text); // result ignored
        m_Title->ClearContent();
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            m_Title->AppendNode(style);
        }
        {
            CStyleNode const style(TEXT_STYLE_SCREEN_TITLE);
            m_Title->AppendNode(style);
        }
        m_Title->AppendContent(text);
    }

    Vector const cancelOffset = {0.224999994f, 0.174999997f, -1.0f};
    Vector const cancelHalfExtents = {0.0199999996f, 0.0199999996f, 0.0f};
    m_CancelButton = CreateButtonControl(
        BUTTON_FLAGS_NONE, "FilterCancel", CANCEL_MESH, nullptr, SELECT_SOUND, nullptr,
        &cancelOffset, nullptr, &cancelHalfExtents, IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);

    Vector const okOffset = {0.0f, -0.170000002f, -1.0f};
    Vector const okHalfExtents = {0.0500000007f, 0.0170000009f, 0.0f};
    m_OkButton = CreateRichTextWireButtonControl(WIRE_FLAGS_NONE, "FilterOk", SELECT_SOUND,
                                                 &okOffset, &okHalfExtents, IDS_TIP_ACCEPT, IDS_OK,
                                                 NO_COMMAND, WIRE_EDGE_DEFAULT);

    for (int index = 0; index < SERVER_FILTER_ROW_COUNT; ++index)
        m_Rows[index].Build(this, SERVER_FILTER_ROWS[index]);

    WriteControls();
    CaptureMouse();
    if (m_Rows[SERVER_FILTER_PING].Edit != nullptr)
        m_Rows[SERVER_FILTER_PING].Edit->Activate();
    return true;
}

// Retail: 0x005635a0
bool CServerFilterDialog::MouseEvent(Win3DMouseEvent const* event)
{
    // On a button-down the edit boxes are dropped one by one until the mouse is
    // over one of them or its label, which then takes the focus. Every mouse event is taken.
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;

    bool focused = false;
    for (int index = 0; index < SERVER_FILTER_ROW_COUNT; ++index)
    {
        if (focused)
            continue;
        CRichTextEditWin* const data = m_Rows[index].Edit;
        if (data == nullptr)
            continue;
        data->Deactivate(false);
        Vector ray;
        if (data->HitTest(Win3DGetMouseRay(&ray)) ||
            m_Rows[index].Label->HitTest(Win3DGetMouseRay(&ray)))
        {
            data->Activate();
            focused = true;
        }
    }
    return true;
}

// Retail: 0x00563530
bool CServerFilterDialog::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // Escape (on its release, not the press) cancels: the copy back, then the close.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 || key != VK_ESCAPE)
        return false;
    *m_Target = m_Backup;
    Close();
    return true;
}

// Enter in the ping field applies the filter and keeps the dialog open. Escape restores the backup.
// Retail: 0x00563630
bool CServerFilterDialog::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    if (msg == WIN_MSG_ENTER)
    {
        // The ping box finished.
        CRichTextEditWin* const data = m_Rows[SERVER_FILTER_PING].Edit;
        if (reinterpret_cast<uintptr_t>(data) == (uintptr_t)param2)
        {
            if (data != nullptr)
                data->Deactivate(false);
            ReadControls();
            return true;
        }
    }
    else if (msg == WIN_MSG_ESCAPE)
    {
        *m_Target = m_Backup;
        Close();
        return true;
    }
    return CWinControl::ProcessMessage(msg, param2, param3);
}

// Toggles update the live filter immediately. Cancel restores the original values.
// Retail: 0x005636d0
intptr_t CServerFilterDialog::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (control == reinterpret_cast<uintptr_t>(m_OkButton))
        {
            ReadControls();
            Close();
            return 0;
        }
        if (control == reinterpret_cast<uintptr_t>(m_CancelButton))
        {
            *m_Target = m_Backup;
            Close();
            return 0;
        }
    }
    else if (msg == WIN_NOTIFY_TOGGLED)
    {
        // A toggle changed.
        ReadControls();
        return 0;
    }
    return CWinControl::SetProperty(msg, control, param3);
}

// Run frames until the dialog closes. Only a quit message returns false.
// Retail: 0x005637b0
bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter)
{
    CWin3D* const created =
        WinFactoryCreate(SERVER_FILTER_DIALOG_CLASS, SERVER_FILTER_DIALOG_CLASS, parent, filter);
    if (created == nullptr)
        return true;
    CServerFilterDialog* const dialog = static_cast<CServerFilterDialog*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    dialog->CaptureMouse();

    int exitCode = 0;
    while (Win3DFindByClassName(SERVER_FILTER_DIALOG_CLASS) != nullptr)
    {
        if (!PumpMessages(&exitCode))
            return false;
        // The frame time is measured anew each pass, so a slow frame before the dialog opened
        // does not speed up the game for as long as it is open.
        UpdateClientTiming();
        double const delta = GetClientFrameTimeCapped();
        Win3DUpdateAll(delta);
        CallClientStateUpdateSlot((float)delta);
    }
    return true;
}
