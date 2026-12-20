// CPageServerSelect: the multiplayer server browser (filtered, sortable table of the login
// manager's servers). Declared in PageServerSelect.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageServerSelect.

#include "PageServerSelect.h"

#include "NeuroNet/Chat/ChatInit.h"         // TEXT_STYLE_* (the text style ids)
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
#include "Core/RegKeyStack.h"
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
#include <functional>
#include <sstream>
#include <string>
#include <vector>

// Helpers local to this file.
namespace
{
    CPageServerSelect s_PageServerSelect;

    // Whether the server list starts with its version filter on ([ServerList]
    // version_filter_starts_on), and whether the first Create has applied it.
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

    // The colour of a version cell that is not the client's version (0xBBGGRR).
    constexpr unsigned long OTHER_VERSION_COLOR = 0x1d1dbf;

    // The slide of the buttons and the two boxes: m_SlideT runs from SLIDE_IN_START up past
    // SLIDE_IN_END at SLIDE_SPEED per second (frame time capped at SLIDE_IN_MAX_FRAME_SECONDS),
    // is parked at SLIDE_SETTLED once in place, and on leaving runs from 0 down to
    // SLIDE_OUT_HIDDEN.
    constexpr double SLIDE_IN_START = -1.5;
    constexpr double SLIDE_IN_END = 1.0;
    constexpr double SLIDE_SETTLED = 2.0;
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_IN_MAX_FRAME_SECONDS = 0.5;
    constexpr double SLIDE_OUT_HIDDEN = -1.5;
    // The slide-in times between which each frame plays the swish sound.
    constexpr double SLIDE_IN_SWISH_FROM = -0.8;
    constexpr double SLIDE_IN_SWISH_TO = -0.1;
    char const SERVER_TABLE_KEY[] = "ServerTable"; // also the widget name

    // The column captions.
    unsigned const COLUMN_HEADER_IDS[SERVER_COLUMN_COUNT] = {0x747, 0x745, 0x746, 0x748,
                                          0x749, 0x74a, 0x74b, 0x74c};
    // The header cells' tool tips.
    unsigned const COLUMN_HEADER_TIP_IDS[SERVER_COLUMN_COUNT] = {0xac0, 0xabe, 0xabf, 0xac1,
                                             0xac2, 0xac3, 0xac4, 0xac5};
    // The column edges Create writes when the registry has none.
    float const DEFAULT_COLUMN_EDGES[SERVER_COLUMN_COUNT] = {0.0f,         0.371596009f, 0.553894997f,
                                          0.664525986f, 0.756824017f, 0.875788987f,
                                          0.992121994f, 1.06441998f};

    // -----------------------------------------------------------------------------------------
    // The sixteen column comparators ("a before b"). CLoginMgr::GetFilteredServers sorts
    // with one of them. Unsigned compares throughout.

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

    // Known logins first, most recent first among known logins.
    // Unknown servers sort by name.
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

    // Unsigned comparison places pings -1 and -2 last.
    // Retail: 0x00565e90
    bool ComparePingAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)a->Ping < (unsigned)b->Ping;
    }

    // Compare current player counts first and limits on a tie.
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

    // LAN first; ties fall back to the pointers.
    // Retail: 0x00565f00
    bool CompareLanAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Lan != 0)
        {
            if (b->Lan == 0)
                return true;
        }
        else if (b->Lan != 0)
        {
            return false;
        }
        return std::less<ServerInfo const*>()(a, b);
    }

    // Compare password status, then PvP, then the pointers.
    // Retail: 0x00565f30
    bool CompareLockAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Password != 0)
        {
            if (b->Password == 0)
                return true;
        }
        else if (b->Password != 0)
        {
            return false;
        }
        if (a->AllowPvp != 0)
        {
            if (b->AllowPvp == 0)
                return true;
        }
        else if (b->AllowPvp != 0)
        {
            return false;
        }
        return std::less<ServerInfo const*>()(a, b);
    }

    // The descending comparators mirror the ascending ones.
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
        if (a->Lan != 0)
        {
            if (b->Lan == 0)
                return false;
        }
        else if (b->Lan != 0)
        {
            return true;
        }
        return std::less<ServerInfo const*>()(b, a);
    }

    // Retail: 0x00566110
    bool CompareLockDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->Password != 0)
        {
            if (b->Password == 0)
                return false;
        }
        else if (b->Password != 0)
        {
            return true;
        }
        if (a->AllowPvp != 0)
        {
            if (b->AllowPvp == 0)
                return false;
        }
        else if (b->AllowPvp != 0)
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

// ---------------------------------------------------------------------------------------------
// CServerRowData

// Retail: 0x00571280
CPageServerSelect::CServerRowData::CServerRowData(ServerInfo const& source)
{
    Info = source;
}

// Retail: 0x005725e0
CPageServerSelect::CServerRowData::~CServerRowData()
{
}

// ---------------------------------------------------------------------------------------------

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
    , m_Leaving(0)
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
    , m_ListRequested(0)
    , m_SortColumn(SERVER_COLUMN_KNOWN_LOGIN)
    , m_Ascending{1, 1, 1, 1, 1, 1, 1, 1}
    , m_SelectedServerID(NO_SELECTED_SERVER)
    , m_ListStatus(IGunConnection::STATUS_DISCONNECTED)
{
}

// Retail: 0x005723b0
CPageServerSelect::~CPageServerSelect()
{
    // CServerFilter has no destructor.
}

// Retail: 0x0056daa0
bool CPageServerSelect::SaveEdges()
{
    // Every key left on the stack is closed at the end, HKCU included.
    bool saved = false;
    RegKeyStack keys;
    if (keys.Create(g_FreelancerRegKey, KEY_READ | KEY_WRITE) == nullptr)
        return false;
    if (keys.Create(SERVER_TABLE_KEY, KEY_READ | KEY_WRITE) == nullptr)
        return false;
    if (m_Edges.SaveToRegistry(&keys))
        saved = true;
    keys.PopClose();
    return saved;
}

// Save the table layout and release the images through the controls that created them.
// Retail: 0x0056d8f0
void CPageServerSelect::Destroy()
{
    UnregisterEvent(USER_CANCEL);
    if (m_ServerTable != nullptr)
    {
        // The images are destroyed on the TRC they were made on, fetched each time.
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

// Restore the table layout and prepare an empty list. Update makes the first request.
// Retail: 0x0056dbf0
bool CPageServerSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    // A failed CMasterWin::Create returns at once.
    if (!UIPage::CMasterWin::Create(newParent, nullptr))
        return false;

    m_ListRequested = 0;
    m_ListStatus = IGunConnection::STATUS_DISCONNECTED;
    m_Filter.VersionMin = (unsigned)g_ClientGlobals.PackedVersion;
    m_Filter.VersionMax = (unsigned)g_ClientGlobals.PackedVersion;
    // The page is constructed before decomp_extended.ini is read, so its first Create sets
    // the version filter's starting state.
    if (!s_FilterStartApplied)
    {
        m_Filter.FilterVersion = s_VersionFilterStartsOn ? 1 : 0;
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

    // The "Version" TextControl: the [MainMenu] version_format_ids format with the version word's high
    // then low byte as its text (TEXT_PROP_SET_TEXT); hidden.
    m_Version = WinFactoryCreate("Version", "TextControl", this, nullptr);
    if (m_Version != nullptr)
    {
        CNNTextControl* const versionText = static_cast<CNNTextControl*>(m_Version);
        IFont* const normalFont = FindMenuFontImp("Normal");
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
        versionText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        m_Version->HideAndDeactivate();
    }

    RegisterEvent(USER_CANCEL);

    // The last two images are made on m_Refresh's TRC.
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

    m_Connect->GetToolTipHoverInfo()->IDsAlt = 0xac7;
    m_MainMenu->GetToolTipHoverInfo()->IDsAlt = 0xac6;
    m_SetFilter->GetToolTipHoverInfo()->IDsAlt = 0xaf0;
    m_ServerDetails->GetToolTipHoverInfo()->IDsAlt = 0xac8;
    m_ListServerStatus->GetToolTipHoverInfo()->IDsAlt = 0xade;
    m_Refresh->GetToolTipHoverInfo()->IDsAlt = 0xac9;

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
    LoadIDs(m_ServerNameText, IDS_SERVER_NAME);
    LoadIDs(m_DetailsHeader, IDS_SERVER_DESCRIPTION);
    LoadIDs(m_DetailsPassword, IDS_SERVER_REQUIRES_PASSWORD_CONNECT);
    LoadIDs(m_DetailsNoNewPlayers, IDS_ACCOUNT_CREATION_DISABLED_SERVER);
    LoadIDsCut(m_DetailsRestricted, IDS_OTHER_INFORMATION);
    LoadStyledIDs(m_SubTitleText, TEXT_STYLE_SCREEN_SUBTITLE, IDS_SELECT_A_SERVER);
    LoadStyledIDs(m_TitleText, TEXT_STYLE_SCREEN_TITLE, IDS_FREELANCER_SERVERS);
    LoadStyledIDs(m_StatusDisconnected, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_DISCONNECTED);
    LoadStyledIDs(m_StatusConnecting, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_CONNECTING);
    LoadStyledIDs(m_StatusConnected, TEXT_STYLE_BODY, IDS_MP_GLOBAL_SERVER_CONNECTED);
    LoadStyledIDs(m_StatusConnectFailed, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_FAILED);
    LoadIDsCut(m_LegendSkullText, IDS_MP_LEGEND_PVP);
    LoadIDsCut(m_LegendLockText, IDS_MP_LEGEND_PASSWORD);
    LoadStyledIDs(m_EsrbNoticeText, TEXT_STYLE_PAGE_LABEL, IDS_MP_ESRB_NOTICE);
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

    // Range and page convert the row count as an unsigned dword.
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

    // The saved edges from HKCU\...\ServerTable (KEY_READ).
    bool loaded = false;
    {
        RegKeyStack keys;
        if (keys.Open(g_FreelancerRegKey, KEY_READ) != nullptr &&
            keys.Open(SERVER_TABLE_KEY, KEY_READ) != nullptr)
        {
            if (m_Edges.LoadFromRegistry(&keys))
                loaded = true;
            keys.PopClose();
        }
        keys.PopClose();
    }
    // Nothing saved: the table's own edges with the default column edges written over the first
    // eight (no size check).
    if (!loaded)
    {
        m_ServerTable->GetEdges(&m_Edges);
        float* const cols = m_Edges.Cols.data();
        for (int index = 0; index < SERVER_COLUMN_COUNT; ++index)
            cols[index] = DEFAULT_COLUMN_EDGES[index];
    }
    m_ServerTable->SetEdges(&m_Edges);

    // With eight column edges the header row gets its captions and stops hovering.
    if (m_ServerTable->GetColEdges().size() == SERVER_COLUMN_COUNT)
    {
        for (unsigned column = 0; column < SERVER_COLUMN_COUNT; ++column)
            SetCell(0, column, &m_ColumnHeaders[column], false, false);
        m_ServerTable->GetRow(0)->Hoverable = 0;
    }

    m_Title->ClearContent();
    {
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        m_Title->AppendNode(justify);
    }
    {
        CRDLRefNode const ref(m_TitleText);
        m_Title->AppendNode(ref);
    }
    m_SubTitle->ClearContent();
    {
        CJustifyNode const justify(TEXT_JUSTIFY_LEFT);
        m_SubTitle->AppendNode(justify);
    }
    {
        CRDLRefNode const ref(m_SubTitleText);
        m_SubTitle->AppendNode(ref);
    }
    {
        CParagraphNode const paragraph;
        m_SubTitle->AppendNode(paragraph);
    }
    m_SubTitle->AppendContent(g_InternetServerList != 0 ? m_SubTitleInternet : m_SubTitleLan);
    m_Refresh->SetInteractive(1);

    int const rowCount = (int)m_ServerTable->GetRowEdges().size();
    for (int row = 1; row < rowCount; ++row)
    {
        for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
            m_ServerTable->ClearCell((unsigned)row, column);
        UIFastTableRow* const rowRecord = m_ServerTable->GetRow((unsigned)row);
        if (rowRecord != nullptr)
            rowRecord->Payload.Assign(nullptr);
        m_ServerTable->GetRow((unsigned)row)->Selectable = 0;
        m_ServerTable->GetRow((unsigned)row)->Hoverable = 0;
    }

    RefreshDetailsText();

    m_ListServerStatus->SetAlignMode(RICH_ALIGN_MIDDLE);
    RefreshListStatus();

    m_Legend->ClearContent();
    {
        CStyleNode const style(TEXT_STYLE_PAGE_BODY);
        m_Legend->AppendNode(style);
    }
    {
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        m_Legend->AppendNode(justify);
    }
    {
        CImageNode const image(m_BlueLock);
        m_Legend->AppendNode(image);
    }
    {
        CRDLRefNode const ref(m_LegendLockText);
        m_Legend->AppendNode(ref);
    }
    {
        CTextNode const space(L" ", -1);
        m_Legend->AppendNode(space);
    }
    {
        CImageNode const image(m_BlueSkull);
        m_Legend->AppendNode(image);
    }
    {
        CRDLRefNode const ref(m_LegendSkullText);
        m_Legend->AppendNode(ref);
    }

    m_SlideT = SLIDE_IN_START;
    m_Leaving = 0;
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

    // RefreshDetailsText a second time.
    RefreshDetailsText();
    return true;
}

// The selection style takes precedence over the disabled style for a version mismatch.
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

    // m_DownPip while ascending, m_UpPip while descending.
    if (sortArrow)
    {
        CImageNode const arrow(m_Ascending[column] != 0 ? m_DownPip : m_UpPip);
        RdlAppendClone(cell->Source, arrow);
    }
    m_ServerTable->InvalidateCell(row, column);
}

// Retail: 0x0056f610
void CPageServerSelect::RefreshDetailsText()
{
    m_ServerDetails->ClearContent();
    {
        CStyleNode const style(TEXT_STYLE_LIST);
        m_ServerDetails->AppendNode(style);
    }
    {
        CRDLRefNode const ref(m_DetailsHeader);
        m_ServerDetails->AppendNode(ref);
    }
    CParagraphNode const paragraph;
    m_ServerDetails->AppendNode(paragraph);
}

// The connecting message shows even when the connection has failed.
// Retail: 0x0056fc90
void CPageServerSelect::RefreshListStatus()
{
    m_Refresh->SetInteractive(1);
    m_ListServerStatus->ClearContent();
    {
        CJustifyNode const justify(TEXT_JUSTIFY_RIGHT);
        m_ListServerStatus->AppendNode(justify);
    }
    if (m_ListStatus == IGunConnection::STATUS_CONNECTING || m_ListStatus == IGunConnection::STATUS_FAILED)
    {
        CRDLRefNode const ref(m_StatusConnecting);
        m_ListServerStatus->AppendNode(ref);
    }
    else if (m_ListStatus == IGunConnection::STATUS_CONNECTED)
    {
        CRDLRefNode const ref(m_StatusConnected);
        m_ListServerStatus->AppendNode(ref);
        m_Refresh->SetInteractive(1); // redundant store
    }
    else
    {
        CRDLRefNode const ref(m_StatusDisconnected);
        m_ListServerStatus->AppendNode(ref);
    }
}

// Rebuild visible rows from the filtered list and reselect the remembered server by ID.
// Retail: 0x0056fdf0
void CPageServerSelect::RebuildTable()
{
    // The comparator for the sort column and direction (none past column 7).
    ServerCompareFn compare = nullptr;
    if (m_SortColumn < SERVER_COLUMN_COUNT)
        compare = m_Ascending[m_SortColumn] != 0 ? ASCENDING_COMPARE[m_SortColumn]
                                              : DESCENDING_COMPARE[m_SortColumn];
    std::vector<ServerInfo*> servers;
    g_LoginMgr.GetFilteredServers(servers, compare, &m_Filter);
    m_ServerTable->ClearSelection();

    // The bar is shown (unless leaving) only when the list does not fit.
    int const serverCount = (int)servers.size();
    int const rowCount = (int)m_ServerTable->GetRowEdges().size();
    m_ServerScroll->SetRange(0.0f, (float)serverCount);
    int const visibleRows = rowCount - 1;
    m_ServerScroll->SetPage((float)visibleRows);
    m_ServerScroll->SetStep(1.0f);
    m_FirstVisible = (int)m_ServerScroll->GetValue();
    if (serverCount > visibleRows && m_Leaving == 0)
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

    // The rows left over are emptied.
    for (; row < rowCount; ++row)
    {
        for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
            m_ServerTable->ClearCell((unsigned)row, column);
        UIFastTableRow* const rowRecord = m_ServerTable->GetRow((unsigned)row);
        if (rowRecord != nullptr && rowRecord->Payload.Object != nullptr)
            rowRecord->Payload.Reset();
        m_ServerTable->GetRow((unsigned)row)->Selectable = 0;
        m_ServerTable->GetRow((unsigned)row)->Hoverable = 0;
    }
}

// Each row holds a copy of its server so its details remain available until the next fill.
// Retail: 0x00570040
void CPageServerSelect::FillRow(unsigned row, ServerInfo const* server)
{
    // A server of another version is greyed; it can be selected for its details, but Connect
    // stays off for it. The columns are filled in the order 1, 3, 2, 0, 4, 5, 6, 7.
    bool const versionMatch =
        server->Version == (unsigned)g_ClientGlobals.PackedVersion;
    bool const selected = server->ID == m_SelectedServerID;

    {
        RenderDisplayList text;
        CTextNode const node(server->Address.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, SERVER_COLUMN_ADDRESS, &text, versionMatch, selected);
    }

    // The ping: "????" while pending, "-" without an answer.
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

    // "major.minor", recoloured when it is not the client's version.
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

    SetCell(row, SERVER_COLUMN_LAN, server->Lan != 0 ? &m_TextYes : &m_TextNo, versionMatch, selected);

    // The lock and the skull: plain when selected, blue for this version, grey otherwise.
    {
        RenderDisplayList icons;
        if (server->Password != 0)
        {
            CImageNode const image(selected ? m_Locked : (versionMatch ? m_BlueLock : m_GrayLock));
            RdlAppendClone(icons, image);
        }
        if (server->AllowPvp != 0)
        {
            CImageNode const image(selected ? m_Skull : (versionMatch ? m_BlueSkull : m_GraySkull));
            RdlAppendClone(icons, image);
        }
        SetCell(row, SERVER_COLUMN_FLAGS, &icons, versionMatch, selected);
    }

    // Assign takes a reference; the creation reference is dropped.
    UIFastTableRow* const rowRecord = m_ServerTable->GetRow(row);
    rowRecord->Selectable = 1;
    rowRecord->Hoverable = 1;
    CServerRowData* const data = new CServerRowData(*server);
    rowRecord->Payload.Assign(data);
    data->Release();
}

// Handle table and button messages. Both Connect and a double click wait for a successful
// connection before starting the exit slide.
// Retail: 0x005714d0
bool CPageServerSelect::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    unsigned const tableID = (unsigned)reinterpret_cast<uintptr_t>(m_ServerTable);
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        if (param2 == SERVER_CMD_MAIN_MENU)
        {
            // "MainMenu".
            BeginLeave();
            m_LeaveDirection = SERVER_SELECT_LEAVE_BACK;
            return false;
        }
        if (param2 == SERVER_CMD_SET_FILTER)
        {
            // "SetFilter": a WM_QUIT inside the modal filter dialog quits the process.
            SetToolTipsEnabled(false);
            if (!ServerFilterDialogRun(this, &m_Filter))
                exit(0);
            // The page may have been destroyed while the dialog ran; its controls are null then.
            if (m_ServerTable == nullptr)
                return false;
            SetToolTipsEnabled(true);
            RebuildTable();
            return false;
        }
        if (param2 == SERVER_CMD_REFRESH)
        {
            // "Refresh": only before the first list request.
            if (g_LoginMgr.GetServerListPage() != 0)
                return false;
            int const rowCount = (int)m_ServerTable->GetRowEdges().size();
            for (int row = 1; row < rowCount; ++row)
            {
                ClearRow((unsigned)row);
                m_ServerTable->GetRow((unsigned)row)->Selectable = 0;
                m_ServerTable->GetRow((unsigned)row)->Hoverable = 0;
            }
            RefreshDetailsText();
            m_ServerDetails->SetScrollOrigin(0, 0);
            g_LoginMgr.ResetServerLists();
            g_LoginMgr.RequestServerList();
            return false;
        }
        if (param2 != SERVER_CMD_CONNECT)
            return false;

        // "Connect".
        ServerInfo const* const server = GetSelectedServer();
        if (server == nullptr)
            return true;
        if (!ConnectToServer(server))
            return true;
        BeginLeave();
        m_LeaveDirection = SERVER_SELECT_LEAVE_CONNECT;
        return true;
    }

    if (msg == WIN_MSG_PRESS)
    {
        // A header click: the same column flips its direction, another becomes the sort column.
        if (param2 != tableID || (param3 & CUIFastTable::PRESS_ROW_MASK) != 0)
            return false;
        unsigned const column = param3 & CUIFastTable::PRESS_COLUMN_MASK;
        if (column >= SERVER_COLUMN_COUNT)
            return false;
        if (column == m_SortColumn)
            m_Ascending[m_SortColumn] = m_Ascending[m_SortColumn] == 0 ? 1 : 0;
        else
            m_SortColumn = column;
        for (unsigned index = 0; index < SERVER_COLUMN_COUNT; ++index)
            SetCell(0, index, &m_ColumnHeaders[index], false, false);
        m_ServerTable->GetRow(0)->Hoverable = 0;
        RebuildTable();
        return true;
    }

    if (msg == WIN_MSG_SELECTION_CHANGED)
    {
        // A row selected: its details (the vertical scroll reset for another server), the new
        // and the previous row redrawn.
        if (param2 != tableID)
            return false;
        RefreshDetailsText();
        unsigned const previousID = m_SelectedServerID;
        m_SelectedServerID = NO_SELECTED_SERVER;
        unsigned selectedRow = 0;
        if (!m_ServerTable->GetSelectedRow(&selectedRow))
            return true;
        CServerRowData* const data =
            static_cast<CServerRowData*>(m_ServerTable->GetRow(selectedRow)->Payload.Object);
        if (data == nullptr)
            return true;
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
                return true;
            }
        }
        return true;
    }

    if (msg == WIN_MSG_DOUBLE_CLICK)
    {
        // A double click on the table: connect and leave.
        if (param2 != tableID)
            return false;
        ServerInfo const* const server = GetSelectedServer();
        if (server == nullptr)
            return true;
        if (!ConnectToServer(server))
            return true;
        BeginLeave();
        m_LeaveDirection = SERVER_SELECT_LEAVE_CONNECT;
        return true;
    }

    if (msg == WIN_MSG_ESCAPE)
    {
        // Back to the main menu at once.
        Result = MENU_STATE_MAIN_MENU;
        MouseSetCursor("Arrow", true);
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        // The scroll bar moved.
        RebuildTable();
        return true;
    }
    return false;
}

// Use the row copy when selected. Only an absent selection falls back to the remembered ID.
ServerInfo const* CPageServerSelect::GetSelectedServer()
{
    // A selected row without a payload gives nothing.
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
    // The column count is read again each pass.
    for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
        m_ServerTable->ClearCell(row, column);
    UIFastTableRow* const rowRecord = m_ServerTable->GetRow(row);
    if (rowRecord != nullptr && rowRecord->Payload.Object != nullptr)
        rowRecord->Payload.Reset();
}

// Reset vertical scrolling only when switching to another server.
// Retail: 0x00571bd0
void CPageServerSelect::ShowServerDetails(ServerInfo const* server, bool newServer)
{
    m_ServerDetails->ClearContent();
    if (newServer)
    {
        // Back to the top, the horizontal scroll kept.
        int scrollX = 0;
        int scrollY = 0;
        m_ServerDetails->GetScrollOrigin(&scrollX, &scrollY);
        m_ServerDetails->SetScrollOrigin(scrollX, 0);
    }

    {
        CStyleNode const style(TEXT_STYLE_LIST);
        m_ServerDetails->AppendNode(style);
    }
    {
        CRDLRefNode const ref(m_DetailsHeader);
        m_ServerDetails->AppendNode(ref);
    }
    {
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }
    {
        CStyleNode const style(TEXT_STYLE_PAGE_BODY);
        m_ServerDetails->AppendNode(style);
    }
    RenderDisplayList description;
    AppendTextAsRdl(server->Description.c_str(), (unsigned)server->Description.size(),
                    description, false);
    m_ServerDetails->AppendContent(description);
    {
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }

    // The restrictions.
    if (server->AllowNewPlayers != 0 && server->Password == 0)
        return;
    {
        CStyleNode const style(TEXT_STYLE_LIST);
        m_ServerDetails->AppendNode(style);
    }
    {
        CRDLRefNode const ref(m_DetailsRestricted);
        m_ServerDetails->AppendNode(ref);
    }
    {
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }
    {
        CStyleNode const style(TEXT_STYLE_PAGE_BODY);
        m_ServerDetails->AppendNode(style);
    }
    if (server->AllowNewPlayers == 0)
    {
        {
            CRDLRefNode const ref(m_DetailsNoNewPlayers);
            m_ServerDetails->AppendNode(ref);
        }
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }
    if (server->Password == 0)
        return;

    {
        CRDLRefNode const ref(m_DetailsPassword);
        m_ServerDetails->AppendNode(ref);
    }
    CParagraphNode const paragraph;
    m_ServerDetails->AppendNode(paragraph);
}

// Retail: 0x00571f50
void CPageServerSelect::SetToolTipsEnabled(bool enabled)
{
    // m_Legend's tip is always switched off.
    m_ServerTable->SetToolTipEnabled(enabled);
    m_Connect->SetToolTipEnabled(enabled);
    m_MainMenu->SetToolTipEnabled(enabled);
    m_SetFilter->SetToolTipEnabled(enabled);
    m_ServerDetails->SetToolTipEnabled(enabled);
    m_Legend->SetToolTipEnabled(false);
    m_Refresh->SetToolTipEnabled(enabled);
    m_ListServerStatus->SetToolTipEnabled(enabled);
}

// Hide the contents and freeze the button captions for the exit slide.
// Retail: 0x00571fc0
void CPageServerSelect::BeginLeave()
{
    m_Leaving = 1;
    m_SlideT = 0.0;
    m_ServerTable->HideAndDeactivate();
    m_ServerScroll->HideAndDeactivate();
    m_Legend->HideAndDeactivate();
    m_ServerDetails->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_SubTitle->HideAndDeactivate();
    m_ListServerStatus->HideAndDeactivate();
    m_Version->HideAndDeactivate();
    m_Connect->SetInteractive(0);
    m_MainMenu->SetInteractive(0);
    m_SetFilter->SetInteractive(0);
    m_Refresh->SetInteractive(0);
    m_Connect->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_SetFilter->SetSkipUpload(true);
    m_Refresh->SetSkipUpload(true);
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    SetToolTipsEnabled(false);
}

// Set the current server before prompting for its password. A failed connection recreates the Gun.
// Retail: 0x00572100
bool CPageServerSelect::ConnectToServer(ServerInfo const* server)
{
    // A server of another version is listed for its details only.
    if (server->Version != (unsigned)g_ClientGlobals.PackedVersion)
        return false;

    if (!g_LoginMgr.SetCurrentServer(*server))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
              "Internal error: invalid server data.\n");
        return false;
    }

    // A locked server asks for a password (OK tool tip IDS_TIP_ACCEPT_PASSWORD); cancelling ends
    // the connect.
    std::wstring password(L"");
    if (server->Password != 0 && !CNNPrompt::RunTextEntry(IDS_MP_PASSWORD_PROMPT, &password, false, IDS_TIP_ACCEPT_PASSWORD))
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

// Retry the list request during entry. Once the page settles, poll for changes and update Connect.
// Retail: 0x0056f6e0
void CPageServerSelect::Update()
{
    // The list is asked for until CLoginMgr takes the request.
    if (m_ListRequested == 0)
        m_ListRequested = g_LoginMgr.RequestServerList() ? 1 : 0;

    // Once in (past SLIDE_IN_END or unordered) or leaving, and not while a leave with a direction runs:
    // the list pumped, the status line kept current, Connect live only with a server.
    if ((!(m_SlideT <= SLIDE_IN_END) || m_Leaving != 0) && (m_Leaving == 0 || m_LeaveDirection == SERVER_SELECT_LEAVE_NONE))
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
            m_Connect->SetInteractive(0);
        }
        else
        {
            m_Connect->Flags |= WIN3D_ACTIVE;
            m_Connect->SetInteractive(1);
        }
    }

    // The slide in, unless past SLIDE_IN_END (or unordered) or leaving.
    if (m_SlideT <= SLIDE_IN_END && m_Leaving == 0)
    {
        double dt = GetClientFrameTimeCapped();
        if (dt > SLIDE_IN_MAX_FRAME_SECONDS)
            dt = SLIDE_IN_MAX_FRAME_SECONDS;
        m_SlideT = dt * SLIDE_SPEED + m_SlideT;

        // In place once past 0; an unordered m_SlideT also arrives.
        if (m_SlideT <= 0.0)
        {
            Vector right = {(float)m_SlideT, 0.0f, 0.0f};
            Vector left = {(float)(-m_SlideT), 0.0f, 0.0f};
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
            m_SetFilter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
            m_Connect->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
            m_Refresh->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
            Vector boxPosition;
            Win3DVec3Add(&boxPosition, &m_InfoBoxHome, &left);
            m_ServerInfoBox->SetPosition(&boxPosition);
            Win3DVec3Add(&boxPosition, &m_SelectBoxHome, &right);
            m_ServerSelectBox->SetPosition(&boxPosition);
        }
        else
        {
            // Everything in place, shown and live; m_SlideT parked at SLIDE_SETTLED.
            Vector zeroOffset = {0.0f, 0.0f, 0.0f};
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_SetFilter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_Connect->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_Refresh->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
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
            m_ServerTable->SetToolTipEnabled(true);
            m_Connect->SetToolTipEnabled(true);
            m_MainMenu->SetToolTipEnabled(true);
            m_SetFilter->SetToolTipEnabled(true);
            m_ServerDetails->SetToolTipEnabled(true);
            m_Legend->SetToolTipEnabled(false);
            m_Refresh->SetToolTipEnabled(true);
            m_ListServerStatus->SetToolTipEnabled(true);
            m_SlideT = SLIDE_SETTLED;
        }

        if (m_SlideT > SLIDE_IN_SWISH_FROM && m_SlideT < SLIDE_IN_SWISH_TO)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    }

    // Leaving skips the extra half-second cap used on entry.
    if (m_Leaving != 0 && m_LeaveDirection != SERVER_SELECT_LEAVE_NONE)
    {
        m_SlideT = m_SlideT - GetClientFrameTimeCapped() * SLIDE_SPEED;
        Vector right = {(float)m_SlideT, 0.0f, 0.0f};
        Vector left = {(float)(-m_SlideT), 0.0f, 0.0f};
        m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
        m_SetFilter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
        m_Connect->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
        m_Refresh->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
        Vector boxPosition;
        Win3DVec3Add(&boxPosition, &m_InfoBoxHome, &left);
        m_ServerInfoBox->SetPosition(&boxPosition);
        Win3DVec3Add(&boxPosition, &m_SelectBoxHome, &right);
        m_ServerSelectBox->SetPosition(&boxPosition);

        if (m_SlideT <= SLIDE_OUT_HIDDEN)
        {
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
            m_Leaving = 0;
        }
    }

    CWin3D::Update();
}

// Retail: 0x00572330
bool CPageServerSelect::OnEvent(unsigned msgID)
{
    // USER_CANCEL goes back to the main menu unless a leave runs.
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    if (m_Leaving == 0)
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
