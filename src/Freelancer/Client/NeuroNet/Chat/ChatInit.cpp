// The core of the chat: messages, channels, names, notices and the opening of the chat windows.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#include "ChatInit.h"
#include "Interface/EventHandler.h"

#include "Core/Player.h"
#include "Common/EqObjArchetype.h"
#include "MsgWin.h"
#include "ChatTextInputDisplay.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "NeuroNet/NNGroupControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/WinFactory.h"
#include "Interface/Win3D.h"

#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <ctime>
#include <string>
#include <string.h>

const ChatID CHAT_ID_GROUP(ChatAddress::GROUP);
const ChatID CHAT_ID_LOCAL(ChatAddress::LOCAL);
const ChatID CHAT_ID_SYSTEM(ChatAddress::SYSTEM);
const ChatID CHAT_ID_UNIVERSE(ChatAddress::UNIVERSE);
const ChatID CHAT_ID_NONE(ChatAddress::CONSOLE);
const ChatID CHAT_ID_GROUP_INVITE(ChatAddress::GROUP_CONTROL);

ChatID g_ChatInputTarget;

float g_ChatInputWidth = 0.46f;
float g_ChatInputHeight = 0.065f;

namespace
{
    // Messages in the history.
    int s_ChatHistoryLines = 127;
    // The recent messages on the screen: how many and for how long.
    int s_ChatRecentLines = 33;
    int s_ChatDisplayTimeMs = 10000;
    bool s_ShowNewPlayerMessages = true;
    bool s_ShowDepartingPlayerMessages = true;
    float s_ChatInputY = -0.265f;
    int s_ChatInputMaxChars = 127;
    // [Chat] notice_colour also replaces the flags in the low byte.
    TextRenderAttributes s_ChatStyleAttrsNotice = {0x1d1dbf01u};

    const DecompExtended::Key CHAT_KEYS[] = {
        DecompExtended::Colour("Chat", "notice_colour", &s_ChatStyleAttrsNotice.Packed,
                             DecompExtended::Rgb(191, 29, 29), DecompExtended::COLOUR_XRGB,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of the chat notices, such as the joining and departing "
                             "player messages."),
        DecompExtended::Int("Chat", "history_lines", &s_ChatHistoryLines, 127,
                          DecompExtended::SIDE_CLIENT, "messages",
                          "Number of chat messages the chat history keeps; a new message "
                          "replaces the oldest. Every entry is allocated at startup, and the "
                          "store needs at least one.")
            .Range(1.0, 1024.0),
        DecompExtended::Int("Chat", "recent_lines", &s_ChatRecentLines, 33,
                          DecompExtended::SIDE_CLIENT, "messages",
                          "Maximum messages visible in recent chat, capped "
                          "at history_lines. Set to 0 to hide recent chat.")
            .Range(0.0, 1024.0),
        DecompExtended::Int("Chat", "display_time", &s_ChatDisplayTimeMs, 10000,
                          DecompExtended::SIDE_CLIENT, "ms",
                          "Time a message stays in the recent chat on screen; message times "
                          "count in whole seconds.")
            .Range(0.0, 86400000.0),
        DecompExtended::Bool("Chat", "show_new_player_messages", &s_ShowNewPlayerMessages, true,
                           DecompExtended::SIDE_CLIENT,
                           "A chat notice names each player who joins the server."),
        DecompExtended::Bool("Chat", "show_departing_player_messages",
                           &s_ShowDepartingPlayerMessages, true, DecompExtended::SIDE_CLIENT,
                           "A chat notice names each player who leaves the server."),
        DecompExtended::Float("Chat", "input_y", &s_ChatInputY, -0.265f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Vertical position of the chat input line on the screen."),
        DecompExtended::Float("Chat", "input_width", &g_ChatInputWidth, 0.46f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Width of the chat input line; the line stays centred.")
            .AtLeast(0.0),
        DecompExtended::Float("Chat", "input_height", &g_ChatInputHeight, 0.065f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Height of the chat input line.")
            .AtLeast(0.0),
        DecompExtended::Int("Chat", "input_max_chars", &s_ChatInputMaxChars, 127,
                          DecompExtended::SIDE_CLIENT, "characters",
                          "Maximum characters per chat message. The server stores the "
                          "sender's name and message together in a 1024-byte buffer.")
            .Range(1.0, 400.0),
    };

    DecompExtended::Registration s_ChatKeysRegistration(CHAT_KEYS);

    // The low byte has the flags, the other three the colour (flags | RGB << 8).
    TextRenderAttributes s_ChatStyleAttrs_d5ec = {0xffffff10};
    TextRenderAttributes s_ChatStyleAttrsConsole = {0x1dbf3b16u};
    TextRenderAttributes s_ChatStyleAttrsUniverse = {0xffffff00};
    TextRenderAttributes s_ChatStyleAttrsSystem = {0xe0c38700};
    TextRenderAttributes s_ChatStyleAttrsLocal = {0x1dbf3b00u};
    TextRenderAttributes s_ChatStyleAttrsPlayer = {0x1dbf3b02u};
    TextRenderAttributes s_ChatStyleAttrs_e784 = {0xffffff01};
    TextRenderAttributes s_ChatStyleAttrsGroup = {0xfd7eff00};
    TextRenderAttributes s_ChatStyleAttrs_66b7 = {0x52eaf501u};
    TextRenderAttributes s_ChatStyleAttrs_2b34 = {0x52eaf506u};
    TextRenderAttributes s_ChatStyleAttrs_66ac = {0xffffff00};
    TextRenderAttributes s_ChatStyleAttrsButton = {0xe0c38708};
    TextRenderAttributes s_ChatStyleAttrsScreenTitle = {0xe0c38718};
    TextRenderAttributes s_ChatStyleAttrsScreenSubtitle = {0xe0c38718};
    TextRenderAttributes s_ChatStyleAttrsColumnHeader = {0xe0c38708};
    TextRenderAttributes s_ChatStyleAttrsColumnHeaderSorted = {0x52eaf508u};
    TextRenderAttributes s_ChatStyleAttrsRow = {0xe0c38700};
    TextRenderAttributes s_ChatStyleAttrsRowSelected = {0x52eaf500u};
    TextRenderAttributes s_ChatStyleAttrsDisabled = {0xb6b6b600};
    TextRenderAttributes s_ChatStyleAttrsRowDetail = {0xe0c38708};
    TextRenderAttributes s_ChatStyleAttrsRowDetailSelected = {0x52eaf508u};
    TextRenderAttributes s_ChatStyleAttrs_867f = {0xb6b6b608};
    TextRenderAttributes s_ChatStyleAttrsBody = {0xe0c38700};
    TextRenderAttributes s_ChatStyleAttrs_686c = {0xe0c38728};
    TextRenderAttributes s_ChatStyleAttrsCardTitle = {0xe0c38701};

    constexpr unsigned long TEXT_ATTRS_FLAGS = 0xff;
    constexpr int TEXT_ATTRS_COLOUR_SHIFT = 8;
    constexpr unsigned long PACKED_RGB = 0x00ffffff;
    constexpr unsigned ALL_TEXT_ATTRS = 0xffffffff;

    // Replaces the colour and keeps the flags.
    void ChatStyleTakeColor(TextRenderAttributes& attrs, ColorRGBA8 const& colour)
    {
        attrs.Packed = (attrs.Packed & TEXT_ATTRS_FLAGS) |
                       ((PackRGBA(colour) & PACKED_RGB) << TEXT_ATTRS_COLOUR_SHIFT);
    }
} // namespace

// Retail: 0x00468c20
void ChatRegisterTextStyles()
{
    StyleCollection::SetStyle(0xd5ec, s_ChatStyleAttrs_d5ec);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_CONSOLE, s_ChatStyleAttrsConsole);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_UNIVERSE, s_ChatStyleAttrsUniverse);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_SYSTEM, s_ChatStyleAttrsSystem);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_LOCAL, s_ChatStyleAttrsLocal);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_PLAYER, s_ChatStyleAttrsPlayer);
    StyleCollection::SetStyle(0xe784, s_ChatStyleAttrs_e784);
    StyleCollection::SetStyle(TEXT_STYLE_NOTICE, s_ChatStyleAttrsNotice);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_GROUP, s_ChatStyleAttrsGroup);
    StyleCollection::SetStyle(0x66b7, s_ChatStyleAttrs_66b7);
    StyleCollection::SetStyle(0x2b34, s_ChatStyleAttrs_2b34);
    StyleCollection::SetStyle(0x66ac, s_ChatStyleAttrs_66ac);
    StyleCollection::SetStyle(TEXT_STYLE_BUTTON, s_ChatStyleAttrsButton);
    StyleCollection::SetStyle(TEXT_STYLE_SCREEN_TITLE, s_ChatStyleAttrsScreenTitle);
    StyleCollection::SetStyle(TEXT_STYLE_SCREEN_SUBTITLE, s_ChatStyleAttrsScreenSubtitle);
    StyleCollection::SetStyle(TEXT_STYLE_COLUMN_HEADER, s_ChatStyleAttrsColumnHeader);
    StyleCollection::SetStyle(TEXT_STYLE_COLUMN_HEADER_SORTED, s_ChatStyleAttrsColumnHeaderSorted);
    StyleCollection::SetStyle(TEXT_STYLE_ROW, s_ChatStyleAttrsRow);
    StyleCollection::SetStyle(TEXT_STYLE_ROW_SELECTED, s_ChatStyleAttrsRowSelected);
    StyleCollection::SetStyle(TEXT_STYLE_DISABLED, s_ChatStyleAttrsDisabled);
    StyleCollection::SetStyle(TEXT_STYLE_ROW_DETAIL, s_ChatStyleAttrsRowDetail);
    StyleCollection::SetStyle(TEXT_STYLE_ROW_DETAIL_SELECTED, s_ChatStyleAttrsRowDetailSelected);
    StyleCollection::SetStyle(0x867f, s_ChatStyleAttrs_867f);

    // These styles follow [Interface] hud_colour.
    ColorRGBA8 const chrome = g_HUDChromeColorRGBA;
    ChatStyleTakeColor(s_ChatStyleAttrsBody, chrome);
    StyleCollection::SetStyle(TEXT_STYLE_BODY, s_ChatStyleAttrsBody);
    StyleCollection::SetStyle(TEXT_STYLE_PAGE_BODY, s_ChatStyleAttrsBody);
    ChatStyleTakeColor(s_ChatStyleAttrs_686c, chrome);
    StyleCollection::SetStyle(0x686c, s_ChatStyleAttrs_686c);
    ChatStyleTakeColor(s_ChatStyleAttrsCardTitle, chrome);
    StyleCollection::SetStyle(TEXT_STYLE_CARD_TITLE, s_ChatStyleAttrsCardTitle);
    ChatStyleTakeColor(s_ChatStyleAttrsBody, g_NNPaletteAmber);
    StyleCollection::SetStyle(TEXT_STYLE_BODY_HIGHLIGHT, s_ChatStyleAttrsBody);

    RenderDisplayList style;
    {
        TextRenderAttributes attrs;
        attrs.Packed = 0xe0c38708;
        CTRANode tra(attrs, ALL_TEXT_ATTRS, 0);
        RdlAppendClone(style, tra);
    }
    {
        CJustifyNode justify(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(style, justify);
    }
    StyleCollection::SetStyle(TEXT_STYLE_LIST, style);
}

ChatMessageStore* g_ChatMessageStore = nullptr;
ChatDisplaySnapshot* g_ChatAllMessages = nullptr;
ChatDisplaySnapshot* g_ChatRecentMessages = nullptr;
std::map<unsigned, RenderDisplayList*>* g_ChatSystemNameCache = nullptr;
std::map<unsigned, RenderDisplayList*>* g_ChatShipArchNameCache = nullptr;
std::map<unsigned, RenderDisplayList*>* g_ChatBaseNameCache = nullptr;
ChatChannelTable* g_ChatChannelTable = nullptr;
CMsgWin* g_ChatMsgWin = nullptr;
CNNGroupControl* g_ChatGroupControl = nullptr;
bool g_ChatMsgWinWanted = false;

RenderDisplayList g_ChatPrefixNewPlayer;
RenderDisplayList g_ChatPrefixDepartingPlayer;
RenderDisplayList g_ChatPrefixNewAffiliation;
RenderDisplayList g_ChatPrefixLostAffiliation;

std::string g_ChatImageRoot;

namespace
{
    RenderDisplayList s_ChatServerMotd;
    int s_ChatServerMotdVersion = 0;

    // clock() in whole seconds, as milliseconds.
    int ChatNowMsRounded()
    {
        int const ticks = (int)clock();
        return (ticks / 1000) * 1000;
    }

    void ChatNotice(int line, char const* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, line, message);
    }

    // debugText replaces the string when it cannot be loaded.
    void BuildPrefix(RenderDisplayList& prefix, unsigned ids, wchar_t const* debugText)
    {
        CStyleNode style(TEXT_STYLE_NOTICE);
        RdlAppendNode(prefix, style.Clone());
        LoadIDsTextIntoRdl(ids, prefix, debugText);
    }

    // Retail: 0x00469d20
    void DestroyNameCache(std::map<unsigned, RenderDisplayList*>*& cache)
    {
        if (cache == nullptr)
            return;
        for (auto& [key, line] : *cache)
        {
            delete line;
            line = nullptr;
        }
        delete cache;
        cache = nullptr;
    }

    RenderDisplayList* CacheFindName(std::map<unsigned, RenderDisplayList*>& cache, unsigned id)
    {
        std::map<unsigned, RenderDisplayList*>::iterator const found = cache.find(id);
        if (found != cache.end())
            return found->second;
        return nullptr;
    }

    // Adds the name to the cache, "????" without an object or string.
    RenderDisplayList* CacheNewName(std::map<unsigned, RenderDisplayList*>& cache, unsigned id,
                                    RenderDisplayList* name, bool haveIDs, unsigned ids)
    {
        if (!haveIDs || !LoadIDsIntoRdl(ids, *name))
        {
            RdlClear(*name);
            CTextPtrNode unknown(L"????", -1);
            RdlAppendNode(*name, unknown.Clone());
        }
        cache[id] = name;
        return name;
    }

    void AppendMessageLine(RenderDisplayList& display, RenderDisplayList& body)
    {
        CRDLRefNode ref(body);
        RdlAppendNode(display, ref.Clone());
        CParagraphNode para;
        RdlAppendNode(display, para.Clone());
    }

    void PostNotice(RenderDisplayList& prefix, wchar_t const* name)
    {
        ChatMessageEntry* const entry = ChatAcquireEntry();
        CRDLRefNode ref(prefix);
        RdlAppendNode(entry->Body, ref.Clone());
        CTextNode text(name, -1);
        RdlAppendNode(entry->Body, text.Clone());
        ChatCommitEntries();
    }
} // namespace

ChatMessageEntry* ChatScratchEntry()
{
    static ChatMessageEntry scratch;
    return &scratch;
}

// Retail: 0x00468a80
ChatMessageEntry* ChatAcquireEntry()
{
    ChatMessageEntry* const scratch = ChatScratchEntry();
    if (g_ChatMessageStore != nullptr)
        return g_ChatMessageStore->Acquire();
    return scratch;
}

void ChatCommitEntries()
{
    if (g_ChatMessageStore == nullptr)
        return;
    g_ChatMessageStore->RebuildAll();
    g_ChatMessageStore->RebuildRecent();
}

ChatChannelTable::ChatChannelTable()
    : Generation(0)
{
}

// Retail: 0x00469e60
ChatChannelTable::~ChatChannelTable()
{
    for (auto& [key, name] : Names)
    {
        delete name;
    }
}

// Retail: 0x0045f860
void ChatChannelTable::AddChannel(ChatID id, RenderDisplayList const& name)
{
    NameMap::iterator it = Names.find(id.ID);
    if (it == Names.end())
    {
        RenderDisplayList* const copy = new RenderDisplayList();
        RdlAppendCopy(*copy, name);
        Names[id.ID] = copy;
        ChatPlayerInfo& info = PlayerInfo[id.ID];
        info.GroupID = 0;
        info.Rank = 0;
        info.SystemID = 0;
        ++Generation;
        ChatNotice(__LINE__, "Channel add successful.\n");
        return;
    }

    ChatNotice(__LINE__, "Channel add attempted on existing channel. Modifying instead.\n");
    RenderDisplayList* const existing = Names[id.ID];
    RdlClear(*existing);
    RdlAppendCopy(*existing, name);
    ChatPlayerInfo& info = PlayerInfo[id.ID];
    info.GroupID = 0;
    info.Rank = 0;
    info.SystemID = 0;
    ++Generation;
}

// Retail: 0x0045fb40
void ChatChannelTable::RemovePlayerChannels()
{
    NameMap::iterator it = Names.begin();
    while (it != Names.end())
    {
        unsigned const key = it->first;
        if (((key >> CHANNEL_SHIFT) & CHANNEL_BYTE) != 0 || key == CHAT_ID_NONE.ID)
        {
            ++it;
            continue;
        }
        PlayerInfo.erase(key);
        delete it->second;
        it = Names.erase(it);
    }
    ++Generation;
}

RenderDisplayList* ChatChannelTable::FindName(ChatID id) const
{
    NameMap::const_iterator it = Names.find(id.ID);
    if (it == Names.end())
        return nullptr;
    return it->second;
}

ChatPlayerInfo* ChatChannelTable::FindPlayerInfo(ChatID id)
{
    std::map<unsigned, ChatPlayerInfo>::iterator it = PlayerInfo.find(id.ID);
    if (it == PlayerInfo.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x004699d0
ChatMessageStore::ChatMessageStore(int capacity, int maxCount, int maxAgeMs)
    : LastClockMs(0)
    , MaxAgeMs(maxAgeMs)
    , MaxCount(maxCount)
{
    for (int index = 0; index < capacity; ++index)
        Free.push_back(new ChatMessageEntry());
}

// Retail: 0x004688b0
ChatMessageStore::~ChatMessageStore()
{
    for (ChatMessageEntry* const entry : Active)
    {
        RdlClear(entry->Body);
        Free.push_back(entry);
    }
    Active.clear();
    RebuildAll();
    RebuildRecent();
    for (ChatMessageEntry* const entry : Free)
        delete entry;
    Free.clear();
}

// Retail: 0x0046a300
void ChatMessageStore::RecycleOldest()
{
    if (Active.empty())
        return;
    ChatMessageEntry* const oldest = Active.front();
    RdlClear(oldest->Body);
    oldest->TimestampMs = 0;
    Free.push_back(oldest);
    Active.pop_front();
    RebuildAll();
    RebuildRecent();
}

// When all entries are in use, the oldest message is removed.
// Retail: 0x004683b0
ChatMessageEntry* ChatMessageStore::Acquire()
{
    // Free cannot be empty here, because every entry is in one of the two lists.
    if (Free.empty() && !Active.empty())
        RecycleOldest();
    ChatMessageEntry* const entry = Free.front();
    RdlClear(entry->Body);
    entry->TimestampMs = ChatNowMsRounded();
    Free.pop_front();
    Active.push_back(entry);
    return entry;
}

// A MaxCount of -1 hides all messages.
// Retail: 0x004684e0
void ChatMessageStore::RebuildRecent()
{
    // From the newest message back.
    int const nowMs = ChatNowMsRounded();
    LastClockMs = nowMs;

    int kept = 0;
    std::list<ChatMessageEntry*>::reverse_iterator it = Active.rbegin();
    for (; it != Active.rend(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        unsigned const age = (unsigned)(nowMs - entry->TimestampMs);
        if ((unsigned)MaxAgeMs < age || MaxCount < kept)
            break;
        LastClockMs = entry->TimestampMs;
        ++kept;
    }

    if (kept < 1 && Recent.Display.GetCount() == 0)
        return;
    RdlClear(Recent.Display);
    ++Recent.Generation;
    for (std::list<ChatMessageEntry*>::iterator fwd = it.base(); fwd != Active.end(); ++fwd)
        AppendMessageLine(Recent.Display, (*fwd)->Body);
}

// Retail: 0x004686e0
void ChatMessageStore::RebuildAll()
{
    RdlClear(All.Display);
    for (ChatMessageEntry* const entry : Active)
        AppendMessageLine(All.Display, entry->Body);
    ++All.Generation;
}

bool ChatMessageStore::Discard(ChatMessageEntry* entry)
{
    for (std::list<ChatMessageEntry*>::iterator it = Active.begin(); it != Active.end(); ++it)
    {
        if (*it != entry)
            continue;
        RdlClear(entry->Body);
        entry->TimestampMs = 0;
        Free.push_back(entry);
        Active.erase(it);
        return true;
    }
    return false;
}

void ChatMessageStore::DiscardAll()
{
    for (ChatMessageEntry* const entry : Active)
    {
        RdlClear(entry->Body);
        entry->TimestampMs = 0;
        Free.push_back(entry);
    }
    Active.clear();
    RebuildAll();
    RebuildRecent();
}

// Retail: 0x004690c0
void ChatInit()
{
    g_ChatImageRoot.assign("Interface\\NeuroNet\\Chat\\");

    g_ChatSystemNameCache = new std::map<unsigned, RenderDisplayList*>();
    g_ChatShipArchNameCache = new std::map<unsigned, RenderDisplayList*>();
    g_ChatBaseNameCache = new std::map<unsigned, RenderDisplayList*>();

    // MaxCount is the last index, not the number of messages.
    g_ChatMessageStore = new ChatMessageStore(s_ChatHistoryLines, s_ChatRecentLines - 1,
                                               s_ChatDisplayTimeMs);
    g_ChatAllMessages = &g_ChatMessageStore->All;
    g_ChatRecentMessages = &g_ChatMessageStore->Recent;
    g_ChatInputTarget = CHAT_ID_SYSTEM;

    BuildPrefix(g_ChatPrefixNewPlayer, IDS_MP_NEW_PLAYER_COLON, L"DEBUG - New player:");
    BuildPrefix(g_ChatPrefixDepartingPlayer, IDS_DEPARTING_PLAYER, L"DEBUG - Departing player:");
    BuildPrefix(g_ChatPrefixNewAffiliation, IDS_NEW_AFFILIATION, L"DEBUG - New affiliation:");
    BuildPrefix(g_ChatPrefixLostAffiliation, IDS_LOST_AFFILIATION, L"DEBUG - Lost affiliation:");

    g_ChatChannelTable = new ChatChannelTable();

    {
        RenderDisplayList label;
        if (LoadIDsIntoRdl(IDS_SYSTEM_CHANNEL, label))
            g_ChatChannelTable->AddChannel(CHAT_ID_SYSTEM, label);
    }
    {
        RenderDisplayList label;
        if (LoadIDsIntoRdl(IDS_GROUP_CHANNEL, label))
            g_ChatChannelTable->AddChannel(CHAT_ID_GROUP, label);
    }
    {
        RenderDisplayList label;
        if (LoadIDsIntoRdl(IDS_CONSOLE_CHANNEL, label))
            g_ChatChannelTable->AddChannel(CHAT_ID_NONE, label);
    }

    g_ChatGroupControl = static_cast<CNNGroupControl*>(
        WinFactoryCreate("NN_GroupControl", "NN_GroupControl", nullptr, nullptr));
    if (g_ChatGroupControl != nullptr)
    {
        Vector const position = {0.0f, 0.0f, -1.0f};
        g_ChatGroupControl->SetPosition(&position);
        g_ChatGroupControl->HideAndDeactivate();
    }
}

// Retail: 0x00469b30
void ChatShutdown()
{
    if (g_ChatGroupControl != nullptr)
    {
        CWin3D::DeleteTree(g_ChatGroupControl);
        g_ChatGroupControl = nullptr;
    }
    if (g_ChatMsgWin != nullptr)
    {
        CWin3D::DeleteTree(g_ChatMsgWin);
        g_ChatMsgWin = nullptr;
    }
    if (g_ChatChannelTable != nullptr)
    {
        delete g_ChatChannelTable;
        g_ChatChannelTable = nullptr;
    }
    if (g_ChatMessageStore != nullptr)
    {
        delete g_ChatMessageStore;
        g_ChatMessageStore = nullptr;
        g_ChatAllMessages = nullptr;
        g_ChatRecentMessages = nullptr;
    }
    DestroyNameCache(g_ChatSystemNameCache);
    DestroyNameCache(g_ChatShipArchNameCache);
    DestroyNameCache(g_ChatBaseNameCache);
}

// A message that cannot be decoded is not shown.
// Retail: 0x0046a150
void ChatDispatchIncoming(ChatID sender, void const* buffer, unsigned sizeBytes)
{
    if (sender.ID == CHAT_ID_GROUP_INVITE.ID)
    {
        if (g_ChatGroupControl != nullptr)
            g_ChatGroupControl->HandleInviteMessage(buffer, sizeBytes);
        return;
    }

    ChatMessageEntry* const entry = ChatAcquireEntry();

    CBinaryRDLReader reader;
    if (!reader.ReadBuffer(entry->Body, static_cast<char const*>(buffer), sizeBytes))
    {
        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->Discard(entry);
        ChatNotice(__LINE__, "Failed to decode a chat message!\n");
        return;
    }
    ChatCommitEntries();
}

// Retail: 0x0046aa10
void ChatPlayerJoined(wchar_t const* name, unsigned playerID, bool notify)
{
    if (g_ChatChannelTable != nullptr)
    {
        RenderDisplayList label;
        CTextNode text(name, -1);
        RdlAppendNode(label, text.Clone());
        g_ChatChannelTable->AddChannel(ChatIDForPlayer(playerID), label);
    }
    if (!notify || !s_ShowNewPlayerMessages)
        return;

    ChatMessageEntry* const entry = ChatAcquireEntry();
    CRDLRefNode ref(g_ChatPrefixNewPlayer);
    RdlAppendNode(entry->Body, ref.Clone());
    CTextNode text(name, -1);
    RdlAppendNode(entry->Body, text.Clone());
    ChatCommitEntries();
}

// Retail: 0x0046aeb0
void ChatPlayerLeft(unsigned playerID, bool notify)
{
    ChatID const key = ChatIDForPlayer(playerID);
    ChatChannelTable* const table = g_ChatChannelTable;
    if (table == nullptr)
        return;
    ChatChannelTable::NameMap::iterator const it = table->Names.find(key.ID);
    if (it == table->Names.end())
        return;
    RenderDisplayList* const name = it->second;

    if (notify && s_ShowDepartingPlayerMessages)
    {
        ChatMessageEntry* const entry = ChatAcquireEntry();
        CRDLRefNode ref(g_ChatPrefixDepartingPlayer);
        RdlAppendNode(entry->Body, ref.Clone());
        RdlAppendCopy(entry->Body, *name);
        ChatCommitEntries();
    }

    table->PlayerInfo.erase(key.ID);
    delete name;
    table->Names.erase(it);
    ++table->Generation;
}

// Retail: 0x0046ad60
void ChatSetPlayerGroupID(unsigned playerID, unsigned value)
{
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->GroupID = value;
    ++g_ChatChannelTable->Generation;
}

// Retail: 0x0046add0
void ChatSetPlayerRank(unsigned playerID, unsigned rank)
{
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->Rank = rank;
    ++g_ChatChannelTable->Generation;
}

// Retail: 0x0046ae40
void ChatSetPlayerSystemID(unsigned playerID, unsigned value)
{
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->SystemID = value;
    ++g_ChatChannelTable->Generation;
}

// Retail: 0x0046b400
RenderDisplayList* ChatFindPlayerName(unsigned playerID)
{
    // playerID is used as the chat id, because both are the same number for a player.
    return g_ChatChannelTable->FindName(ChatID(playerID));
}

// Retail: 0x0046a4d0
void ChatPostLostAffiliation(wchar_t const* name)
{
    PostNotice(g_ChatPrefixLostAffiliation, name);
}

// Retail: 0x0046a770
void ChatPostNewAffiliation(wchar_t const* name)
{
    PostNotice(g_ChatPrefixNewAffiliation, name);
}

// Not in Freelancer 1.1: a plugin can switch the chat on in single player.
namespace
{
    bool s_ChatInSinglePlayer = false;
} // namespace

void ChatSetInSinglePlayer(bool enabled)
{
    s_ChatInSinglePlayer = enabled;
}

bool ChatWindowAllowed()
{
    return !SinglePlayer() || s_ChatInSinglePlayer;
}

// Retail: 0x0046a480
bool ChatIsInputOpen()
{
    return Win3DFindByName("CTID") != nullptr;
}

// Retail: 0x0046a3c0
void ChatSetInputOpen(bool open)
{
    CWin3D* input = Win3DFindByName("CTID");
    if (open)
    {
        if (input == nullptr)
        {
            input = WinFactoryCreate("CTID", "ChatTextInputDisplay", nullptr, nullptr);
            if (input == nullptr)
                return;
            Vector const position = {g_ChatInputWidth * -0.5f, s_ChatInputY, -1.0f};
            input->SetPosition(&position);
        }
        CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
        line->SetCloseAfterSend(true);
        line->SetTarget(g_ChatInputTarget);
        line->Activate();
        line->SetMaxLength(s_ChatInputMaxChars);
        line->SetLayoutFlag(true);
        line->SetKeepScrolledToEnd(true);
        return;
    }
    if (input != nullptr)
    {
        CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
        line->ClearText();
        line->Deactivate(true);
    }
}

namespace
{
    class CChatCommandHandler : public CEventHandler
    {
    public:
        CChatCommandHandler();
        ~CChatCommandHandler();

        bool OnEvent(unsigned msgID) override;

    };

    // Retail: 0x0046a0c0
    CChatCommandHandler::CChatCommandHandler()
    {
        RegisterEvent(USER_CHAT);
    }

    // Retail: 0x0046a140
    CChatCommandHandler::~CChatCommandHandler()
    {
    }

    // Retail: 0x0046a110
    bool CChatCommandHandler::OnEvent(unsigned msgID)
    {
        if (msgID != USER_CHAT)
            return false;
        if (!ChatWindowAllowed())
            return false;
        if (!g_ChatMsgWinWanted)
            return false;
        ChatSetInputOpen(true);
        return true;
    }

    CChatCommandHandler s_ChatCommandHandler;
} // namespace

namespace
{
    void ChatResetMultiplayerState()
    {
        if (SinglePlayer())
            return;

        CNNGroupControl* const group = g_ChatGroupControl;
        if (group != nullptr)
        {
            group->ClearMembersAndRequests();
            group->RefreshRequestDisplay();
        }
        if (g_ChatChannelTable != nullptr)
            g_ChatChannelTable->RemovePlayerChannels();

        g_ChatMsgWinWanted = false;
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->HideAndDeactivate();

        ChatSetInputOpen(false);

        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->DiscardAll();

        g_ChatInputTarget = CHAT_ID_SYSTEM;
        CWin3D* const input = Win3DFindByName("CTID");
        if (input != nullptr)
        {
            CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
            line->SetTarget(g_ChatInputTarget);
            line->RebuildDisplay();
        }
    }
} // namespace

// Retail: 0x0046b170
void ChatResetForDisconnect()
{
    ChatResetMultiplayerState();
}

// Retail: 0x0046b2b0
void ChatResetForConnect()
{
    ChatResetMultiplayerState();
}

// Retail: 0x0046b500
void ChatGroupTradeRequestReceived(unsigned shipID)
{
    if (g_ChatGroupControl != nullptr)
        g_ChatGroupControl->AddTradeRequest(shipID);
}

// Retail: 0x0046b520
void ChatGroupTradeRequestRemoved(unsigned shipID)
{
    CNNGroupControl* const group = g_ChatGroupControl;
    if (group == nullptr)
        return;
    group->RemoveTradeRequest(shipID);
}

// Retail: 0x0046b0f0
void ChatSetServerMotd(const wchar_t* text)
{
    RdlClear(s_ChatServerMotd);
    AppendTextAsRdl(text, (unsigned int)wcslen(text), s_ChatServerMotd, false);
    ++s_ChatServerMotdVersion;
}

// Retail: 0x0046b6a0
RenderDisplayList* ChatGetSystemName(unsigned systemID)
{
    RenderDisplayList* const cached = CacheFindName(*g_ChatSystemNameCache, systemID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Universe::ISystem const* const system = Universe::GetSystem(systemID);
    return CacheNewName(*g_ChatSystemNameCache, systemID, name, system != nullptr,
                        system != nullptr ? (unsigned)system->GetStridName() : 0);
}

// Retail: 0x0046b6c0
RenderDisplayList* ChatGetShipArchName(unsigned shipArchID)
{
    RenderDisplayList* const cached = CacheFindName(*g_ChatShipArchNameCache, shipArchID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Archetype::CShipArchetype* const ship = Archetype::GetShip(shipArchID);
    return CacheNewName(*g_ChatShipArchNameCache, shipArchID, name, ship != nullptr,
                        ship != nullptr ? (unsigned)ship->IDsName : 0);
}

// Retail: 0x0046b890
RenderDisplayList* ChatGetBaseName(unsigned baseID)
{
    RenderDisplayList* const cached = CacheFindName(*g_ChatBaseNameCache, baseID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Universe::IBase* const base = Universe::GetBase(baseID);
    return CacheNewName(*g_ChatBaseNameCache, baseID, name, base != nullptr,
                        base != nullptr ? (unsigned)base->StridName : 0);
}

// Retail: 0x0046b0d0
RenderDisplayList* ChatGetServerMotdRdl()
{
    return &s_ChatServerMotd;
}

// Retail: 0x0046b0e0
int ChatGetServerMotdVersion()
{
    return s_ChatServerMotdVersion;
}
