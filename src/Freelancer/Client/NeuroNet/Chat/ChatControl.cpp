// Member functions of the chat panel: building it, filling the Broadcast and Private lists,
// refreshing the counts, and handling messages and properties. Declared in ChatControl.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatControl.

#include "ChatControl.h"

#include "MsgWin.h"
#include "ChatTextInputDisplay.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Common/Fonts/IDsRdl.h"
#include "NeuroNet/NNGroupControl.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"

#include <stdlib.h>
#include <wchar.h>

#include <vector>

CWinfactory<CChatControl> g_ChatControlFactory("ChatControl");

// Constants local to this file.
namespace
{
    // The table rows of the two lists. The private list shows a header row, then a name row and
    // a detail row per player.
    constexpr unsigned BROADCAST_ROWS = 2;
    constexpr unsigned PRIVATE_ROWS = 11;
    constexpr unsigned PRIVATE_ROWS_PER_PLAYER = 2;
    // WIN_MSG_PRESS' param3: the pressed cell's row in the high word, its column in the low word.
    constexpr unsigned PRESS_COLUMN_MASK = 0xffff;
    constexpr unsigned PRESS_ROW_MASK = 0xffff0000;
    // The broadcast list's height in the panel; its title sits a title height above it, as the
    // other titles do.
    constexpr float CHAT_BROADCAST_Y = 0.215f;
    constexpr float CHAT_TITLE_HEIGHT = 0.03f;
} // namespace

// Types and helpers local to this file.
namespace
{
    // Tool tips (resources.dll).
    constexpr unsigned IDS_TIP_PLAYER_DATA = 0x1b74;             // "Player data"
    constexpr unsigned IDS_TIP_SYSTEM_CHAT_CHANNEL = 0x1b76;     // "System chat channel"
    constexpr unsigned IDS_TIP_LOCAL_CHAT_CHANNEL = 0x1b77;      // "Local area chat channel"
    constexpr unsigned IDS_TIP_GROUP_CHAT_CHANNEL = 0x1b78;      // "Group chat channel"
    constexpr unsigned IDS_TIP_CHAT_LOG = 0x1b7c;                // "Log of chat messages"
    constexpr unsigned IDS_TIP_CONSOLE_CHAT_CHANNEL = 0x1b8c;    // "Console chat channel"

    // Text styles of the panel's titles and of the private list's header row. ChatRegisterTextStyles
    // does not register them.
    constexpr unsigned short TEXT_STYLE_CHAT_PANE_TITLE = 0xfaa9;
    constexpr unsigned short TEXT_STYLE_CHAT_HEADER = 0x3df7;
    constexpr unsigned short TEXT_STYLE_CHAT_HEADER_SORTED = 0xda80;

    // The panel layout values. Create reads only the history width and the Broadcast and
    // Private list positions and widths; the s_ChatUnused values feed only the initializers
    // after them.
    float s_ChatHistoryWidth = 0.46f;
    float s_ChatUnused4d4 = 0.8f * -0.5f;
    float s_ChatUnused4d0 = s_ChatUnused4d4;
    float s_ChatUnused4cc = (float)((double)0.6f * 0.7);
    float s_ChatUnused4c8 = -0.45f;
    float s_ChatUnused4c4 = (float)((double)0.46f + (double)(-0.05f) - (double)0.35f);
    float s_ChatUnused4c0 = s_ChatUnused4c4;
    float s_ChatUnused4bc = (float)(0.2 - (double)(s_ChatUnused4cc * 0.5f));
    float s_ChatBroadcastWidth = 0.35f;
    float s_ChatBroadcastX = -0.45f;
    float s_ChatPrivateWidth = 0.35f;
    float s_ChatPrivateX = -0.45f;
    float s_ChatPrivateY = (float)((double)0.215f - 0.075 - (double)0.03f);
    // The history pane's height in the panel; its title sits 0.03 above it.
    float s_ChatHistoryY = 0.215f;

    const DecompExtended::Key CHAT_PANEL_KEYS[] = {
        DecompExtended::Float("Chat", "history_y", &s_ChatHistoryY, 0.215f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Vertical position of the chat history pane in the Chat window; its "
                            "title moves with it."),
    };

    DecompExtended::Registration s_ChatPanelKeysRegistration(CHAT_PANEL_KEYS);

    // The column header IDS, in column order.
    unsigned const CHAT_HEADER_IDS[CChatControl::PRIVATE_COLUMNS] = {0x6002eu, 0x6002du, 0x6002fu, 0x60030u};
    // The private list's first four column edges.
    float const CHAT_PRIVATE_COLUMN_EDGES[CChatControl::PRIVATE_COLUMNS] = {0.0f, 0.086143f, 0.163329f, 0.234f};
    wchar_t const CHAT_GAP[] = L"  ";

    // The zero record both lists fall back to when a name has no player info.
    ChatPlayerInfo* ChatZeroPlayerInfo()
    {
        static ChatPlayerInfo zero = {0u, 0u, 0u};
        return &zero;
    }

    // The player info for key, or the zero record.
    ChatPlayerInfo* ChatControlInfoFor(ChatChannelTable* table, unsigned key)
    {
        ChatPlayerInfo* const found = table->FindPlayerInfo(ChatID(key));
        return found != nullptr ? found : ChatZeroPlayerInfo();
    }

    bool ChatKeyIsChannel(unsigned key)
    {
        return ((key >> ChatChannelTable::CHANNEL_SHIFT) & ChatChannelTable::CHANNEL_BYTE) != 0;
    }

    // The qsort comparators. Entries are ChatControlEntry.
    // Retail: 0x004666d0
    int __cdecl ChatCompareNameAsc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return LexCompare(*ea->Name, *eb->Name, false);
    }

    // Retail: 0x004666f0
    int __cdecl ChatCompareGroupAsc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(ea->Info->GroupID - eb->Info->GroupID);
    }

    // Retail: 0x00466710
    int __cdecl ChatCompareRankAsc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(ea->Info->Rank - eb->Info->Rank);
    }

    // Retail: 0x00466730
    int __cdecl ChatCompareSystemAsc(void const* a, void const* b)
    {
        // The system name of b is looked up first, then that of a.
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        RenderDisplayList* const nameB = ChatGetSystemName(eb->Info->SystemID);
        RenderDisplayList* const nameA = ChatGetSystemName(ea->Info->SystemID);
        return LexCompare(*nameA, *nameB, false);
    }

    // Retail: 0x00466920
    int __cdecl ChatCompareNameDesc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return -LexCompare(*ea->Name, *eb->Name, false);
    }

    // Retail: 0x00466940
    int __cdecl ChatCompareGroupDesc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(eb->Info->GroupID - ea->Info->GroupID);
    }

    // Retail: 0x00466960
    int __cdecl ChatCompareRankDesc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(eb->Info->Rank - ea->Info->Rank);
    }

    // Retail: 0x00466980
    int __cdecl ChatCompareSystemDesc(void const* a, void const* b)
    {
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        RenderDisplayList* const nameB = ChatGetSystemName(eb->Info->SystemID);
        RenderDisplayList* const nameA = ChatGetSystemName(ea->Info->SystemID);
        return -LexCompare(*nameA, *nameB, false);
    }

    typedef int(__cdecl* ChatCompareFn)(void const*, void const*);

    // The comparators by sort column: ascending for a non-zero direction byte, descending for zero.
    ChatCompareFn const CHAT_COMPARE_ASC[CChatControl::PRIVATE_COLUMNS] = {ChatCompareNameAsc, ChatCompareGroupAsc,
                                               ChatCompareRankAsc, ChatCompareSystemAsc};
    ChatCompareFn const CHAT_COMPARE_DESC[CChatControl::PRIVATE_COLUMNS] = {ChatCompareNameDesc, ChatCompareGroupDesc,
                                                ChatCompareRankDesc, ChatCompareSystemDesc};

    // Retail: 0x004650f0
    void ChatControlBroadcastCallback(void* context, int firstItem, unsigned visibleRows)
    {
        if (context != nullptr)
            static_cast<CChatControl*>(context)->FillBroadcast(firstItem, visibleRows);
    }

    // Retail: 0x00465a90
    void ChatControlPrivateCallback(void* context, int firstItem, unsigned visibleRows)
    {
        if (context != nullptr)
            static_cast<CChatControl*>(context)->FillPrivate(firstItem, visibleRows);
    }

    // Create's row payload loop, run for both lists.
    void ChatControlSeedRowPayloads(CUIScrollTable* list, unsigned rowCount)
    {
        for (unsigned row = 0; row < rowCount; ++row)
        {
            UIFastTableRow* const tableRow = list->GetRow(row);
            if (tableRow == nullptr)
                continue;
            UIFastTableRefPtr local;
            local.Object = new CChatControl::CRowData();
            tableRow->Payload = local;
        }
    }
} // namespace

// The sequence every refresh site spells out inline.
void CChatControl::RefreshAll()
{
    RefreshCounts();
    FillPrivate(m_PrivateList->GetFirstItem(),
                (unsigned)m_PrivateList->GetRowEdges().size());
    FillBroadcast(m_BroadcastList->GetFirstItem(),
                  (unsigned)m_BroadcastList->GetRowEdges().size());
}

// ---------------------------------------------------------------------------------------------

// Retail: 0x00464dc0
CChatControl::CChatControl()
    : m_TableGeneration(0)
    , m_GroupColorImage(nullptr)
    , m_SystemColorImage(nullptr)
    , m_InactiveColorImage(nullptr)
    , m_UpPipImage(nullptr)
    , m_DownPipImage(nullptr)
    , m_SortColumn(PRIVATE_COLUMN_GROUP)
    , m_Table(nullptr)
    , m_HistoryDisplay(nullptr)
    , m_HistoryTitle(nullptr)
    , m_BroadcastTitle(nullptr)
    , m_PrivateTitle(nullptr)
    , m_BroadcastList(nullptr)
    , m_PrivateList(nullptr)
    , m_BtnCCClose(nullptr)
{
    m_SortAscending[0] = 0;
    m_SortAscending[1] = 0;
    m_SortAscending[2] = 0;
    m_SortAscending[3] = 0;
}

// Retail: 0x00464f40
CChatControl::~CChatControl()
{
}

// Both lists keep a chat target on each row for selection changes.
// Retail: 0x004670c0
bool CChatControl::Create(CWin3D* newParent, void* data)
{
    // data is not passed on to the base.
    (void)data;
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    Offset = {0.0f, 0.056f, 0.0f};
    SetMesh("Interface\\NeuroNet\\Chat\\CHAT_background.cmp", 0);

    {
        CStyleNode style(TEXT_STYLE_CHAT_PANE_TITLE);
        RdlAppendClone(m_BroadcastTitleText, style);
    }
    LoadIDsTextIntoRdl(IDS_BROADCAST_CHANNELS, m_BroadcastTitleText, L"DEBUG - Broadcast Channels");
    {
        CStyleNode style(TEXT_STYLE_CHAT_PANE_TITLE);
        RdlAppendClone(m_HistoryTitleText, style);
    }
    LoadIDsTextIntoRdl(IDS_CHAT_HISTORY, m_HistoryTitleText, L"DEBUG - Chat History");
    {
        CStyleNode style(TEXT_STYLE_CHAT_PANE_TITLE);
        RdlAppendClone(m_PrivateTitleText, style);
    }
    LoadIDsTextIntoRdl(IDS_PRIVATE_CHANNELS, m_PrivateTitleText, L"DEBUG - Private Channels");
    LoadIDsTextIntoRdl(IDS_MP_NONE, m_NoneText, L"DEBUG - None");

    // The headers have no debug fallback.
    for (unsigned column = 0; column < PRIVATE_COLUMNS; ++column)
    {
        if (LoadIDsIntoRdl(CHAT_HEADER_IDS[column], m_Headers[column]))
            RdlRemoveLastParagraph(m_Headers[column]);
    }

    m_HistoryDisplay = static_cast<CMsgWin*>(WinFactoryCreate("HistoryDisplay", "MsgWin", this, nullptr));
    if (m_HistoryDisplay != nullptr)
    {
        Vector const attachOffset = {-0.05f, s_ChatHistoryY, 0.0f};
        m_HistoryDisplay->SetAttachOffset(&attachOffset);
        m_HistoryDisplay->SetNormSize(s_ChatHistoryWidth, 0.335f);
        m_HistoryDisplay->SetAutoScrollbar(true);
        m_HistoryDisplay->SetSnapshotGeneration(0);
        m_HistoryDisplay->SetSnapshot(g_ChatAllMessages);
        m_HistoryDisplay->SetFrameColor(g_HUDChromeColorRGBA);
        m_HistoryDisplay->SetDrawFrame(false);
        m_HistoryDisplay->SetKeepScrolledToEnd(true);
        m_HistoryDisplay->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_CHAT_LOG;
        m_HistoryDisplay->SetToolTipEnabled(true);
    }

    {
        Vector const position = {0.44f, 0.23f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_BtnCCClose = CreateButtonControl(BUTTON_FLAGS_NONE, "BtnCCClose",
                                           "Interface\\NeuroNet\\Inventory\\X.3db", nullptr,
                                           "ui_select_item", nullptr, &position, nullptr, &half,
                                           IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);
    }

    {
        UIPayloadTable payload;
        payload.Right = s_ChatBroadcastWidth;
        payload.Bottom = 0.05f;
        payload.RowCount = BROADCAST_ROWS;
        payload.ColumnCount = 1;
        m_BroadcastList = static_cast<CUIScrollTable*>(
            WinFactoryCreate("BroadcastList", "UIScrollTable", this, &payload));
    }
    if (m_BroadcastList != nullptr)
    {
        Vector const attachOffset = {s_ChatBroadcastX, CHAT_BROADCAST_Y, 0.0f};
        m_BroadcastList->SetAttachOffset(&attachOffset);
        m_BroadcastList->SetFrameColor(g_HUDChromeColorRGBA);
        m_BroadcastList->SetResizable(false, false);
        m_BroadcastList->SetLayoutFlag(true);
        m_BroadcastList->SetBorders(false, false, false, true);
        m_BroadcastList->SetRowHighlights(false);
        m_BroadcastList->SetTipMode(TABLE_TIP_ROW);
        m_BroadcastList->SetToolTipEnabled(true);
        m_BroadcastList->SetScrollBarGap(m_BroadcastList->GetScrollBarGap() * 4.0f);
        m_BroadcastList->SetCallback(ChatControlBroadcastCallback, this);
        ChatControlSeedRowPayloads(m_BroadcastList, BROADCAST_ROWS);
    }

    {
        UIPayloadTable payload;
        payload.Right = s_ChatPrivateWidth;
        payload.Bottom = 0.235f;
        payload.RowCount = PRIVATE_ROWS;
        payload.ColumnCount = PRIVATE_COLUMNS;
        m_PrivateList = static_cast<CUIScrollTable*>(
            WinFactoryCreate("PrivateList", "UIScrollTable", this, &payload));
    }
    if (m_PrivateList != nullptr)
    {
        Vector const attachOffset = {s_ChatPrivateX, s_ChatPrivateY, 0.0f};
        m_PrivateList->SetAttachOffset(&attachOffset);
        m_PrivateList->SetFrameColor(g_HUDChromeColorRGBA);
        m_PrivateList->SetResizable(false, false);
        m_PrivateList->SetLayoutFlag(true);
        m_PrivateList->SetDrawColumnLines(false);
        m_PrivateList->SetBorders(false, false, false, true);
        m_PrivateList->SetRowHighlights(false);
        m_PrivateList->SetCellMargins(2, 0);
        m_PrivateList->SetTipMode(TABLE_TIP_SINGLE);
        m_PrivateList->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_PLAYER_DATA;
        m_PrivateList->SetToolTipEnabled(true);
        m_PrivateList->SetScrollBarGap(m_PrivateList->GetScrollBarGap() * 4.0f);
        m_PrivateList->SetCallback(ChatControlPrivateCallback, this);
        ChatControlSeedRowPayloads(m_PrivateList, PRIVATE_ROWS);

        UIFastTableEdges edges;
        m_PrivateList->GetEdges(&edges);
        for (unsigned column = 0; column < PRIVATE_COLUMNS; ++column)
            edges.Cols[column] = CHAT_PRIVATE_COLUMN_EDGES[column];
        m_PrivateList->SetEdges(&edges);
    }

    // Through the private list's TRC.
    m_UpPipImage = m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\uppip.bmp");
    m_DownPipImage = m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\DownPip.bmp");
    m_GroupColorImage =
        m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\GroupColor.bmp");
    m_SystemColorImage =
        m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\SystemColor.bmp");
    m_InactiveColorImage =
        m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\InactiveColor.bmp");

    // The three titles sit a title height above their panels.
    {
        Vector const attachOffset = {s_ChatBroadcastX, CHAT_TITLE_HEIGHT + CHAT_BROADCAST_Y, 0.0f};
        m_BroadcastTitle = CreateRichTextWin("BroadcastTitle", 0.35f, CHAT_TITLE_HEIGHT, &attachOffset,
                                             RICH_TEXT_NO_AUTO_SCROLLBAR);
        CRDLRefNode ref(m_BroadcastTitleText);
        m_BroadcastTitle->AppendNode(ref);
    }
    {
        Vector const attachOffset = {-0.05f, CHAT_TITLE_HEIGHT + s_ChatHistoryY, 0.0f};
        m_HistoryTitle = CreateRichTextWin("HistoryTitle", 0.35f, CHAT_TITLE_HEIGHT, &attachOffset,
                                           RICH_TEXT_NO_AUTO_SCROLLBAR);
        CRDLRefNode ref(m_HistoryTitleText);
        m_HistoryTitle->AppendNode(ref);
    }
    {
        Vector const attachOffset = {s_ChatPrivateX, CHAT_TITLE_HEIGHT + s_ChatPrivateY, 0.0f};
        m_PrivateTitle = CreateRichTextWin("PrivateTitle", 0.35f, CHAT_TITLE_HEIGHT, &attachOffset,
                                           RICH_TEXT_NO_AUTO_SCROLLBAR);
        CRDLRefNode ref(m_PrivateTitleText);
        m_PrivateTitle->AppendNode(ref);
    }

    if (g_ChatChannelTable != nullptr)
    {
        m_Table = g_ChatChannelTable;
        RefreshAll();
    }
    // A second refresh runs unconditionally.
    RefreshAll();

    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);
    return true;
}

// Retail: 0x00467030
void CChatControl::Destroy()
{
    // The private list's text render context is fetched again for each image.
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_UpPipImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_DownPipImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_GroupColorImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_SystemColorImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_InactiveColorImage);
    CWinControl::Destroy();
}

// Retail: 0x00468260
void CChatControl::Update()
{
    if (m_Table != nullptr && m_TableGeneration != m_Table->Generation)
    {
        RefreshAll();
        m_TableGeneration = m_Table->Generation;
    }
    CWin3D::Update();
}

// Count the name and detail rows separately and reserve the private list's header.
// Retail: 0x00468310
void CChatControl::RefreshCounts()
{
    // CHAT_ID_NONE is skipped; a key with byte 2 set counts as a channel, otherwise as a player.
    unsigned players = 0;
    unsigned channels = 0;
    if (m_Table != nullptr)
    {
        for (ChatChannelTable::NameMap::const_iterator it = m_Table->Names.begin();
             it != m_Table->Names.end(); ++it)
        {
            unsigned const key = it->first;
            if (key == CHAT_ID_NONE.ID)
                continue;
            if (ChatKeyIsChannel(key))
                ++channels;
            else
                ++players;
        }
    }
    m_PrivateList->SetItemCount(players * PRIVATE_ROWS_PER_PLAYER, 1);
    m_BroadcastList->SetItemCount(channels, 0);
}

// Disabled channels keep their place in the scrolling list. Their rows show the inactive style
// and accept neither hover nor selection.
// Retail: 0x00465110
void CChatControl::FillBroadcast(int firstItem, unsigned visibleRows)
{
    if (m_Table == nullptr)
        return;

    ChatID const current = g_ChatInputTarget;     // read once

    // The channel entries.
    std::vector<ChatControlEntry> entries(m_Table->Names.size());
    int count = 0;
    for (ChatChannelTable::NameMap::const_iterator it = m_Table->Names.begin();
         it != m_Table->Names.end(); ++it)
    {
        unsigned const key = it->first;
        if (!ChatKeyIsChannel(key) || key == CHAT_ID_NONE.ID)
            continue;
        ChatControlEntry& entry = entries[(size_t)count];
        entry.Key = key;
        entry.Name = it->second;
        entry.Info = ChatControlInfoFor(m_Table, key);
        ++count;
    }

    m_BroadcastList->ClearSelection();

    unsigned row = 0;
    if (firstItem < count)
    {
        do
        {
            // Out of visible rows ends the whole function.
            if (row >= visibleRows)
                return;

            ChatControlEntry const& entry =
                entries[(size_t)firstItem + (size_t)row];
            UIFastTableCell* cell = nullptr;
            if (m_BroadcastList->GetCell(row, 0, &cell))
            {
                unsigned char enabled = 1;
                RenderDisplayList& text = cell->Source;
                RdlClear(text);
                {
                    CJustifyNode justify(TEXT_JUSTIFY_LEFT);
                    RdlAppendClone(text, justify);
                }

                unsigned tipIDs = 0;
                if (entry.Key == current.ID)
                {
                    CStyleNode style(TEXT_STYLE_ROW_SELECTED);
                    RdlAppendClone(text, style);
                }
                else
                {
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_PLAYER);
                        RdlAppendClone(text, style);
                    }
                    if (entry.Key == CHAT_ID_SYSTEM.ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                        RdlAppendClone(text, style);
                    }
                    else if (entry.Key == CHAT_ID_LOCAL.ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_LOCAL);
                        RdlAppendClone(text, style);
                    }
                    else if (entry.Key == CHAT_ID_GROUP.ID)
                    {
                        {
                            CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                            RdlAppendClone(text, style);
                        }
                        // The group channel is live only with group members.
                        if (g_ChatGroupControl != nullptr)
                            enabled = g_ChatGroupControl->GetGroupMembers().empty() ? 0 : 1;
                    }
                    else if (entry.Key == CHAT_ID_NONE.ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_CONSOLE);
                        RdlAppendClone(text, style);
                    }
                    else if (entry.Key == CHAT_ID_UNIVERSE.ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_UNIVERSE);
                        RdlAppendClone(text, style);
                    }
                    else
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_PLAYER);
                        RdlAppendClone(text, style);
                    }
                }

                if (entry.Key == CHAT_ID_SYSTEM.ID)
                    tipIDs = IDS_TIP_SYSTEM_CHAT_CHANNEL;
                else if (entry.Key == CHAT_ID_LOCAL.ID)
                    tipIDs = IDS_TIP_LOCAL_CHAT_CHANNEL;
                else if (entry.Key == CHAT_ID_GROUP.ID)
                    tipIDs = IDS_TIP_GROUP_CHAT_CHANNEL;
                else if (entry.Key == CHAT_ID_NONE.ID)
                    tipIDs = IDS_TIP_CONSOLE_CHAT_CHANNEL;
                ToolTipHoverInfo* const tip = m_BroadcastList->GetRowTip(row);
                if (tip != nullptr)
                    tip->IDsAlt = (int)tipIDs;

                if (!enabled)
                {
                    CStyleNode style(TEXT_STYLE_DISABLED);
                    RdlAppendClone(text, style);
                }
                {
                    CTextNode gap(CHAT_GAP, -1);
                    RdlAppendClone(text, gap);
                }
                if (enabled)
                {
                    if (entry.Key == CHAT_ID_SYSTEM.ID)
                    {
                        CImageNode image(m_SystemColorImage);
                        RdlAppendClone(text, image);
                    }
                    else if (entry.Key == CHAT_ID_GROUP.ID)
                    {
                        CImageNode image(m_GroupColorImage);
                        RdlAppendClone(text, image);
                    }
                }
                else
                {
                    CImageNode image(m_InactiveColorImage);
                    RdlAppendClone(text, image);
                }
                {
                    CTextNode gap(CHAT_GAP, -1);
                    RdlAppendClone(text, gap);
                }
                RdlAppendCopy(text, *entry.Name);

                UIFastTableRow* const tableRow = m_BroadcastList->GetRow(row);
                tableRow->Hoverable = enabled;
                tableRow->Selectable = enabled;
                tableRow->RowLine = 1;
                static_cast<CRowData*>(tableRow->Payload.Object)->ChatChannel = ChatID(entry.Key);
                if (entry.Key == current.ID)
                    m_BroadcastList->SelectRow(row);
                m_BroadcastList->InvalidateCell(row, 0);
            }
            ++row;
        } while (firstItem + (int)row < count);
    }

    // The rows past the last channel.
    for (; row < visibleRows; ++row)
    {
        m_BroadcastList->ClearCell(row, 0);
        UIFastTableRow* const tableRow = m_BroadcastList->GetRow(row);
        tableRow->Hoverable = 0;
        tableRow->Selectable = 0;
        tableRow->RowLine = 0;
    }
}

// Group the name and detail rows so either one selects the same player.
// Retail: 0x00465ab0
void CChatControl::RenderPrivateRow(unsigned row, ChatControlEntry const* entry, bool enabled)
{
    ChatID const current = g_ChatInputTarget;     // read once
    unsigned char const enabledByte = enabled ? 1 : 0;
    UIFastTableCell* cell = nullptr;

    // The name cell, spanning the row.
    if (m_PrivateList->GetCell(row, 0, &cell))
    {
        RenderDisplayList& text = cell->Source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_LEFT);
            RdlAppendClone(text, justify);
        }
        {
            CStyleNode style((unsigned short)(entry->Key == current.ID ? TEXT_STYLE_ROW_SELECTED : TEXT_STYLE_ROW));
            RdlAppendClone(text, style);
        }
        if (!enabled)
        {
            CStyleNode style(TEXT_STYLE_DISABLED);
            RdlAppendClone(text, style);
        }
        RdlAppendCopy(text, *entry->Name);
        m_PrivateList->SetCellSpanToEnd(row, 0, true);
        m_PrivateList->InvalidateCell(row, 0);
    }
    for (unsigned column = PRIVATE_COLUMN_GROUP; column < PRIVATE_COLUMNS; ++column)
    {
        if (m_PrivateList->GetCell(row, column, &cell))
            RdlClear(cell->Source);
    }

    {
        UIFastTableRow* const tableRow = m_PrivateList->GetRow(row);
        tableRow->Hoverable = enabledByte;
        tableRow->Selectable = enabledByte;
        tableRow->RowLine = 1;
        tableRow->GroupID = row;
        static_cast<CRowData*>(tableRow->Payload.Object)->ChatChannel = ChatID(entry->Key);
        if (entry->Key == current.ID)
            m_PrivateList->SelectRow(row);
    }

    // The detail row below.
    unsigned const detail = row + 1;
    UIFastTableRow* const detailRow = m_PrivateList->GetRow(detail);
    if (detailRow == nullptr)
        return;

    unsigned short const detailStyle =
        (unsigned short)(entry->Key == current.ID ? TEXT_STYLE_ROW_DETAIL_SELECTED
                                                             : TEXT_STYLE_ROW_DETAIL);
    wchar_t buffer[64];

    // The group column -- GroupID, or the "None" text when zero.
    if (m_PrivateList->GetCell(detail, PRIVATE_COLUMN_GROUP, &cell))
    {
        RenderDisplayList& text = cell->Source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(text, justify);
        }
        {
            CStyleNode style(detailStyle);
            RdlAppendClone(text, style);
        }
        if (entry->Info->GroupID != 0)
        {
            swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%u", entry->Info->GroupID);
            CTextNode value(buffer, -1);
            RdlAppendClone(text, value);
        }
        else
        {
            CRDLRefNode none(m_NoneText);
            RdlAppendClone(text, none);
        }
        m_PrivateList->SetCellSpanToEnd(detail, PRIVATE_COLUMN_GROUP, false);
        m_PrivateList->InvalidateCell(detail, PRIVATE_COLUMN_GROUP);
    }
    // The rank column.
    if (m_PrivateList->GetCell(detail, PRIVATE_COLUMN_RANK, &cell))
    {
        RenderDisplayList& text = cell->Source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(text, justify);
        }
        {
            CStyleNode style(detailStyle);
            RdlAppendClone(text, style);
        }
        swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%u", entry->Info->Rank);
        {
            CTextNode value(buffer, -1);
            RdlAppendClone(text, value);
        }
        m_PrivateList->SetCellSpanToEnd(detail, PRIVATE_COLUMN_RANK, false);
        m_PrivateList->InvalidateCell(detail, PRIVATE_COLUMN_RANK);
    }
    // The system column -- the system name, only while g_ChatSystemNameCache exists.
    if (m_PrivateList->GetCell(detail, PRIVATE_COLUMN_SYSTEM, &cell))
    {
        RenderDisplayList& text = cell->Source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(text, justify);
        }
        {
            CStyleNode style(detailStyle);
            RdlAppendClone(text, style);
        }
        if (g_ChatSystemNameCache != nullptr)
        {
            CRDLRefNode system(*ChatGetSystemName(entry->Info->SystemID));
            RdlAppendClone(text, system);
        }
        m_PrivateList->SetCellSpanToEnd(detail, PRIVATE_COLUMN_SYSTEM, false);
        m_PrivateList->InvalidateCell(detail, PRIVATE_COLUMN_SYSTEM);
    }

    detailRow->Hoverable = enabledByte;
    detailRow->Selectable = enabledByte;
    detailRow->RowLine = 0;
    detailRow->GroupID = row;
    static_cast<CRowData*>(detailRow->Payload.Object)->ChatChannel = ChatID(entry->Key);
}

// Keep the local player first and sort group members separately from other players.
// Retail: 0x004669c0
void CChatControl::FillPrivate(int firstItem, unsigned visibleRows)
{
    if (m_Table == nullptr)
        return;

    unsigned const ownKey = ChatIDForPlayer(GetPlayerConnectionID()).ID;
    unsigned const groupSize = (unsigned)g_ChatGroupControl->GetGroupMembers().size();

    // The others are placed from index groupSize + 1, and the group set can hold ids the name
    // map lacks. The buffer is sized for that worst case and zero-filled.
    std::vector<ChatControlEntry> entries(m_Table->Names.size() + groupSize + 1);
    for (size_t index = 0; index < entries.size(); ++index)
    {
        entries[index].Key = 0;
        entries[index].Name = nullptr;
        entries[index].Info = nullptr;
    }

    // Own entry at [0], group members from [1], the rest after the group block.
    int ownCount = 0;
    int groupCount = 0;
    int otherCount = 0;
    for (ChatChannelTable::NameMap::const_iterator it = m_Table->Names.begin();
         it != m_Table->Names.end(); ++it)
    {
        unsigned const key = it->first;
        if (ChatKeyIsChannel(key) || key == CHAT_ID_NONE.ID)
            continue;
        ChatControlEntry* entry = nullptr;
        if (key == ownKey)
        {
            entry = &entries[0];
            ++ownCount;
        }
        else if (g_ChatGroupControl->GetGroupMembers().find(key) != g_ChatGroupControl->GetGroupMembers().end())
        {
            entry = &entries[1 + (size_t)groupCount];
            ++groupCount;
        }
        else
        {
            entry = &entries[(size_t)groupSize + (size_t)otherCount + 1];
            ++otherCount;
        }
        entry->Key = key;
        entry->Name = it->second;
        entry->Info = ChatControlInfoFor(m_Table, key);
    }
    int const total = ownCount + groupCount + otherCount;

    // Sort the group block and the rest separately.
    ChatCompareFn const compare =
        m_SortAscending[m_SortColumn] != 0 ? CHAT_COMPARE_ASC[m_SortColumn] : CHAT_COMPARE_DESC[m_SortColumn];
    if (groupCount != 0)
        qsort(&entries[1], (size_t)groupCount, sizeof(ChatControlEntry), compare);
    if (otherCount != 0)
        qsort(&entries[(size_t)groupCount + 1], (size_t)otherCount,
              sizeof(ChatControlEntry), compare);

    // The header row. Its cells are not invalidated.
    for (unsigned column = 0; column < PRIVATE_COLUMNS; ++column)
    {
        UIFastTableCell* cell = nullptr;
        if (!m_PrivateList->GetCell(0, column, &cell))
            continue;
        RenderDisplayList& text = cell->Source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(text, justify);
        }
        bool const sorted = column == m_SortColumn;
        {
            CStyleNode style(sorted ? TEXT_STYLE_CHAT_HEADER_SORTED : TEXT_STYLE_CHAT_HEADER);
            RdlAppendClone(text, style);
        }
        {
            CRDLRefNode header(m_Headers[column]);
            RdlAppendClone(text, header);
        }
        if (sorted)
        {
            CImageNode pip(m_SortAscending[column] != 0 ? m_DownPipImage : m_UpPipImage);
            RdlAppendClone(text, pip);
        }
    }

    {
        UIFastTableRow* const headerRow = m_PrivateList->GetRow(0);
        headerRow->Hoverable = 0;
        headerRow->Selectable = 0;
    }
    m_PrivateList->ClearSelection();

    // Two table rows per entry from firstItem / 2.
    unsigned index = (unsigned)firstItem / PRIVATE_ROWS_PER_PLAYER;
    unsigned row = 1;
    while ((int)index < total)
    {
        if (m_PrivateList->GetRowEdges().empty() || row >= m_PrivateList->GetRowEdges().size())
            break;
        ChatControlEntry const* const entry = &entries[index];
        RenderPrivateRow(row, entry, entry->Key != ownKey);
        ++index;
        row += PRIVATE_ROWS_PER_PLAYER;
    }

    // The rows left, the first of them keeping its row line.
    unsigned char first = 1;
    for (; row < visibleRows; ++row)
    {
        for (unsigned column = 0; column < PRIVATE_COLUMNS; ++column)
            m_PrivateList->ClearCell(row, column);
        UIFastTableRow* const tableRow = m_PrivateList->GetRow(row);
        tableRow->Hoverable = 0;
        tableRow->Selectable = 0;
        tableRow->RowLine = first;
        first = 0;
    }

    // "Private Channels (N)".
    m_PrivateTitle->ClearContent();
    {
        CRDLRefNode ref(m_PrivateTitleText);
        m_PrivateTitle->AppendNode(ref);
    }
    wchar_t buffer[64];
    swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L" (%d)", total);
    {
        CTextNode count(buffer, -1);
        m_PrivateTitle->AppendNode(count);
    }
}

// Opening the panel replaces the recent messages with the full history until the panel closes.
// Retail: 0x00467f10
bool CChatControl::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    if (msg == WIN_MSG_SHOW)
    {
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->Placement.translation);
        RefreshAll();
        ShowAndActivate();
        m_HistoryDisplay->Update();
        m_HistoryDisplay->RebuildLayoutIfDirty();
        m_HistoryDisplay->ScrollToEnd();
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->HideAndDeactivate();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        if (m_Parent != nullptr)
            CWin3D::Reparent(this, nullptr);
        HideAndDeactivate();
        if (g_ChatMsgWinWanted)
        {
            if (g_ChatMsgWin != nullptr)
                g_ChatMsgWin->ShowAndActivate();
        }
        else if (g_ChatMsgWin != nullptr)
        {
            g_ChatMsgWin->HideAndDeactivate();
        }
        return true;
    }

    CUIScrollTable* const list = reinterpret_cast<CUIScrollTable*>((uintptr_t)param2);
    bool const ownList = list == m_BroadcastList || list == m_PrivateList;

    if (msg == WIN_MSG_SELECTION_CHANGED && ownList)
    {
        // The selected row's target, or the system channel.
        ChatID target = CHAT_ID_SYSTEM;
        unsigned selected = 0;
        if (list->GetSelectedRow(&selected))
        {
            CUIFastTableRefCounter* const payload = list->GetRow(selected)->Payload.Object;
            if (payload != nullptr)
                target = static_cast<CRowData*>(payload)->ChatChannel;
        }
        if (target.ID == g_ChatInputTarget.ID)
            return true;

        g_ChatInputTarget = target;
        CWin3D* const found = Win3DFindByName("CTID");
        if (found != nullptr)
        {
            CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(found);
            line->SetTarget(target);
            line->RebuildDisplay();
        }
        RefreshAll();
        return true;
    }
    if (msg == WIN_MSG_PRESS && ownList)
    {
        // A header click on the private list -- same column flips the direction, another
        // column becomes the sort column.
        if (list != m_PrivateList)
            return true;
        unsigned const column = param3 & PRESS_COLUMN_MASK;
        if ((param3 & PRESS_ROW_MASK) != 0 || column >= PRIVATE_COLUMNS)
            return true;
        if (column == m_SortColumn)
            m_SortAscending[column] = m_SortAscending[column] == 0 ? 1 : 0;
        else
            m_SortColumn = column;
        RefreshAll();
        return true;
    }
    if (msg == WIN_MSG_DOUBLE_CLICK && ownList)
        return true;

    return CWinControl::ProcessMessage(msg, param2, param3);
}

// Retail: 0x00468220
intptr_t CChatControl::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    if (msg == WIN_NOTIFY_CLICK && reinterpret_cast<CWinControl*>(control) == m_BtnCCClose)
    {
        NNMainButtonOnModalOpen();
        return 1;
    }
    return CWinControl::SetProperty(msg, control, param3);
}
