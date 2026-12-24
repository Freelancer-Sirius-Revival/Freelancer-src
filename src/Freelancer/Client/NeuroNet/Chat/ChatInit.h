// The core of the chat: the messages, the channels with the names of the players, the caches of
// names and the two chat windows.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#pragma once

// ChatInit creates the objects of this file and ChatShutdown deletes them. A chat address is a
// ChatID: the low word is the id of a player or channel, and byte 2 is 1 for a channel.

#include "Server/IServerTypes.h"
#include "Common/RenderDisplayList.h"
#include "NeuroNet/TextStyles.h"

#include <functional>
#include <list>
#include <map>
#include <memory>
#include <string>

class CMsgWin;
class CNNGroupControl;
class CRichTextWin;

// {low word, byte 2}
extern const ChatID CHAT_ID_GROUP;         // {3, 1}
extern const ChatID CHAT_ID_LOCAL;         // {2, 1}
extern const ChatID CHAT_ID_SYSTEM;        // {1, 1}
extern const ChatID CHAT_ID_UNIVERSE;      // {0, 1}
extern const ChatID CHAT_ID_NONE;          // {0, 0}, the console
extern const ChatID CHAT_ID_GROUP_INVITE;  // {4, 1}, control messages of a group

// Registers the styles of TextStyles.h.
void ChatRegisterTextStyles();

// The folder of the chat textures.
extern std::string g_ChatImageRoot;

// The target with which the input line opens.
extern ChatID g_ChatInputTarget;

// Also for the input line when it is open.
void ChatSetInputTarget(ChatID target);

// [Chat] input_width and input_height, as fractions of the screen.
extern float g_ChatInputWidth;
extern float g_ChatInputHeight;

struct ChatPlayerInfo
{
    // 0 without a group.
    unsigned GroupID;
    unsigned Rank;
    unsigned SystemID;
};

class ChatChannelTable
{
public:
    // Descending by id. The order decides which target NextTarget and PrevTarget choose.
    typedef std::map<unsigned, std::unique_ptr<RenderDisplayList>, std::greater<unsigned> > NameMap;

    // Byte 2 of a ChatID.
    static constexpr unsigned CHANNEL_SHIFT = 16;
    static constexpr unsigned CHANNEL_BYTE = 0xff;
    static constexpr unsigned CHANNEL = 1u << CHANNEL_SHIFT;

    ChatChannelTable();
    ~ChatChannelTable();

    // Copies name. A name that exists is replaced, and group, rank and system of the player are
    // reset.
    void AddChannel(ChatID id, RenderDisplayList const& name);
    void RemovePlayerChannels();
    // Null when the id is not in the table.
    RenderDisplayList* FindName(ChatID id) const;
    // Null when the id is not in the table.
    ChatPlayerInfo* FindPlayerInfo(ChatID id);

    NameMap Names;
    // Goes up with every change, so that the windows can notice it.
    int Generation;
    std::map<unsigned, ChatPlayerInfo> PlayerInfo;

private:
    ChatChannelTable(ChatChannelTable const&) = delete;
    ChatChannelTable& operator=(ChatChannelTable const&) = delete;
};

// False for the id of a player and for CHAT_ID_NONE.
inline bool ChatIsChannel(ChatID id)
{
    return ((id.ID >> ChatChannelTable::CHANNEL_SHIFT) & ChatChannelTable::CHANNEL_BYTE) != 0;
}

struct ChatMessageEntry
{
    RenderDisplayList Body;
    int TimestampMs = 0;
};

// Generation goes up when Display changes.
struct ChatDisplaySnapshot
{
    int Generation = 0;
    RenderDisplayList Display;
};

// A fixed number of messages. When it is used up, the oldest message is replaced.
struct ChatMessageStore
{
    ChatMessageStore(int capacity, int maxCount, int maxAgeMs);
    ~ChatMessageStore();

    // Returns an empty message for the caller to fill; call ChatCommitEntries after that.
    ChatMessageEntry* Acquire();
    // Removes the oldest message.
    void RecycleOldest();
    // The messages that are not older than MaxAgeMs and not more than MaxCount + 1.
    void RebuildRecent();
    void RebuildAll();
    // Takes back a message from Acquire. False when it is not in Active.
    bool Discard(ChatMessageEntry* entry);
    void DiscardAll();

    std::list<ChatMessageEntry*> Active;
    std::list<ChatMessageEntry*> Free;
    ChatDisplaySnapshot All;
    ChatDisplaySnapshot Recent;
    // The time of the oldest message in Recent.
    int LastClockMs;
    int MaxAgeMs;
    int MaxCount;     // the index of the last message in Recent, counted from the newest

private:
    ChatMessageStore(ChatMessageStore const&) = delete;
    ChatMessageStore& operator=(ChatMessageStore const&) = delete;
};

extern ChatMessageStore* g_ChatMessageStore;
extern ChatDisplaySnapshot* g_ChatAllMessages;
extern ChatDisplaySnapshot* g_ChatRecentMessages;
// The names that the chat has already looked up, by id.
typedef std::map<unsigned, std::unique_ptr<RenderDisplayList>> ChatNameCache;

extern ChatNameCache* g_ChatSystemNameCache;
extern ChatNameCache* g_ChatShipArchNameCache;
extern ChatNameCache* g_ChatBaseNameCache;
extern ChatChannelTable* g_ChatChannelTable;
extern CMsgWin* g_ChatMsgWin;
extern CNNGroupControl* g_ChatGroupControl;
// The window should be open, also while the chat panel hides it.
extern bool g_ChatMsgWinWanted;

// The headings of the notices.
extern RenderDisplayList g_ChatPrefixNewPlayer;
extern RenderDisplayList g_ChatPrefixDepartingPlayer;
extern RenderDisplayList g_ChatPrefixNewAffiliation;
extern RenderDisplayList g_ChatPrefixLostAffiliation;

// Takes the messages while there is no message store.
ChatMessageEntry* ChatScratchEntry();

// Returns an empty message for the caller to fill; call ChatCommitEntries after that.
ChatMessageEntry* ChatAcquireEntry();

// Shows the messages that were acquired and filled.
void ChatCommitEntries();

void ChatInit();
void ChatShutdown();

// Messages of CHAT_ID_GROUP_INVITE go to the group window, all others to the history.
void ChatDispatchIncoming(ChatID sender, void const* buffer, unsigned sizeBytes);

// notify posts a notice.
void ChatPlayerJoined(wchar_t const* name, unsigned playerID, bool notify);
// notify posts a notice.
void ChatPlayerLeft(unsigned playerID, bool notify);
// Nothing happens for an unknown player.
void ChatSetPlayerGroupID(unsigned playerID, unsigned value);
void ChatSetPlayerRank(unsigned playerID, unsigned rank);
void ChatSetPlayerSystemID(unsigned playerID, unsigned value);
// Null for an unknown player.
RenderDisplayList* ChatFindPlayerName(unsigned playerID);

void ChatPostLostAffiliation(wchar_t const* name);
void ChatPostNewAffiliation(wchar_t const* name);

// Not in Freelancer 1.1: with enabled the chat also works in single player.
void ChatSetInSinglePlayer(bool enabled);
// False in single player unless a plugin has switched the chat on.
bool ChatWindowAllowed();

bool ChatIsInputOpen();
// show stays in g_ChatMsgWinWanted for when the window opens later.
void ChatShowMsgWin(bool show);
void ChatDestroyMsgWin();
// true puts the window beside the trade window, false back to its own place.
void ChatPlaceMsgWinForTrade(bool tradeLayout);

void ChatGroupTradeRequestReceived(unsigned shipID);
void ChatGroupTradeRequestRemoved(unsigned shipID);

void ChatSetServerMotd(const wchar_t* text);
RenderDisplayList* ChatGetServerMotdRdl();
int ChatGetServerMotdVersion();

// The names are loaded once and then kept. A name that cannot be found is "????". The caches own
// the lists.
RenderDisplayList* ChatGetSystemName(unsigned systemID);
RenderDisplayList* ChatGetShipArchName(unsigned shipArchID);
RenderDisplayList* ChatGetBaseName(unsigned baseID);

void ChatSetInputOpen(bool open);

// Only in multiplayer: removes the group, the names of the players and all messages and closes the
// chat windows.
void ChatResetForDisconnect();
void ChatResetForConnect();
