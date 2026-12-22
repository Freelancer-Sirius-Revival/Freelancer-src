// CPageServerSelect.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageServerSelect.

#include "PageServerSelect.h"

#include "NeuroNet/Chat/ChatInit.h"         // TEXT_STYLE_...
#include "Network/ConnectFlow.h"
#include "DACOM/DACOM.h"
#include "Common/Fonts/FontImp.h"
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/LoadingScreen.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "NeuroNet/Dialogs/NNPrompt.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/ServerFilterDialog.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Common/Graphics/OpenGL.h"
#include "Common/DecompExtended.h"
#include "Interface/WinFactory.h"
#include "MenuNavState.h"

#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include <algorithm>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    CPageServerSelect s_PageServerSelect;

    // [ServerList] version_filter_starts_on.
    bool s_VersionFilterStartsOn = false;
    bool s_FilterStartApplied = false;

    const DecompExtended::Key SERVER_LIST_KEYS[] = {
        DecompExtended::Bool("ServerList", "version_filter_starts_on", &s_VersionFilterStartsOn,
                           false, DecompExtended::SIDE_CLIENT,
                           "Initially show only servers matching "
                           "the client's version. Players can "
                           "change this in the filter dialog."),
    };

    DecompExtended::Registration s_ServerListKeysRegistration(SERVER_LIST_KEYS);

    constexpr unsigned NO_SELECTED_SERVER = 0xffffffffu;

    // 0xBBGGRR, for the version of a server that is not the one of the game.
    constexpr unsigned long OTHER_VERSION_COLOR = 0x1d1dbf;

    // m_SlideT goes from SLIDE_IN_START past 0 while the page moves in, stays at SLIDE_SETTLED, and
    // goes from 0 to SLIDE_OUT_HIDDEN while it moves out.
    constexpr double SLIDE_IN_START = -1.5;
    constexpr double SLIDE_IN_END = 1.0;
    constexpr double SLIDE_SETTLED = 2.0;
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_IN_MAX_FRAME_SECONDS = 0.5;
    constexpr double SLIDE_OUT_HIDDEN = -1.5;
    // The sound plays between these times.
    constexpr double SLIDE_IN_SWISH_FROM = -0.8;
    constexpr double SLIDE_IN_SWISH_TO = -0.1;
    char const SERVER_TABLE_KEY[] = "ServerTable"; // also the name of the widget

    unsigned const COLUMN_HEADER_IDS[SERVER_COLUMN_COUNT] = {
        IDS_COLUMN_NAME, IDS_COLUMN_IP_ADDRESS, IDS_COLUMN_VISITED, IDS_COLUMN_PING,
        IDS_COLUMN_PLAYERS, IDS_COLUMN_VERSION, IDS_COLUMN_LAN, IDS_COLUMN_OPTIONS};
    unsigned const COLUMN_HEADER_TIP_IDS[SERVER_COLUMN_COUNT] = {
        IDS_TIP_SERVER_NAME, IDS_TIP_SERVER_IP_ADDRESS, IDS_TIP_SERVER_VISITED, IDS_TIP_SERVER_PING,
        IDS_TIP_SERVER_PLAYERS, IDS_TIP_SERVER_VERSION, IDS_TIP_SERVER_ON_LAN,
        IDS_TIP_SERVER_OPTIONS};
    // Used when the registry has none.
    float const DEFAULT_COLUMN_EDGES[SERVER_COLUMN_COUNT] = {0.0f,         0.371596009f, 0.553894997f,
                                          0.664525986f, 0.756824017f, 0.875788987f,
                                          0.992121994f, 1.06441998f};

    // The compare functions return true when a comes before b.

    // Retail: 0x00565e50
    bool CompareNameAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return _wcsicoll(a->Name.c_str(), b->Name.c_str()) < 0;
    }

    // Retail: 0x00565db0
    bool CompareAddressAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)a->IpAddress < (unsigned)b->IpAddress;
    }

    // Servers with a login of this player come first, the latest login at the top, then the others
    // by name.
    // Retail: 0x00565dd0
    bool CompareKnownAsc(ServerInfo const* a, ServerInfo const* b)
    {
        bool const knownA = g_LoginMgr.IsKnownLogin(*a);
        bool const knownB = g_LoginMgr.IsKnownLogin(*b);
        if (knownA)
        {
            if (!knownB)
                return true;
            unsigned const timeA = g_LoginMgr.GetLoginTime(*a);
            unsigned const timeB = g_LoginMgr.GetLoginTime(*b);
            return timeA > timeB;
        }
        if (knownB)
            return false;
        return a->Name < b->Name;
    }

    // Unsigned, so that the pings -1 and -2 (not known, no answer) come last.
    // Retail: 0x00565e90
    bool ComparePingAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)a->Ping < (unsigned)b->Ping;
    }

    // Retail: 0x00565eb0
    bool ComparePlayersAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->PlayerCount != b->PlayerCount)
            return (unsigned)a->PlayerCount < (unsigned)b->PlayerCount;
        return (unsigned)a->MaxPlayers < (unsigned)b->MaxPlayers;
    }

    // Retail: 0x00565ee0
    bool CompareVersionAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return a->Version < b->Version;
    }

    // Retail: 0x00565f00
    bool CompareLanAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Lan)
        {
            if (!b->Lan)
                return true;
        }
        else if (b->Lan)
        {
            return false;
        }
        return std::less<ServerInfo const*>()(a, b);
    }

    // Servers with a password first, then those that allow PvP.
    // Retail: 0x00565f30
    bool CompareLockAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Password)
        {
            if (!b->Password)
                return true;
        }
        else if (b->Password)
        {
            return false;
        }
        if (a->AllowPvp)
        {
            if (!b->AllowPvp)
                return true;
        }
        else if (b->AllowPvp)
        {
            return false;
        }
        return std::less<ServerInfo const*>()(a, b);
    }

    // Retail: 0x00566030
    bool CompareNameDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return _wcsicoll(a->Name.c_str(), b->Name.c_str()) > 0;
    }

    // Retail: 0x00565fa0
    bool CompareAddressDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)b->IpAddress < (unsigned)a->IpAddress;
    }

    // Retail: 0x00565fc0
    bool CompareKnownDesc(ServerInfo const* a, ServerInfo const* b)
    {
        bool const knownA = g_LoginMgr.IsKnownLogin(*a);
        bool const knownB = g_LoginMgr.IsKnownLogin(*b);
        if (knownA)
        {
            if (!knownB)
                return false;
            unsigned const timeA = g_LoginMgr.GetLoginTime(*a);
            unsigned const timeB = g_LoginMgr.GetLoginTime(*b);
            return timeA < timeB;
        }
        if (knownB)
            return true;
        return a->Name > b->Name;
    }

    // Retail: 0x00566070
    bool ComparePingDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)b->Ping < (unsigned)a->Ping;
    }

    // Retail: 0x00566090
    bool ComparePlayersDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (b->PlayerCount != a->PlayerCount)
            return (unsigned)b->PlayerCount < (unsigned)a->PlayerCount;
        return (unsigned)b->MaxPlayers < (unsigned)a->MaxPlayers;
    }

    // Retail: 0x005660c0
    bool CompareVersionDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return b->Version < a->Version;
    }

    // Retail: 0x005660e0
    bool CompareLanDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Lan)
        {
            if (!b->Lan)
                return false;
        }
        else if (b->Lan)
        {
            return true;
        }
        return std::less<ServerInfo const*>()(b, a);
    }

    // Retail: 0x00566110
    bool CompareLockDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Password)
        {
            if (!b->Password)
                return false;
        }
        else if (b->Password)
        {
            return true;
        }
        if (a->AllowPvp)
        {
            if (!b->AllowPvp)
                return false;
        }
        else if (b->AllowPvp)
        {
            return true;
        }
        return std::less<ServerInfo const*>()(b, a);
    }

    ServerCompareFn const ASCENDING_COMPARE[SERVER_COLUMN_COUNT] = {
        CompareNameAsc,    CompareAddressAsc, CompareKnownAsc,  ComparePingAsc,
        ComparePlayersAsc, CompareVersionAsc, CompareLanAsc, CompareLockAsc};
    ServerCompareFn const DESCENDING_COMPARE[SERVER_COLUMN_COUNT] = {
        CompareNameDesc,    CompareAddressDesc, CompareKnownDesc,  ComparePingDesc,
        ComparePlayersDesc, CompareVersionDesc, CompareLanDesc, CompareLockDesc};
} // namespace

// Retail: 0x00571280
CPageServerSelect::CServerRowData::CServerRowData(ServerInfo const& source)
{
    Info = source;
}

// Retail: 0x005725e0
CPageServerSelect::CServerRowData::~CServerRowData()
{
}

// Retail: 0x0056d510
CPageServerSelect::CPageServerSelect()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , Result(MENU_STATE_NONE)
    , m_Connect(nullptr)
    , m_MainMenu(nullptr)
    , m_SetFilter(nullptr)
    , m_ServerTable(nullptr)
    , m_ServerScroll(nullptr)
    , m_ListServerStatus(nullptr)
    , m_ServerDetails(nullptr)
    , m_Refresh(nullptr)
    , m_Title(nullptr)
    , m_SubTitle(nullptr)
    , m_ServerInfoBox(nullptr)
    , m_ServerSelectBox(nullptr)
    , m_Legend(nullptr)
    , m_Version(nullptr)
    , m_InfoBoxHome{0.0f, 0.0f, 0.0f}
    , m_SelectBoxHome{0.0f, 0.0f, 0.0f}
    , m_SlideT(0.0)
    , m_Leaving(false)
    , m_LeaveDirection(SERVER_SELECT_LEAVE_NONE)
    , m_FirstVisible(0)
    , m_UpPip(nullptr)
    , m_DownPip(nullptr)
    , m_Locked(nullptr)
    , m_Skull(nullptr)
    , m_GrayLock(nullptr)
    , m_GraySkull(nullptr)
    , m_BlueLock(nullptr)
    , m_BlueSkull(nullptr)
    , m_ServerConnectImage(nullptr)
    , m_ServerNoConnectImage(nullptr)
    , m_ListRequested(false)
    , m_SortColumn(SERVER_COLUMN_KNOWN_LOGIN)
    , m_Ascending{true, true, true, true, true, true, true, true}
    , m_SelectedServerID(NO_SELECTED_SERVER)
    , m_ListStatus(IGunConnection::STATUS_DISCONNECTED)
{
}

// Retail: 0x005723b0
CPageServerSelect::~CPageServerSelect()
{
}

// Retail: 0x0056daa0
bool CPageServerSelect::SaveEdges()
{
    return m_Edges.SaveToKey(SERVER_TABLE_KEY);
}

// Retail: 0x0056d8f0
void CPageServerSelect::Destroy()
{
    UnregisterEvent(USER_CANCEL);
    if (m_ServerTable != nullptr)
    {
        m_ServerTable->GetEdges(&m_Edges);
        SaveEdges();
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_UpPip);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_DownPip);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_Locked);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_Skull);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_GrayLock);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_GraySkull);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_BlueLock);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_BlueSkull);
        m_Refresh->GetDeviceTRC()->DestroyImage(m_ServerConnectImage);
        m_Refresh->GetDeviceTRC()->DestroyImage(m_ServerNoConnectImage);
    }
    UIPage::CMasterWin::Destroy();

    if (m_Version != nullptr)
    {
        delete m_Version;
        m_Version = nullptr;
    }
    m_Connect = nullptr;
    m_MainMenu = nullptr;
    m_SetFilter = nullptr;
    m_ServerTable = nullptr;
    m_ServerScroll = nullptr;
    m_ServerDetails = nullptr;
    m_ListServerStatus = nullptr;
    m_Refresh = nullptr;
    m_Title = nullptr;
    m_ServerInfoBox = nullptr;
    m_ServerSelectBox = nullptr;
    m_SubTitle = nullptr;
    m_Legend = nullptr;
    MouseSetCursor("Arrow", true);
}

// Retail: 0x0056dbf0
bool CPageServerSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    if (!UIPage::CMasterWin::Create(newParent, nullptr))
        return false;

    m_ListRequested = false;
    m_ListStatus = IGunConnection::STATUS_DISCONNECTED;
    m_Filter.VersionMin = (unsigned)g_ClientGlobals.PackedVersion;
    m_Filter.VersionMax = (unsigned)g_ClientGlobals.PackedVersion;
    // The page is constructed before decomp_extended.ini is read, so the first Create applies
    // version_filter_starts_on.
    if (!s_FilterStartApplied)
    {
        m_Filter.FilterVersion = s_VersionFilterStartsOn;
        s_FilterStartApplied = true;
    }
    m_SelectedServerID = NO_SELECTED_SERVER;
    Result = MENU_STATE_NONE;

    m_Connect = static_cast<CUITextMsgButton*>(FindWidget("Connect"));
    m_MainMenu = static_cast<CUITextMsgButton*>(FindWidget("MainMenu"));
    m_SetFilter = static_cast<CUITextMsgButton*>(FindWidget("SetFilter"));
    m_ServerTable = static_cast<CUIFastTable*>(FindWidget(SERVER_TABLE_KEY));
    m_ServerScroll = static_cast<CUIScroll*>(FindWidget("ServerScroll"));
    m_ServerDetails = static_cast<CUIRichTextWin*>(FindWidget("ServerDetails"));
    m_ListServerStatus = static_cast<CUIRichTextWin*>(FindWidget("ListServerStatus"));
    m_Refresh = static_cast<CUITextMsgButton*>(FindWidget("Refresh"));
    m_Title = static_cast<CUIRichTextWin*>(FindWidget("Title"));
    m_ServerInfoBox = FindWidget("ServerInfoBox");
    m_ServerSelectBox = FindWidget("ServerSelectBox");
    m_SubTitle = static_cast<CUIRichTextWin*>(FindWidget("SubTitle"));
    m_Legend = static_cast<CUIRichTextWin*>(FindWidget("Legend"));

    CreateVersionText();

    RegisterEvent(USER_CANCEL);

    m_UpPip = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\uppip.bmp");
    m_DownPip = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\DownPip.bmp");
    m_Locked = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\Locked.bmp");
    m_Skull = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\Skull.bmp");
    m_GrayLock =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\GrayLocked.bmp");
    m_GraySkull =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\GraySkull.bmp");
    m_BlueLock =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\BlueLocked.bmp");
    m_BlueSkull =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\BlueSkull.bmp");
    m_ServerConnectImage =
        m_Refresh->GetDeviceTRC()->CreateImage("interface\\intro\\images\\MULTI_ServerConnect.bmp");
    m_ServerNoConnectImage = m_Refresh->GetDeviceTRC()->CreateImage(
        "interface\\intro\\images\\MULTI_ServerNoConnect.bmp");

    m_Connect->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_CONNECT_TO_SERVER;
    m_MainMenu->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_BACK_TO_MAIN_MENU;
    m_SetFilter->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_SET_FILTER_PARAMETERS;
    m_ServerDetails->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_SERVER_DESCRIPTION;
    m_ListServerStatus->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_GLOBAL_SERVER_STATUS;
    m_Refresh->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_REFRESH_SERVER_LIST;

    m_ServerTable->SetTipMode(TABLE_TIP_CELL);

    LoadIDs(m_TextYes, IDS_SERVER_SELECT_YES);
    LoadIDs(m_TextNo, IDS_SERVER_SELECT_NO);
    RdlClear(m_PingUnknown);
    {
        CTextNode const node(L"????", -1);
        RdlAppendClone(m_PingUnknown, node);
    }
    RdlClear(m_PingNone);
    {
        CTextNode const node(L"-", -1);
        RdlAppendClone(m_PingNone, node);
    }
    LoadIDs(m_DetailsHeader, IDS_SERVER_DESCRIPTION);
    LoadIDs(m_DetailsPassword, IDS_SERVER_REQUIRES_PASSWORD_CONNECT);
    LoadIDs(m_DetailsNoNewPlayers, IDS_ACCOUNT_CREATION_DISABLED_SERVER);
    LoadIDsCut(m_DetailsRestricted, IDS_OTHER_INFORMATION);
    LoadStyledIDs(m_SubTitleText, TEXT_STYLE_SCREEN_SUBTITLE, IDS_SELECT_A_SERVER);
    LoadStyledIDs(m_TitleText, TEXT_STYLE_SCREEN_TITLE, IDS_FREELANCER_SERVERS);
    LoadStyledIDs(m_StatusDisconnected, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_DISCONNECTED);
    LoadStyledIDs(m_StatusConnecting, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_CONNECTING);
    LoadStyledIDs(m_StatusConnected, TEXT_STYLE_BODY, IDS_MP_GLOBAL_SERVER_CONNECTED);
    LoadIDsCut(m_LegendSkullText, IDS_MP_LEGEND_PVP);
    LoadIDsCut(m_LegendLockText, IDS_MP_LEGEND_PASSWORD);
    LoadStyledIDs(m_SubTitleLan, TEXT_STYLE_PAGE_PROMPT, IDS_LAN_GAMES_ONLY);
    LoadStyledIDs(m_SubTitleInternet, TEXT_STYLE_PAGE_PROMPT, IDS_INTERNET_AND_LAN_GAMES);

    for (unsigned column = 0; column < SERVER_COLUMN_COUNT; ++column)
    {
        LoadIDs(m_ColumnHeaders[column], COLUMN_HEADER_IDS[column]);
        ToolTipHoverInfo* const tip = m_ServerTable->GetCellTip(0, column);
        if (tip != nullptr)
            tip->IDsAlt = COLUMN_HEADER_TIP_IDS[column];
    }

    ColorRGBA8 const chromeColor = g_HUDChromeColorRGBA;
    m_ServerTable->SetFrameColor(chromeColor);
    m_ServerTable->SetGrabDistance(0.00400000019f);
    m_ServerTable->SetResizable(false, true);
    m_ServerTable->SetLayoutFlag(true);
    m_ServerTable->SetHeaderRows(1);
    m_ServerTable->SetBorders(false, false, false, true);
    m_ServerTable->SetRowHighlights(false);
    m_ServerTable->SetCellMargins(2, 2);

    m_ServerScroll->SetArrowColors(chromeColor, chromeColor);
    m_ServerScroll->SetBarColors(chromeColor, chromeColor);
    m_ServerScroll->SetRange(
        0.0f, (float)(unsigned)(m_ServerTable->GetRowEdges().size() - 1));
    m_ServerScroll->SetPage(
        (float)(unsigned)(m_ServerTable->GetRowEdges().size() - 1));
    m_ServerScroll->SetStep(1.0f);
    m_ServerScroll->SetValue(0.0f);
    m_ServerScroll->HideAndDeactivate();
    m_ServerDetails->SetAutoScrollbar(true);

    RestoreTableEdges();

    // A page file can have another number of columns.
    if (m_ServerTable->GetColEdges().size() == SERVER_COLUMN_COUNT)
        FillHeaderRow();

    m_Title->ClearContent();
    m_Title->AppendJustify(TEXT_JUSTIFY_CENTER);
    m_Title->AppendReference(m_TitleText);
    m_SubTitle->ClearContent();
    m_SubTitle->AppendJustify(TEXT_JUSTIFY_LEFT);
    m_SubTitle->AppendReference(m_SubTitleText);
    m_SubTitle->AppendParagraph();
    m_SubTitle->AppendContent(g_InternetServerList ? m_SubTitleInternet : m_SubTitleLan);
    m_Refresh->SetInteractive(true);

    EmptyRowsFrom(1);
    RefreshDetailsText();

    m_ListServerStatus->SetAlignMode(RICH_ALIGN_MIDDLE);
    RefreshListStatus();

    m_Legend->ClearContent();
    m_Legend->AppendStyle(TEXT_STYLE_PAGE_BODY);
    m_Legend->AppendJustify(TEXT_JUSTIFY_CENTER);
    m_Legend->AppendImage(m_BlueLock);
    m_Legend->AppendReference(m_LegendLockText);
    {
        CTextNode const space(L" ", -1);
        m_Legend->AppendNode(space);
    }
    m_Legend->AppendImage(m_BlueSkull);
    m_Legend->AppendReference(m_LegendSkullText);

    m_SlideT = SLIDE_IN_START;
    m_Leaving = false;
    m_LeaveDirection = SERVER_SELECT_LEAVE_NONE;
    m_ServerTable->HideAndDeactivate();
    m_ServerScroll->HideAndDeactivate();
    m_Legend->HideAndDeactivate();
    m_ServerDetails->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_SubTitle->HideAndDeactivate();
    m_ListServerStatus->HideAndDeactivate();
    m_Connect->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_SetFilter->SetSkipUpload(true);
    m_Refresh->SetSkipUpload(true);
    m_InfoBoxHome = m_ServerInfoBox->Placement.translation;
    m_SelectBoxHome = m_ServerSelectBox->Placement.translation;
    return true;
}

void CPageServerSelect::CreateVersionText()
{
    m_Version = WinFactoryCreate("Version", "TextControl", this, nullptr);
    if (m_Version == nullptr)
        return;

    CNNTextControl* const versionText = static_cast<CNNTextControl*>(m_Version);
    IFont* const normalFont = FindMenuFontImp("Normal");
    if (normalFont == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: fonts.ini has no font Normal; the version is not shown\n",
                __FILE__, __LINE__);
        m_Version->HideAndDeactivate();
        return;
    }
    float const height =
        (float)(unsigned)normalFont->GetLineHeight() * 0.002f;
    Vector const position = {0.319999993f, -0.349999994f, -1.0f};
    versionText->Init("Normal", &position, nullptr, 0.25f, height, 1.0f,
                      NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    wchar_t format[0x100];
    GetIDsStringWWithRawFallback((unsigned)g_VersionFormatIds, format, _countof(format));
    unsigned const versionWord = HIWORD((unsigned)g_ClientGlobals.PackedVersion);
    wchar_t text[0x100];
    swprintf(text, _countof(text), format, HIBYTE(versionWord), LOBYTE(versionWord));
    versionText->SetText(text);
    m_Version->HideAndDeactivate();
}

void CPageServerSelect::RestoreTableEdges()
{
    if (!m_Edges.LoadFromKey(SERVER_TABLE_KEY))
    {
        m_ServerTable->GetEdges(&m_Edges);
        size_t const count = std::min<size_t>(m_Edges.Cols.size(), SERVER_COLUMN_COUNT);
        std::copy_n(DEFAULT_COLUMN_EDGES, count, m_Edges.Cols.begin());
    }
    m_ServerTable->SetEdges(&m_Edges);
}

void CPageServerSelect::FillHeaderRow()
{
    for (unsigned column = 0; column < SERVER_COLUMN_COUNT; ++column)
        SetCell(0, column, &m_ColumnHeaders[column], false, false);
    m_ServerTable->GetRow(0)->Hoverable = false;
}

// Retail: 0x0056f180
void CPageServerSelect::SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                               bool versionMatch, bool selected)
{
    UIFastTableCell* cell = nullptr;
    if (!m_ServerTable->GetCell(row, column, &cell))
        return;
    RdlClear(cell->Source);

    bool sortArrow = false;
    if (row == 0)
    {
        if (column == m_SortColumn)
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER_SORTED);
            RdlAppendClone(cell->Source, style);
            sortArrow = true;
        }
        else
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER);
            RdlAppendClone(cell->Source, style);
        }
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->Source, justify);
    }
    else
    {
        unsigned short const styleID =
            selected ? TEXT_STYLE_ROW_SELECTED
                     : (!versionMatch ? TEXT_STYLE_DISABLED : TEXT_STYLE_ROW);
        {
            CStyleNode const style(styleID);
            RdlAppendClone(cell->Source, style);
        }
        CJustifyNode const justify(column == SERVER_COLUMN_NAME ? TEXT_JUSTIFY_LEFT : TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->Source, justify);
    }

    RdlAppendCopy(cell->Source, *content);

    if (sortArrow)
    {
        CImageNode const arrow(m_Ascending[column] ? m_DownPip : m_UpPip);
        RdlAppendClone(cell->Source, arrow);
    }
    m_ServerTable->InvalidateCell(row, column);
}

// Retail: 0x0056f610
void CPageServerSelect::RefreshDetailsText()
{
    m_ServerDetails->ClearContent();
    m_ServerDetails->AppendStyle(TEXT_STYLE_LIST);
    m_ServerDetails->AppendReference(m_DetailsHeader);
    m_ServerDetails->AppendParagraph();
}

// Retail: 0x0056fc90
void CPageServerSelect::RefreshListStatus()
{
    m_Refresh->SetInteractive(true);
    m_ListServerStatus->ClearContent();
    m_ListServerStatus->AppendJustify(TEXT_JUSTIFY_RIGHT);
    if (m_ListStatus == IGunConnection::STATUS_CONNECTING || m_ListStatus == IGunConnection::STATUS_FAILED)
    {
        m_ListServerStatus->AppendReference(m_StatusConnecting);
    }
    else if (m_ListStatus == IGunConnection::STATUS_CONNECTED)
    {
        m_ListServerStatus->AppendReference(m_StatusConnected);
    }
    else
    {
        m_ListServerStatus->AppendReference(m_StatusDisconnected);
    }
}

// Retail: 0x0056fdf0
void CPageServerSelect::RebuildTable()
{
    ServerCompareFn compare = nullptr;
    if (m_SortColumn < SERVER_COLUMN_COUNT)
        compare = m_Ascending[m_SortColumn] ? ASCENDING_COMPARE[m_SortColumn]
                                              : DESCENDING_COMPARE[m_SortColumn];
    std::vector<ServerInfo*> servers;
    g_LoginMgr.GetFilteredServers(servers, compare, &m_Filter);
    m_ServerTable->ClearSelection();

    int const serverCount = (int)servers.size();
    int const rowCount = (int)m_ServerTable->GetRowEdges().size();
    m_ServerScroll->SetRange(0.0f, (float)serverCount);
    int const visibleRows = rowCount - 1;
    m_ServerScroll->SetPage((float)visibleRows);
    m_ServerScroll->SetStep(1.0f);
    m_FirstVisible = (int)m_ServerScroll->GetValue();
    if (serverCount > visibleRows && !m_Leaving)
        m_ServerScroll->ShowAndActivate();
    else
        m_ServerScroll->HideAndDeactivate();

    int row = 1;
    for (int index = m_FirstVisible; index < serverCount; ++index, ++row)
    {
        if (row >= rowCount)
            return;
        FillRow((unsigned)row, servers[(size_t)index]);
        if (servers[(size_t)index]->ID == m_SelectedServerID)
            m_ServerTable->SelectRow((unsigned)row);
    }

    EmptyRowsFrom(row);
}

// Retail: 0x00570040
void CPageServerSelect::FillRow(unsigned row, ServerInfo const* server)
{
    // The game cannot connect to a server of another version, but it shows the details.
    bool const versionMatch =
        server->Version == (unsigned)g_ClientGlobals.PackedVersion;
    bool const selected = server->ID == m_SelectedServerID;

    {
        RenderDisplayList text;
        CTextNode const node(server->Address.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, SERVER_COLUMN_ADDRESS, &text, versionMatch, selected);
    }

    {
        int const ping = server->Ping;
        if (ping == SERVER_PING_PENDING || ping == SERVER_PING_NO_ANSWER)
        {
            RenderDisplayList text;
            CRDLRefNode const ref(ping == SERVER_PING_PENDING ? m_PingUnknown : m_PingNone);
            RdlAppendClone(text, ref);
            SetCell(row, SERVER_COLUMN_PING, &text, versionMatch, selected);
        }
        else
        {
            std::wstringstream stream;
            stream << (unsigned)ping << std::ends;
            std::wstring const pingText = stream.str();
            RenderDisplayList text;
            CTextNode const node(pingText.c_str(), -1);
            RdlAppendClone(text, node);
            SetCell(row, SERVER_COLUMN_PING, &text, versionMatch, selected);
        }
    }

    SetCell(row, SERVER_COLUMN_KNOWN_LOGIN, g_LoginMgr.IsKnownLogin(*server) ? &m_TextYes : &m_TextNo, versionMatch,
            selected);

    {
        RenderDisplayList text;
        CTextNode const node(server->Name.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, SERVER_COLUMN_NAME, &text, versionMatch, selected);
    }

    {
        std::wstringstream stream;
        stream << (unsigned)server->PlayerCount << L"/"
               << (unsigned)server->MaxPlayers << std::ends;
        std::wstring const playersText = stream.str();
        RenderDisplayList text;
        CTextNode const node(playersText.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, SERVER_COLUMN_PLAYERS, &text, versionMatch, selected);
    }

    {
        std::wstringstream stream;
        stream << (unsigned long)((server->Version >> 24) & 0xff) << L"."
               << (unsigned long)((server->Version >> 16) & 0xff) << std::ends;
        RenderDisplayList text;
        if (server->Version != (unsigned)g_ClientGlobals.PackedVersion)
        {
            TextRenderAttributes const attrs = PackTextAttributes(0, 0, 0, 0, OTHER_VERSION_COLOR);
            CTRANode const tra(attrs, TEXT_ATTR_COLOR_MASK, 0);
            RdlAppendClone(text, tra);
        }
        std::wstring const versionText = stream.str();
        CTextNode const node(versionText.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, SERVER_COLUMN_VERSION, &text, versionMatch, selected);
    }

    SetCell(row, SERVER_COLUMN_LAN, server->Lan ? &m_TextYes : &m_TextNo, versionMatch, selected);

    {
        RenderDisplayList icons;
        if (server->Password)
        {
            CImageNode const image(selected ? m_Locked : (versionMatch ? m_BlueLock : m_GrayLock));
            RdlAppendClone(icons, image);
        }
        if (server->AllowPvp)
        {
            CImageNode const image(selected ? m_Skull : (versionMatch ? m_BlueSkull : m_GraySkull));
            RdlAppendClone(icons, image);
        }
        SetCell(row, SERVER_COLUMN_FLAGS, &icons, versionMatch, selected);
    }

    // The payload now holds the only reference.
    UIFastTableRow* const rowRecord = m_ServerTable->GetRow(row);
    rowRecord->Selectable = true;
    rowRecord->Hoverable = true;
    CServerRowData* const data = new CServerRowData(*server);
    rowRecord->Payload.Assign(data);
    data->Release();
}

// Retail: 0x005714d0
bool CPageServerSelect::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    unsigned const tableID = (unsigned)reinterpret_cast<uintptr_t>(m_ServerTable);
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        if (param2 == SERVER_CMD_MAIN_MENU)
        {
            BeginLeave();
            m_LeaveDirection = SERVER_SELECT_LEAVE_BACK;
            return false;
        }
        if (param2 == SERVER_CMD_SET_FILTER)
        {
            // False after a WM_QUIT.
            SetToolTipsEnabled(false);
            if (!ServerFilterDialogRun(this, &m_Filter))
                exit(0);
            // The page can be destroyed while the dialog runs.
            if (m_ServerTable == nullptr)
                return false;
            SetToolTipsEnabled(true);
            RebuildTable();
            return false;
        }
        if (param2 == SERVER_CMD_REFRESH)
        {
            // Not while a request for the list is running.
            if (g_LoginMgr.GetServerListPage() != 0)
                return false;
            EmptyRowsFrom(1);
            RefreshDetailsText();
            m_ServerDetails->SetScrollOrigin(0, 0);
            g_LoginMgr.ResetServerLists();
            g_LoginMgr.RequestServerList();
            return false;
        }
        if (param2 != SERVER_CMD_CONNECT)
            return false;

        ConnectToSelectedServer();
        return true;
    }

    if (msg == WIN_MSG_PRESS)
    {
        // A click on a column header sorts by the column, or changes the direction.
        if (param2 != tableID || (param3 & CUIFastTable::PRESS_ROW_MASK) != 0)
            return false;
        unsigned const column = param3 & CUIFastTable::PRESS_COLUMN_MASK;
        if (column >= SERVER_COLUMN_COUNT)
            return false;
        if (column == m_SortColumn)
            m_Ascending[m_SortColumn] = !m_Ascending[m_SortColumn];
        else
            m_SortColumn = column;
        FillHeaderRow();
        RebuildTable();
        return true;
    }

    if (msg == WIN_MSG_SELECTION_CHANGED)
    {
        if (param2 != tableID)
            return false;
        ShowSelectedRow();
        return true;
    }

    if (msg == WIN_MSG_DOUBLE_CLICK)
    {
        if (param2 != tableID)
            return false;
        ConnectToSelectedServer();
        return true;
    }

    if (msg == WIN_MSG_ESCAPE)
    {
        Result = MENU_STATE_MAIN_MENU;
        MouseSetCursor("Arrow", true);
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        RebuildTable();
        return true;
    }
    return false;
}

// Draws the old and the new row again.
void CPageServerSelect::ShowSelectedRow()
{
    RefreshDetailsText();
    unsigned const previousID = m_SelectedServerID;
    m_SelectedServerID = NO_SELECTED_SERVER;
    unsigned selectedRow = 0;
    if (!m_ServerTable->GetSelectedRow(&selectedRow))
        return;
    CServerRowData* const data =
        static_cast<CServerRowData*>(m_ServerTable->GetRow(selectedRow)->Payload.Object);
    if (data == nullptr)
        return;
    ShowServerDetails(&data->Info, data->Info.ID != previousID);
    m_SelectedServerID = data->Info.ID;
    FillRow(selectedRow, &data->Info);
    for (unsigned row = 1; row < m_ServerTable->GetRowEdges().size(); ++row)
    {
        CServerRowData* const other =
            static_cast<CServerRowData*>(m_ServerTable->GetRow(row)->Payload.Object);
        if (other != nullptr && other->Info.ID == previousID)
        {
            FillRow(row, &other->Info);
            return;
        }
    }
}

void CPageServerSelect::ConnectToSelectedServer()
{
    ServerInfo const* const server = GetSelectedServer();
    if (server == nullptr)
        return;
    if (!ConnectToServer(server))
        return;
    BeginLeave();
    m_LeaveDirection = SERVER_SELECT_LEAVE_CONNECT;
}

ServerInfo const* CPageServerSelect::GetSelectedServer()
{
    unsigned selectedRow = 0;
    if (m_ServerTable->GetSelectedRow(&selectedRow))
    {
        CServerRowData* const data =
            static_cast<CServerRowData*>(m_ServerTable->GetRow(selectedRow)->Payload.Object);
        if (data == nullptr)
            return nullptr;
        return &data->Info;
    }
    if (m_SelectedServerID == NO_SELECTED_SERVER)
        return nullptr;
    return g_LoginMgr.FindServer(m_SelectedServerID);
}

// Retail: 0x00571b50
void CPageServerSelect::ClearRow(unsigned row)
{
    for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
        m_ServerTable->ClearCell(row, column);
    UIFastTableRow* const rowRecord = m_ServerTable->GetRow(row);
    if (rowRecord != nullptr && rowRecord->Payload.Object != nullptr)
        rowRecord->Payload.Reset();
}

void CPageServerSelect::EmptyRowsFrom(int firstRow)
{
    int const rowCount = (int)m_ServerTable->GetRowEdges().size();
    for (int row = firstRow; row < rowCount; ++row)
    {
        ClearRow((unsigned)row);
        m_ServerTable->GetRow((unsigned)row)->Selectable = false;
        m_ServerTable->GetRow((unsigned)row)->Hoverable = false;
    }
}

// Retail: 0x00571bd0
void CPageServerSelect::ShowServerDetails(ServerInfo const* server, bool newServer)
{
    m_ServerDetails->ClearContent();
    if (newServer)
    {
        int scrollX = 0;
        int scrollY = 0;
        m_ServerDetails->GetScrollOrigin(&scrollX, &scrollY);
        m_ServerDetails->SetScrollOrigin(scrollX, 0);
    }

    m_ServerDetails->AppendStyle(TEXT_STYLE_LIST);
    m_ServerDetails->AppendReference(m_DetailsHeader);
    m_ServerDetails->AppendParagraph();
    m_ServerDetails->AppendStyle(TEXT_STYLE_PAGE_BODY);
    RenderDisplayList description;
    AppendTextAsRdl(server->Description.c_str(), (unsigned)server->Description.size(),
                    description, false);
    m_ServerDetails->AppendContent(description);
    m_ServerDetails->AppendParagraph();

    if (server->AllowNewPlayers && !server->Password)
        return;
    m_ServerDetails->AppendStyle(TEXT_STYLE_LIST);
    m_ServerDetails->AppendReference(m_DetailsRestricted);
    m_ServerDetails->AppendParagraph();
    m_ServerDetails->AppendStyle(TEXT_STYLE_PAGE_BODY);
    if (!server->AllowNewPlayers)
    {
        m_ServerDetails->AppendReference(m_DetailsNoNewPlayers);
        m_ServerDetails->AppendParagraph();
    }
    if (!server->Password)
        return;

    m_ServerDetails->AppendReference(m_DetailsPassword);
    m_ServerDetails->AppendParagraph();
}

// Retail: 0x00571f50
void CPageServerSelect::SetToolTipsEnabled(bool enabled)
{
    m_ServerTable->SetToolTipEnabled(enabled);
    m_Connect->SetToolTipEnabled(enabled);
    m_MainMenu->SetToolTipEnabled(enabled);
    m_SetFilter->SetToolTipEnabled(enabled);
    m_ServerDetails->SetToolTipEnabled(enabled);
    m_Legend->SetToolTipEnabled(false);
    m_Refresh->SetToolTipEnabled(enabled);
    m_ListServerStatus->SetToolTipEnabled(enabled);
}

// Retail: 0x00571fc0
void CPageServerSelect::BeginLeave()
{
    m_Leaving = true;
    m_SlideT = 0.0;
    m_ServerTable->HideAndDeactivate();
    m_ServerScroll->HideAndDeactivate();
    m_Legend->HideAndDeactivate();
    m_ServerDetails->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_SubTitle->HideAndDeactivate();
    m_ListServerStatus->HideAndDeactivate();
    m_Version->HideAndDeactivate();
    m_Connect->SetInteractive(false);
    m_MainMenu->SetInteractive(false);
    m_SetFilter->SetInteractive(false);
    m_Refresh->SetInteractive(false);
    m_Connect->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_SetFilter->SetSkipUpload(true);
    m_Refresh->SetSkipUpload(true);
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    SetToolTipsEnabled(false);
}

// Retail: 0x00572100
bool CPageServerSelect::ConnectToServer(ServerInfo const* server)
{
    if (server->Version != (unsigned)g_ClientGlobals.PackedVersion)
        return false;

    if (!g_LoginMgr.SetCurrentServer(*server))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
              "Internal error: invalid server data.\n");
        return false;
    }

    std::wstring password(L"");
    if (server->Password && !CNNPrompt::RunTextEntry(IDS_MP_PASSWORD_PROMPT, &password, false, IDS_TIP_ACCEPT_PASSWORD))
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
              "Password cancelled.\n");
        return false;
    }

    g_LoginMgr.SetServerPassword(password);
    if (::ConnectToServer(g_Display.INIPath.CStr()))
        return true;
    g_LoginMgr.CreateGun();
    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
          "Failed to connect to the server.\n");
    return false;
}

// Retail: 0x0056f6e0
void CPageServerSelect::Update()
{
    if (!m_ListRequested)
        m_ListRequested = g_LoginMgr.RequestServerList();

    if ((!(m_SlideT <= SLIDE_IN_END) || m_Leaving) && (!m_Leaving || m_LeaveDirection == SERVER_SELECT_LEAVE_NONE))
    {
        UpdateServerList();
    }

    if (m_SlideT <= SLIDE_IN_END && !m_Leaving)
    {
        SlideIn();
    }

    if (m_Leaving && m_LeaveDirection != SERVER_SELECT_LEAVE_NONE)
    {
        SlideOut();
    }

    CWin3D::Update();
}

void CPageServerSelect::UpdateServerList()
{
    if (g_LoginMgr.PumpServerList())
        RebuildTable();
    IGunConnection::ConnectStatus const status = g_LoginMgr.GetGunStatus();
    if (status != m_ListStatus)
    {
        m_ListStatus = status;
        RefreshListStatus();
    }
    unsigned selectedRow = 0;
    ServerInfo const* const selectedServer = GetSelectedServer();
    bool const otherVersion =
        selectedServer != nullptr &&
        selectedServer->Version != (unsigned)g_ClientGlobals.PackedVersion;
    if ((!m_ServerTable->GetSelectedRow(&selectedRow) && m_SelectedServerID == NO_SELECTED_SERVER) ||
        otherVersion)
    {
        m_Connect->Flags &= ~WIN3D_ACTIVE;
        m_Connect->SetInteractive(false);
    }
    else
    {
        m_Connect->Flags |= WIN3D_ACTIVE;
        m_Connect->SetInteractive(true);
    }
}

void CPageServerSelect::SlideIn()
{
    double dt = GetClientFrameTimeCapped();
    if (dt > SLIDE_IN_MAX_FRAME_SECONDS)
        dt = SLIDE_IN_MAX_FRAME_SECONDS;
    m_SlideT = dt * SLIDE_SPEED + m_SlideT;

    if (m_SlideT <= 0.0)
    {
        PlaceSlidingControls();
    }
    else
    {
        Vector zeroOffset = {0.0f, 0.0f, 0.0f};
        m_MainMenu->SetOwnOffset(zeroOffset);
        m_SetFilter->SetOwnOffset(zeroOffset);
        m_Connect->SetOwnOffset(zeroOffset);
        m_Refresh->SetOwnOffset(zeroOffset);
        m_ServerInfoBox->SetPosition(&m_InfoBoxHome);
        m_ServerSelectBox->SetPosition(&m_SelectBoxHome);
        m_ServerTable->ShowAndActivate();
        m_Legend->ShowAndActivate();
        m_ServerDetails->ShowAndActivate();
        m_Title->ShowAndActivate();
        m_SubTitle->ShowAndActivate();
        m_ListServerStatus->ShowAndActivate();
        m_Version->ShowAndActivate();
        m_Connect->SetSkipUpload(false);
        m_MainMenu->SetSkipUpload(false);
        m_SetFilter->SetSkipUpload(false);
        m_Refresh->SetSkipUpload(false);
        SetToolTipsEnabled(true);
        m_SlideT = SLIDE_SETTLED;
    }

    if (m_SlideT > SLIDE_IN_SWISH_FROM && m_SlideT < SLIDE_IN_SWISH_TO)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
}

void CPageServerSelect::SlideOut()
{
    m_SlideT = m_SlideT - GetClientFrameTimeCapped() * SLIDE_SPEED;
    PlaceSlidingControls();

    if (!(m_SlideT <= SLIDE_OUT_HIDDEN))
        return;

    m_MainMenu->HideAndDeactivate();
    m_SetFilter->HideAndDeactivate();
    m_Connect->HideAndDeactivate();
    m_Refresh->HideAndDeactivate();
    m_ServerInfoBox->HideAndDeactivate();
    m_ServerSelectBox->HideAndDeactivate();
    m_Version->HideAndDeactivate();
    if (m_LeaveDirection == SERVER_SELECT_LEAVE_CONNECT)
    {
        Result = MENU_STATE_LOGIN;
        LoadingScreenStart();
    }
    else if (m_LeaveDirection == SERVER_SELECT_LEAVE_BACK)
    {
        Result = MENU_STATE_MAIN_MENU;
    }
    m_Leaving = false;
}

void CPageServerSelect::PlaceSlidingControls()
{
    Vector right = {(float)m_SlideT, 0.0f, 0.0f};
    Vector left = {(float)(-m_SlideT), 0.0f, 0.0f};
    m_MainMenu->SetOwnOffset(right);
    m_SetFilter->SetOwnOffset(right);
    m_Connect->SetOwnOffset(left);
    m_Refresh->SetOwnOffset(left);
    Vector const infoBox = m_InfoBoxHome + left;
    m_ServerInfoBox->SetPosition(&infoBox);
    Vector const selectBox = m_SelectBoxHome + right;
    m_ServerSelectBox->SetPosition(&selectBox);
}

// Retail: 0x00572330
bool CPageServerSelect::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    if (!m_Leaving)
    {
        Result = MENU_STATE_MAIN_MENU;
        MouseSetCursor("Arrow", true);
    }
    return true;
}

CPageServerSelect& GetPageServerSelect()
{
    return s_PageServerSelect;
}
