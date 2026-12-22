// CServerFilterDialog.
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

namespace
{
    float const FILTER_LABEL_X = -0.2f + 0.03f;

    float const FILTER_DATA_X = 0.28f + FILTER_LABEL_X + 0.03f;

    constexpr float FILTER_ROW_HEIGHT = 0.0299999993f;

    // In the order of ServerFilterRow.
    ServerFilterRowDesc const SERVER_FILTER_ROWS[SERVER_FILTER_ROW_COUNT] = {
        {0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, 0.119999997f, true, IDS_FILTER_PING,
         IDS_TIP_FILTER_PING},
        {0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, false, IDS_FILTER_KNOWN,
         IDS_TIP_FILTER_KNOWN},
        {0.0f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, false, IDS_FILTER_VERSION,
         IDS_TIP_FILTER_VERSION},
        {-0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, false, IDS_FILTER_PASSWORD,
         IDS_TIP_FILTER_PASSWORD},
        {-0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, false, IDS_FILTER_LAN,
         IDS_TIP_FILTER_LAN},
    };

    // The number in the names of the controls. It is never reset, so that each name is unique.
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
}

// Retail: 0x00562a60
void ServerFilterDialogRow::Build(CWinControl* dialog, ServerFilterRowDesc const& desc)
{
    char name[0x2000];
    Vector const* const dialogOffset = &dialog->Offset;

    Vector const checkOffset = {desc.x, desc.y, desc.z};
    Vector const checkHalfExtents = {0.0120000001f, 0.0120000001f, 0.0f};
    _snprintf(name, sizeof(name), "FilterCheck%d", s_ServerFilterRowCounter);
    Check = dialog->CreateToggleButtonControl(BUTTON_FLAGS_NONE, name, CHECK_MESH, CHECK_ALT_MESH,
                                              CHECK_SOUND, nullptr, &checkOffset, nullptr,
                                              &checkHalfExtents, desc.ToolTipIDs, desc.ToolTipIDs);
    Check->SetGlow(true);

    _snprintf(name, sizeof(name), "FilterLabel%d", s_ServerFilterRowCounter);
    Label = static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", dialog, nullptr));
    {
        RenderDisplayList text;
        LoadIDsIntoRdl(desc.LabelIDs, text);
        Label->ClearContent();
        Label->AppendStyle(TEXT_STYLE_PAGE_LABEL);
        Label->AppendContent(text);
    }

    float const middleY = desc.y + FILTER_ROW_HEIGHT * 0.5f;
    Vector const labelOffset = *dialogOffset + Vector{desc.LabelX, middleY, desc.z};
    Label->SetAttachOffset(&labelOffset);

    Label->SetNormSize(desc.Editable ? 0.280000001f : 0.379999995f, FILTER_ROW_HEIGHT);

    Label->GetToolTipHoverInfo()->IDsAlt = desc.ToolTipIDs;
    Label->SetToolTipEnabled(true);
    Label->SetAlignMode(RICH_ALIGN_MIDDLE);

    if (!desc.Editable)
    {
        Edit = nullptr;
    }
    else
    {
        _snprintf(name, sizeof(name), "FilterData%d", s_ServerFilterRowCounter);
        Edit = static_cast<CRichTextEditWin*>(
            WinFactoryCreate(name, "RichTextEditWin", dialog, nullptr));
        Vector const dataOffset = *dialogOffset + Vector{desc.DataX, middleY, desc.z};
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

// The first state of a toggle means checked. FilterAllowNewPlayers is not in the dialog.
// Retail: 0x00562fd0
void CServerFilterDialog::ReadControls()
{
    if (m_Target == nullptr)
        return;
    m_Target->FilterPing = !m_Rows[SERVER_FILTER_PING].Check->IsInSecondState();
    m_Target->FilterKnown = !m_Rows[SERVER_FILTER_KNOWN].Check->IsInSecondState();
    m_Target->FilterVersion = !m_Rows[SERVER_FILTER_VERSION].Check->IsInSecondState();
    m_Target->FilterPassword = !m_Rows[SERVER_FILTER_PASSWORD].Check->IsInSecondState();
    m_Target->FilterLan = !m_Rows[SERVER_FILTER_LAN].Check->IsInSecondState();

    wchar_t text[0x10];
    m_Rows[SERVER_FILTER_PING].Edit->GetText(text, _countof(text));
    m_Target->PingMax = (unsigned)MsvcrtWtoi(text);
    m_Target->PingMin = 0;
}

// Retail: 0x005630f0
void CServerFilterDialog::WriteControls()
{
    if (m_Target == nullptr)
        return;
    m_Rows[SERVER_FILTER_PING].Check->SetSecondState(!m_Target->FilterPing);
    m_Rows[SERVER_FILTER_KNOWN].Check->SetSecondState(!m_Target->FilterKnown);
    m_Rows[SERVER_FILTER_VERSION].Check->SetSecondState(!m_Target->FilterVersion);
    m_Rows[SERVER_FILTER_PASSWORD].Check->SetSecondState(!m_Target->FilterPassword);
    m_Rows[SERVER_FILTER_LAN].Check->SetSecondState(!m_Target->FilterLan);

    wchar_t text[0x10];
    _ultow(m_Target->PingMax, text, 10);
    m_Rows[SERVER_FILTER_PING].Edit->SetText(text, nullptr);
}

// Deletes this object.
void CServerFilterDialog::Close()
{
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x005631c0
bool CServerFilterDialog::Create(CWin3D* newParent, void* data)
{
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    Offset.z = -1.0f;
    SetMesh(BACK_PLANE_MESH, nullptr);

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
        LoadIDsIntoRdl(IDS_SELECT_FILTER_OPTIONS, text);
        m_Title->ClearContent();
        m_Title->AppendStyle(TEXT_STYLE_BODY);
        m_Title->AppendStyle(TEXT_STYLE_SCREEN_TITLE);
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
    // A click on an edit box or its label moves the focus there.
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
    // On the release of the key.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 || key != VK_ESCAPE)
        return false;
    *m_Target = m_Backup;
    Close();
    return true;
}

// Enter applies the filter, and the dialog stays open.
// Retail: 0x00563630
bool CServerFilterDialog::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    if (msg == WIN_MSG_ENTER)
    {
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
        ReadControls();
        return 0;
    }
    return CWinControl::SetProperty(msg, control, param3);
}

// Retail: 0x005637b0
bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter)
{
    CWin3D* const created =
        WinFactoryCreate(SERVER_FILTER_DIALOG_CLASS, SERVER_FILTER_DIALOG_CLASS, parent, filter);
    if (created == nullptr)
        return true;
    CServerFilterDialog* const dialog = static_cast<CServerFilterDialog*>(created);
    dialog->CaptureMouse();

    int exitCode = 0;
    while (Win3DFindByClassName(SERVER_FILTER_DIALOG_CLASS) != nullptr)
    {
        if (!PumpMessages(&exitCode))
            return false;
        // Measured in each frame, because one slow frame would otherwise speed up the game until
        // the dialog closes.
        UpdateClientTiming();
        double const delta = GetClientFrameTimeCapped();
        Win3DUpdateAll(delta);
        CallClientStateUpdateSlot((float)delta);
    }
    return true;
}
