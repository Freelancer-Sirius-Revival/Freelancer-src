// The server's chat router: decodes a chat message from a client, runs slash commands and
// group-control messages, prefixes the sender's name, and routes the text to a private, universe,
// system, local or group target.
//
// The entry is IServerImpl::SubmitChat (the IChatServer slot), defined at the bottom of this
// file, which forwards to Server_SubmitChat.
//
// Retail: Server.dll, Server\FLChatServer.cpp.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Server/StarSystem.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include <windows.h>
#include <climits>
#include <cstring>
#include <cwchar>
#include <list>
#include <new>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "Server/IServerImpl.h"
#include "Space/SrvGameObject.h"
#include "Server/GroupChat.h"
#include "GF/BaseDB.h"
#include "Common/RenderDisplayList.h"
#include "Common/DecompExtended.h"
#include "Common/FLIDMaker.h"
#include "Common/Object.h"
#include "RPC/IClientArgs.h"
#include "Server/CreateInfo.h"
#include "AntiCheat.h"
#include "ServerPlugins.h"
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cwctype>

// What SubmitChat does, in order:
//   1. builds the slash-command table once;
//   2. group-control messages (target == GROUP_CHAT_SOURCE_ID) go straight to the
//      invite / leave / join verbs and nothing else happens;
//   3. decodes the BinaryRDL text; a leading '/' is matched against the command
//      table, and a matched command either swallows the message or rewrites the
//      target/payload and lets it continue;
//   4. prefixes "<sender name>: " as rich text, appends the original payload (or
//      a red "<message too big>"), re-encodes;
//   5. routes on the target ChatID: private, universe, system, local, group.
//
// A ChatID value from a player/session id: the low word, bytes 2 and 3 zero.
// Retail: 0x06d19180
unsigned int MakeChatID(unsigned int id) { return id & CHAT_PLAYER_MASK; }

// The exported hook slots g_PrivateChatHook / g_SystemChatHook /
// g_UniverseChatHook are declared in Pub.h and defined further down this
// file.

// Constants local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // Chat ids: a word and byte 2; byte 3 is zero. Byte 2 is the "channel" flag: a
    // ChatID whose byte 2 is zero names a player. CHAT_ID_CONSOLE is the console, or
    // "nobody". Every comparison in SubmitChat compares the full dword against these.
    // ---------------------------------------------------------------------------
    const unsigned int CHAT_ID_SYSTEM   = 0x00010001;
    const unsigned int CHAT_ID_LOCAL    = 0x00010002;
    constexpr int CHAT_CHANNEL_SHIFT = 16;
    constexpr unsigned int CHAT_CHANNEL_MASK = 0xff;
    constexpr unsigned int GROUP_PARAM_MASK = 0xffff;
    constexpr int CHAT_ENCODED_CAPACITY = 1024;

    constexpr unsigned short TEXT_STYLE_NOTICE = 0x3ea8;
    constexpr unsigned short TEXT_STYLE_CHAT_SYSTEM = 0xd801;
    constexpr unsigned short TEXT_STYLE_CHAT_LOCAL = 0x1d9d;
    constexpr unsigned short TEXT_STYLE_CHAT_GROUP = 0xba28;
    constexpr unsigned short TEXT_STYLE_PLAYER_NAME = 0xd5ec;
    constexpr unsigned short TEXT_STYLE_CONSOLE_NAME = 0x6c0e;
    constexpr unsigned int CHAT_TOO_BIG_ATTRIBUTES = 0x1d1dbf11;
    constexpr unsigned int ALL_TEXT_ATTRIBUTES = 0xffffffff;

    // BinaryRDLReader.cpp stores the type and payload length ahead of each record.
    constexpr unsigned int RDL_HEADER_BYTES = sizeof(int) + sizeof(unsigned int);
    constexpr unsigned int RDL_TRA_BYTES = sizeof(unsigned long) + sizeof(unsigned int);
    constexpr unsigned int RDL_POSITION_BYTES = sizeof(unsigned char) + 2 * sizeof(float);
    constexpr unsigned int RDL_STYLE_BYTES = sizeof(unsigned short);

    // The most members a group takes ([Group] max_members); invite and join refuse a
    // full group.
    int s_MaxGroupMembers = DEFAULT_GROUP_MEMBERS;

    // Invite and join refuse a player on a group mission ([Group]
    // block_invites_on_mission).
    bool s_BlockInvitesOnMission = true;

    const DecompExtended::Key GROUP_KEYS[] = {
        DecompExtended::Int("Group", "max_members", &s_MaxGroupMembers, DEFAULT_GROUP_MEMBERS,
                          DecompExtended::SIDE_SERVER, "players",
                          "Most players in one multiplayer group.")
            .AtLeast(1.0),
        DecompExtended::Bool("Group", "block_invites_on_mission", &s_BlockInvitesOnMission,
                           true, DecompExtended::SIDE_SERVER,
                           "A player on a group mission can neither be invited into a group "
                           "nor accept an invitation. Off: both are allowed, and one group "
                           "can hold members of different missions."),
    };

    DecompExtended::Registration s_GroupKeysRegistration(GROUP_KEYS);
} // namespace
// PlayerGroup.cpp's CPlayerGroup senders use the same global, hence extern.
extern const unsigned int GROUP_CHAT_SOURCE_ID = 0x00010004;

// The control block to every active slot, through the IChatClient. The ushort param is read
// once, before the loop.
// Retail: 0x06d19110
void Server_BroadcastGroupControl(BaseGroupMessage::Type msgType, unsigned int param)
{
    PlayerData* slot = g_Players.TraverseActive(nullptr);
    if (slot == nullptr)
        return;
    unsigned int const word = param & GROUP_PARAM_MASK;
    do
    {
        unsigned int const target = MakeChatID(slot->ClientID);
        GroupMsgPayload payload;
        payload.MsgType = msgType;
        payload.Param = word;
        g_ChatClientInterface->SendCommonChatMsg(ChatID(target), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
        slot = g_Players.TraverseActive(slot);
    } while (slot != nullptr);
}

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // Buffers and codec objects.
    // ---------------------------------------------------------------------------
    // One message of Server_SubmitChat. Decomp-only: each call has its own, so a chat call made
    // while the message is delivered (a plugin's hook) does not overwrite it.
    struct ChatMessage
    {
        wchar_t Text[CHAT_TEXT_CAPACITY];        // decoded text
        char Encoded[CHAT_ENCODED_CAPACITY];        // the encoded outgoing message
        unsigned int EncodedSize;
    };

    char s_ChatCommandBuffer[CHAT_ENCODED_CAPACITY];  // echo / channel re-encodes

    // The second writer is used only by the command handlers. The constructors of all three
    // have no side effects.
    CBinaryRDLReader s_ChatReader;
    CBinaryRDLWriter s_ChatWriter;
    CBinaryRDLWriter s_ChatCommandWriter;

    // Every notice in this file has this shape, unconditionally.
    void ChatNotice(int line, const char* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, line, message);
    }
} // namespace

// ---------------------------------------------------------------------------
// The group verbs. Every reply goes to the client as an 8-byte control block
// on the group-control channel: IChatClient::SendCommonChatMsg(recipient,
// GROUP_CHAT_SOURCE_ID, 8, &{Type, ClientID}).
// ---------------------------------------------------------------------------
struct ChatGroupControl
{
    unsigned int Type;
    unsigned int ClientID;    // a ushort, zero-extended
};

// Helpers local to this file.
namespace
{
    void ChatGroup_Send(unsigned int recipient, BaseGroupMessage::Type type, unsigned int clientID)
    {
        ChatGroupControl payload;
        payload.Type = type;
        payload.ClientID = clientID & CHAT_PLAYER_MASK;
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(recipient)),
                                                  ChatID(GROUP_CHAT_SOURCE_ID), sizeof(payload), &payload);
    }

    // The inviter asks the invitee into his group. name, when given, must match
    // the invitee's character name (_wcsicmp).
    // Retail: 0x06d19f20
    void ChatGroup_Invite(unsigned int inviter, unsigned int invitee, const wchar_t* name)
    {
        // The inviter's slot is indexed unchecked.
        PlayerData& inviterSlot = g_Players[inviter];

        if (!g_Players.IsValid(invitee))
            return;
        PlayerData& inviteeSlot = g_Players[invitee];
        if (!inviteeSlot.HasSelectedCharacter())
            return;
        if (name != nullptr &&
            _wcsicmp(name, inviteeSlot.GetCharacterName()) != 0)
            return;

        // A groupless inviter founds one, joining it first.
        CPlayerGroup* group = inviterSlot.Group;
        if (group == nullptr)
        {
            group = new CPlayerGroup();
            group->AddMember(inviter);
        }

        if (inviterSlot.ClientID == inviteeSlot.ClientID)
        {
            ChatGroup_Send(inviter, BaseGroupMessage::CANNOT_INVITE_SELF, inviterSlot.ClientID);  // inviting yourself
            return;
        }
        if (s_BlockInvitesOnMission && inviteeSlot.GroupMissionID != 0)
        {
            ChatGroup_Send(inviterSlot.ClientID, BaseGroupMessage::JOIN_FAILED_MISSION, inviteeSlot.ClientID);
            return;
        }
        if (group->GetMemberCount() >= (unsigned int)s_MaxGroupMembers)
        {
            ChatGroup_Send(inviter, BaseGroupMessage::GROUP_FULL, inviterSlot.ClientID);  // group full
            return;
        }
        if (group->IsMember(inviteeSlot.ClientID))
        {
            ChatGroup_Send(inviter, BaseGroupMessage::ALREADY_IN_YOUR_GROUP, inviteeSlot.ClientID);  // already a member
            return;
        }
        // The inviter's Group is re-read here rather than the local reused.
        inviterSlot.Group->AddInvite(inviteeSlot.ClientID);
        ChatGroup_Send(inviter, BaseGroupMessage::INVITE_SENT, inviteeSlot.ClientID);
        ChatGroup_Send(inviteeSlot.ClientID, BaseGroupMessage::INVITE_RECEIVED, inviter);
    }

    // After checking the invitation, removes the player from the old group before joining.
    // Retail: 0x06d1a2e0
    void ChatGroup_Join(unsigned int joiner, unsigned int inviter, const wchar_t* name)
    {
        PlayerData& joinerSlot = g_Players[joiner];                  // unchecked

        if (!g_Players.IsValid(inviter))
            return;
        PlayerData& inviterSlot = g_Players[inviter];
        if (!inviterSlot.HasSelectedCharacter())
            return;
        if (name != nullptr &&
            _wcsicmp(name, inviterSlot.GetCharacterName()) != 0)
            return;

        CPlayerGroup* const oldGroup = joinerSlot.Group;
        CPlayerGroup* const group = inviterSlot.Group;

        if (joinerSlot.ClientID == inviterSlot.ClientID)
        {
            ChatGroup_Send(joiner, BaseGroupMessage::CANNOT_JOIN_OWN_GROUP, joinerSlot.ClientID);
            return;
        }
        if (group == nullptr || !group->IsInvited(joinerSlot.ClientID))
        {
            ChatGroup_Send(joiner, BaseGroupMessage::NOT_INVITED, joinerSlot.ClientID);
            return;
        }
        if (group->IsMember(joinerSlot.ClientID))
        {
            ChatGroup_Send(joiner, BaseGroupMessage::ALREADY_MEMBER, inviterSlot.ClientID);
            return;
        }
        if (s_BlockInvitesOnMission && joinerSlot.GroupMissionID != 0)
        {
            ChatGroup_Send(joinerSlot.ClientID, BaseGroupMessage::JOIN_FAILED_MISSION, joinerSlot.ClientID);
            return;
        }
        if (group->GetMemberCount() >= (unsigned int)s_MaxGroupMembers)
        {
            ChatGroup_Send(joiner, BaseGroupMessage::GROUP_NOW_FULL, inviterSlot.ClientID);
            return;
        }
        if (oldGroup != nullptr)
            oldGroup->DelMember(joinerSlot.ClientID);
        ChatGroup_Send(joinerSlot.ClientID, BaseGroupMessage::JOINED_GROUP, inviterSlot.ClientID);
        group->AddMember(joinerSlot.ClientID);
        group->DelInvite(joinerSlot.ClientID);
    }

    // The player leaves his group; a groupless player is told so with
    // NOT_IN_GROUP.
    // Retail: 0x06d1a6b0
    void ChatGroup_Leave(unsigned int player)
    {
        PlayerData& slot = g_Players[player];                        // unchecked
        CPlayerGroup* const group = slot.Group;
        if (group != nullptr)
        {
            group->DelMember(slot.ClientID);
            return;
        }
        ChatGroup_Send(slot.ClientID, BaseGroupMessage::NOT_IN_GROUP, slot.ClientID);
    }
} // namespace

// ---------------------------------------------------------------------------
// The slash-command table.
// ---------------------------------------------------------------------------

// SubmitChat's on-stack context, handed to every command callback.
struct ChatCommandContext
{
    ChatID Sender;
    ChatID Target;
    const char* Data;       // the encoded message (RenderDisplayList bytes)
    unsigned long Size;
    bool PassThrough;      // set: continue with the rewritten message
};

// Callbacks return a bool the matcher ignores.
typedef bool (__cdecl* ChatCommandFn)(ChatCommandContext* ctx, std::vector<std::wstring>* args);

// Server.dll's own RDL append: one clone of node at the tail. Common.dll keeps its own copy.
// Retail: 0x06d1b1b0
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node)
{
    CRDLNode* copy = node.Clone();
    RdlListNode* sentinel = rdl.GetNodeList();
    RdlListNode* tail = sentinel->Prev;
    RdlListNode* entry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    if (entry == nullptr)
    {
        // Out of memory: the node is dropped.
        delete copy;
        return;
    }
    entry->Next = sentinel;
    entry->Prev = tail;
    entry->Node = copy;
    sentinel->Prev = entry;
    tail->Next = entry;
    rdl.IncrementCount();
}

// Helpers local to this file.
namespace
{
    // One list element: {pattern, callback}.
    //
    // The pattern is a std::wregex with the semantics of a GRETA rpattern in C-string mode,
    // case-sensitive, not multiline:
    // - `.` is spelled `[^\n]`: GRETA's dot fails only on NUL or '\n', while ECMAScript's
    //   also refuses '\r', U+2028 and U+2029.
    // - `^` is GRETA's beginning-of-STRING node; MSVC's `^` also matches after every '\n',
    //   so ChatCommand::Match passes match_continuous (every pattern starts with `^`).
    // - `\s` is built by ChatCommand_SpaceClass: GRETA classifies code units <= 0xff with
    //   msvcrt _isctype on the "C" table (0x09-0x0D, 0x20; no module of the game sets
    //   LC_CTYPE) and the rest with iswctype, i.e. GetStringTypeW C1_SPACE. UCRT's
    //   ctype<wchar_t> would also accept U+0085 and U+00A0, which GRETA rejects.
    //   None of the added characters is special inside a bracket expression.
    std::wstring ChatCommand_SpaceClass()
    {
        std::wstring classObject;
        classObject.push_back(L'[');
        classObject.push_back(L'\t');
        classObject.push_back(L'-');
        classObject.push_back(L'\r');
        classObject.push_back(L' ');
        for (unsigned int code = UCHAR_MAX + 1; code <= USHRT_MAX; ++code)
        {
            const wchar_t ch = (wchar_t)code;
            WORD type = 0;
            if (GetStringTypeW(CT_CTYPE1, &ch, 1, &type) != 0 && (type & C1_SPACE) != 0)
                classObject.push_back(ch);
        }
        classObject.push_back(L']');
        return classObject;
    }
} // namespace

struct ChatCommand
{
    std::wregex* Pattern;
    ChatCommandFn Callback;

    bool Match(ChatCommandContext* ctx, const wchar_t* text) const;
};

// Helpers local to this file.
namespace
{
    // At exit the list frees its nodes but not the patterns, which are leaked on purpose.
    std::list<ChatCommand> s_ChatCommands;
    bool s_ChatCommandsBuilt = false;

    // A failed allocation leaves Pattern null, hence the nothrow new.
    // Retail: 0x06d18ac0
    ChatCommand ChatCommand_Make(const wchar_t* text, ChatCommandFn callback)
    {
        ChatCommand entry;
        entry.Pattern = nullptr;
        entry.Callback = callback;
        if (text != nullptr)
            entry.Pattern = new (std::nothrow) std::wregex(text, std::regex_constants::ECMAScript);
        return entry;
    }
} // namespace

// True on any match, whatever the callback returns; the callback gets one string per
// backref (0 = whole match).
// Retail: 0x06d18be0
bool ChatCommand::Match(ChatCommandContext* ctx, const wchar_t* text) const
{
    if (Pattern == nullptr)
        return false;
    std::wcmatch match;
    // match_continuous = GRETA's beginning-of-string `^` (see ChatCommand).
    if (!std::regex_search(text, match, *Pattern, std::regex_constants::match_continuous))
        return false;
    if (Callback == nullptr)
        return true;
    std::vector<std::wstring> args(match.size());
    for (size_t index = 0; index < match.size(); ++index)
        args[index].assign(match[index].first, match[index].second);
    Callback(ctx, &args);
    return true;
}

// Text longer than the 0x400-wchar buffer is cut. Sent from the console id only when encoding
// succeeds, with no notice on failure.
// Retail: 0x06d18ea0
void __cdecl Server_SendStyledChat(unsigned short style, unsigned int target,
                                   const wchar_t* fmt, ...)
{
    wchar_t text[CHAT_TEXT_CAPACITY];
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(text, CHAT_TEXT_CAPACITY, _TRUNCATE, fmt, args);
    va_end(args);

    RenderDisplayList rdl;
    {
        CStyleNode node(style);
        Server_RdlAppend(rdl, node);
    }
    {
        CTextNode node(static_cast<const wchar_t*>(text), TEXT_TO_TERMINATOR);
        Server_RdlAppend(rdl, node);
    }
    unsigned int size = 0;
    if (s_ChatCommandWriter.WriteBuffer(rdl, s_ChatCommandBuffer, sizeof(s_ChatCommandBuffer), size))
    {
        g_ChatClientInterface->SendCommonChatMsg(ChatID(target), ChatID(CHAT_ID_CONSOLE), size,
                                                  s_ChatCommandBuffer);
    }
}

// Helpers local to this file.
namespace
{
    // Rewrite the message for a channel command -- target := channel,
    // payload := CStyleNode(style) + CTextNode(message) -- and ask SubmitChat to carry on with it.
    // Retail: 0x06d1aa70
    void ChatCommand_Redirect(ChatCommandContext* ctx, const std::wstring& message,
                              unsigned int channel, unsigned short style)
    {
        ctx->Target = ChatID(channel);
        RenderDisplayList rdl;
        {
            CStyleNode node(style);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(message, TEXT_TO_TERMINATOR);                            // basic_string overload
            Server_RdlAppend(rdl, node);
        }
        unsigned int size = 0;
        if (s_ChatCommandWriter.WriteBuffer(rdl, s_ChatCommandBuffer, sizeof(s_ChatCommandBuffer), size))
        {
            ctx->Data = s_ChatCommandBuffer;
            ctx->Size = size;
            ctx->PassThrough = true;
        }
        else
        {
            ChatNotice(__LINE__, "Failed to re-encode chat message.\n");
        }
    }

    // "/echo <text>" -- send the text back to the sender alone, styled 0x3ea8.
    // Swallows the message.
    // Retail: 0x06d1a800
    bool __cdecl ChatCommand_Echo(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        RenderDisplayList rdl;
        {
            CStyleNode node(TEXT_STYLE_NOTICE);
            Server_RdlAppend(rdl, node);
        }
        if (args->size() == 2)
        {
            CTextNode node((*args)[1], TEXT_TO_TERMINATOR);                         // basic_string overload
            Server_RdlAppend(rdl, node);
        }
        else
        {
            CTextNode node(L"invalid argument count", TEXT_TO_TERMINATOR);
            Server_RdlAppend(rdl, node);
        }
        unsigned int size = 0;
        if (s_ChatCommandWriter.WriteBuffer(rdl, s_ChatCommandBuffer, sizeof(s_ChatCommandBuffer), size))
        {
            g_ChatClientInterface->SendCommonChatMsg(ctx->Sender, ctx->Sender, size, s_ChatCommandBuffer);
        }
        else
        {
            ChatNotice(__LINE__, "Failed to encode echo message.\n");
        }
        return true;
    }

    // "/invite <name>", "/i <name>". Only players (byte 2 of the sender clear);
    // the name is looked up among account characters.
    // Retail: 0x06d1a1a0
    bool __cdecl ChatCommand_Invite(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (((ctx->Sender.ID >> CHAT_CHANNEL_SHIFT) & CHAT_CHANNEL_MASK) != 0)
            return true;
        if (args->size() < 3)
            return false;
        CaseInsensitiveWString name((*args)[2].c_str());
        CAccount* const account = g_Players.FindAccountFromCharacterName(name);
        if (account != nullptr && account->ClientID != 0)
            ChatGroup_Invite(ctx->Sender.GetPlayerID(), account->ClientID, (*args)[2].c_str());
        return true;
    }

    // "/join <name>", "/j <name>" -- looks up the inviter by character name.
    // Retail: 0x06d1a570
    bool __cdecl ChatCommand_Join(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (((ctx->Sender.ID >> CHAT_CHANNEL_SHIFT) & CHAT_CHANNEL_MASK) != 0)
            return true;
        if (args->size() < 3)
            return false;
        CaseInsensitiveWString name((*args)[2].c_str());
        CAccount* const account = g_Players.FindAccountFromCharacterName(name);
        if (account != nullptr && account->ClientID != 0)
            ChatGroup_Join(ctx->Sender.GetPlayerID(), account->ClientID, (*args)[2].c_str());
        return true;
    }

    // "/leave", "/lv" -- ChatGroup_Leave on the sender.
    // Retail: 0x06d1a740
    bool __cdecl ChatCommand_Leave(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (((ctx->Sender.ID >> CHAT_CHANNEL_SHIFT) & CHAT_CHANNEL_MASK) != 0)
            return true;
        if (args->size() < 2)
            return false;
        ChatGroup_Leave(ctx->Sender.GetPlayerID());
        return true;
    }

    // The four channel commands: exactly three backrefs, else nothing; always true.
    // Retail: 0x06d1aa30
    bool __cdecl ChatCommand_Universe(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_UNIVERSE, TEXT_STYLE_CHAT_UNIVERSE);
        return true;
    }

    // Retail: 0x06d1ac50
    bool __cdecl ChatCommand_System(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_SYSTEM, TEXT_STYLE_CHAT_SYSTEM);
        return true;
    }

    // Retail: 0x06d1ac90
    bool __cdecl ChatCommand_Local(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_LOCAL, TEXT_STYLE_CHAT_LOCAL);
        return true;
    }

    // Retail: 0x06d1acd0
    bool __cdecl ChatCommand_Group(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_GROUP, TEXT_STYLE_CHAT_GROUP);
        return true;
    }

    // One line of text to the sender alone, styled as the "/echo" answer.
    void ChatCommand_Reply(const ChatCommandContext* ctx, const wchar_t* text)
    {
        RenderDisplayList rdl;
        {
            CStyleNode node(TEXT_STYLE_NOTICE);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(text, TEXT_TO_TERMINATOR);
            Server_RdlAppend(rdl, node);
        }
        unsigned int size = 0;
        if (s_ChatCommandWriter.WriteBuffer(rdl, s_ChatCommandBuffer, sizeof(s_ChatCommandBuffer), size))
        {
            g_ChatClientInterface->SendCommonChatMsg(ctx->Sender, ctx->Sender, size, s_ChatCommandBuffer);
        }
        else
        {
            ChatNotice(__LINE__, "Failed to encode a command reply.\n");
        }
    }

    // Three numbers separated by white space and nothing after them but white space, each a
    // finite float.
    bool ChatCommand_ParsePosition(const std::wstring& text, Vector& outPos)
    {
        const wchar_t* cursor = text.c_str();
        float values[3];
        for (int index = 0; index < 3; ++index)
        {
            wchar_t* end = nullptr;
            const float value = (float)wcstod(cursor, &end);
            if (end == cursor || !std::isfinite(value))
                return false;
            values[index] = value;
            cursor = end;
        }
        while (iswspace(*cursor))
            ++cursor;
        if (*cursor != L'\0')
            return false;
        outPos = {values[0], values[1], values[2]};
        return true;
    }

    // "/teleport <x> <y> <z>": the sender's ship moves to the position and keeps its
    // orientation (Server_MovePlayerShip), for an admin account and a ship in space. Any other
    // case gets one line back. Swallows the message.
    bool __cdecl ChatCommand_Teleport(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        const unsigned int playerID = ctx->Sender.GetPlayerID();
        if (((ctx->Sender.ID >> CHAT_CHANNEL_SHIFT) & CHAT_CHANNEL_MASK) != 0 || !g_Players.IsValid(playerID))
            return true;
        PlayerData& player = g_Players[playerID];
        if (player.Account == nullptr || !player.Account->Admin)
        {
            ChatCommand_Reply(ctx, L"Teleport requires admin rights on this server.");
            return true;
        }
        Vector pos;
        if (args->size() < 2 || !ChatCommand_ParsePosition((*args)[1], pos))
        {
            ChatCommand_Reply(ctx, L"Usage: /teleport <x> <y> <z>");
            return true;
        }

        if (!Server_MovePlayerShip(playerID, pos, nullptr))
            ChatCommand_Reply(ctx, L"Teleport works only for a ship in space.");
        return true;
    }

    // True when Data holds whole binary RDL records (the layout CBinaryRDLWriter::WriteBuffer gives
    // every chat message): an 8-byte header {type, length}, then length bytes; a text record
    // holds a terminator within its length, a TRA, position or style record at least its 8, 9
    // or 2 bytes of fields.
    bool Server_IsWholeRdlBuffer(const void* data, unsigned long size)
    {
        const unsigned char* cursor = static_cast<const unsigned char*>(data);
        unsigned long left = size;
        while (left != 0)
        {
            if (left < RDL_HEADER_BYTES)
                return false;
            int type;
            unsigned int length;
            memcpy(&type, cursor, sizeof(type));
            memcpy(&length, cursor + sizeof(type), sizeof(length));
            if (length > left - RDL_HEADER_BYTES)
                return false;
            if (length != 0)
            {
                if (type == RDL_RECORD_TEXT &&
                    wmemchr(reinterpret_cast<const wchar_t*>(cursor + RDL_HEADER_BYTES), L'\0', length / sizeof(wchar_t)) == nullptr)
                    return false;
                if ((type == RDL_RECORD_TRA && length < RDL_TRA_BYTES) ||
                    (type == RDL_RECORD_POSITION && length < RDL_POSITION_BYTES) ||
                    (type == RDL_RECORD_STYLE && length < RDL_STYLE_BYTES))
                    return false;
            }
            cursor += RDL_HEADER_BYTES + length;
            left -= RDL_HEADER_BYTES + length;
        }
        return true;
    }

    // Helpers local to this file.

    // The routing steps of Server_SubmitChat (8-12), each sending message.Encoded
    // (message.EncodedSize bytes) and handing the decoded message.Text to its hook.

    // 8. Byte 2 of the target clear: a private message.
    void SendPrivateChat(ChatID sender, ChatID target, unsigned int senderWord, ChatMessage& message)
    {
        if (g_PrivateChatHook != nullptr)
        {
            if (sender.ID == CHAT_ID_CONSOLE)
                g_PrivateChatHook(message.Text, (int)(target.ID & CHAT_PLAYER_MASK));
            else if (target.ID == CHAT_ID_CONSOLE)
                g_PrivateChatHook(message.Text, (int)senderWord);
        }
        // To the target, when it is a live player ...
        bool const targetIsPlayer = g_Players.IsValid(target.ID & CHAT_PLAYER_MASK);
        if (targetIsPlayer)
            g_ChatClientInterface->SendCommonChatMsg(target, sender, message.EncodedSize, message.Encoded);
        // ... and back to the sender, unless the sender is that player and already has it.
        if (!targetIsPlayer || (sender.ID & CHAT_PLAYER_MASK) != (target.ID & CHAT_PLAYER_MASK))
            g_ChatClientInterface->SendCommonChatMsg(sender, target, message.EncodedSize, message.Encoded);
    }

    // 9. Universe: admins and the console only.
    void SendUniverseChat(ChatID target, PlayerData* senderSlot, unsigned int senderWord, ChatMessage& message)
    {
        if (senderSlot != nullptr &&
            !senderSlot->Account->Admin)
        {
            ChatNotice(__LINE__, "Universe chat attempted from an account without the proper rights.\n");
            return;
        }
        if (g_UniverseChatHook != nullptr)
            g_UniverseChatHook(message.Text, (int)senderWord);
        for (PlayerData* slot = g_Players.TraverseActive(nullptr); slot != nullptr;
             slot = g_Players.TraverseActive(slot))
        {
            g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(slot->ClientID)), target,
                                                      message.EncodedSize, message.Encoded);
        }
    }

    // 10. System: the sender's system and/or systemID.
    void SendSystemChat(ChatID target, PlayerData* senderSlot, int systemID, ChatMessage& message)
    {
        if (senderSlot == nullptr && systemID == NO_CHAT_SYSTEM_ID)
        {
            ChatNotice(__LINE__, "System chat attempted without a player or console system.\n");
            return;
        }
        // The first active slot is fetched before the hook is called.
        PlayerData* slot = g_Players.TraverseActive(nullptr);
        if (g_SystemChatHook != nullptr)
            g_SystemChatHook(message.Text, senderSlot != nullptr
                                             ? (int)senderSlot->SystemID : systemID);
        for (; slot != nullptr; slot = g_Players.TraverseActive(slot))
        {
            if ((senderSlot != nullptr && slot->SystemID == senderSlot->SystemID) ||
                (int)slot->SystemID == systemID)
            {
                g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(slot->ClientID)), target,
                                                          message.EncodedSize, message.Encoded);
            }
        }
    }

    // 11. Local: the players whose objects the sender's own view has already created on his
    // client, then the sender himself.
    void SendLocalChat(ChatID sender, ChatID target, PlayerData* senderSlot, unsigned int senderWord,
                       ChatMessage& message)
    {
        if (senderSlot == nullptr)
        {
            ChatNotice(__LINE__, "Local chat attempted from console.\n");
            return;
        }
        if (g_SystemChatHook != nullptr)
            g_SystemChatHook(message.Text, (int)senderSlot->SystemID);
        SysDB::SysMapType::iterator found = SysDB::g_SysMap.find(senderSlot->SystemID);
        if (found != SysDB::g_SysMap.end())
        {
            std::set<unsigned int> owners;
            found->second.CollectCreatedOwners(senderWord, &owners);
            std::set<unsigned int>::const_iterator it = owners.begin();
            for (; it != owners.end(); ++it)
            {
                g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), target,
                                                          message.EncodedSize, message.Encoded);
            }
        }
        g_ChatClientInterface->SendCommonChatMsg(sender, target, message.EncodedSize, message.Encoded);
    }

    // 12. Group.
    void SendGroupChat(PlayerData* senderSlot, ChatMessage& message)
    {
        if (senderSlot != nullptr && senderSlot->Group != nullptr)
        {
            senderSlot->Group->DeliverChat(message.EncodedSize, message.Encoded);
        }
        else
        {
            ChatNotice(__LINE__, "Console group chat attempted. Feature is not implemented.\n");
        }
    }
} // namespace

// Handles group controls first. Slash commands may consume the text or redirect delivery.
// Retail: 0x06d191b0
void Server_SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID)
{
    // 1. The command table, built once.
    if (!s_ChatCommandsBuilt)
    {
        // The patterns in GRETA notation:
        // u"^echo\s+(.*)", u"^(invite|i)\s+(.*)", u"^(join|j)\s+(.*)", u"^(leave|lv)",
        // u"^(universe|u)\s+(.*)", u"^(system|s)\s+(.*)", u"^(local|l)\s+(.*)",
        // u"^(group|g)\s+(.*)" -- spelled with `\s` = ChatCommand_SpaceClass() and
        // `.` = [^\n] (see ChatCommand).
        const std::wstring space = ChatCommand_SpaceClass();
        s_ChatCommands.push_back(ChatCommand_Make((L"^echo" + space + L"+([^\n]*)").c_str(), ChatCommand_Echo));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(invite|i)" + space + L"+([^\n]*)").c_str(), ChatCommand_Invite));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(join|j)" + space + L"+([^\n]*)").c_str(), ChatCommand_Join));
        s_ChatCommands.push_back(ChatCommand_Make(L"^(leave|lv)", ChatCommand_Leave));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(universe|u)" + space + L"+([^\n]*)").c_str(), ChatCommand_Universe));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(system|s)" + space + L"+([^\n]*)").c_str(), ChatCommand_System));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(local|l)" + space + L"+([^\n]*)").c_str(), ChatCommand_Local));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(group|g)" + space + L"+([^\n]*)").c_str(), ChatCommand_Group));
        // The decomp's own command.
        s_ChatCommands.push_back(ChatCommand_Make((L"^teleport(?:" + space + L"+([^\n]*))?$").c_str(),
                                                  ChatCommand_Teleport));
        s_ChatCommandsBuilt = true;
    }

    // 2. Group control: {verb, player id}.
    if (target.ID == GROUP_CHAT_SOURCE_ID)
    {
        if (size != sizeof(ChatGroupControl))
            return;
        const unsigned int* const control = static_cast<const unsigned int*>(data);
        switch (control[0])
        {
        case BaseGroupMessage::INVITE:
            ChatGroup_Invite(sender.GetPlayerID(), control[1], nullptr);
            return;
        case BaseGroupMessage::LEAVE:
            ChatGroup_Leave(sender.GetPlayerID());
            return;
        case BaseGroupMessage::JOIN:
            ChatGroup_Join(sender.GetPlayerID(), control[1], nullptr);
            return;
        default:
            return;
        }
    }

    // A payload that is not whole records is dropped. The original relays any payload.
    if (!Server_IsWholeRdlBuffer(data, size))
        return;

    // 3. Decode.
    // The command pass is gated on the size out-parameter, which ExtractTextFromBuffer never
    // writes. It starts non-zero, so the gate reduces to `message.Text[0] == '/'`.
    ChatMessage message;
    unsigned int decodedSize = 1;
    s_ChatReader.ExtractTextFromBuffer(message.Text, CHAT_TEXT_CAPACITY, decodedSize,
                                         static_cast<const char*>(data), size);

    // 4. The command pass, walking the table BACKWARDS, matching the text after the '/'.
    if (decodedSize != 0 && message.Text[0] == L'/')
    {
        ChatCommandContext ctx;
        ctx.Sender = sender;
        ctx.Target = target;
        ctx.Data = static_cast<const char*>(data);
        ctx.Size = size;
        ctx.PassThrough = false;
        std::list<ChatCommand>::reverse_iterator it = s_ChatCommands.rbegin();
        for (; it != s_ChatCommands.rend(); ++it)
        {
            if (!it->Match(&ctx, message.Text + 1))
                continue;
            if (!ctx.PassThrough)
                return;
            sender = ctx.Sender;
            target = ctx.Target;
            data = ctx.Data;
            size = ctx.Size;
            break;
        }
    }

    // 5. "<name>: " header.
    RenderDisplayList rdl;
    const unsigned int senderWord = sender.GetPlayerID();
    PlayerData* const senderSlot = g_Players.IsValid(senderWord) ? &g_Players[senderWord] : nullptr;
    if (senderSlot != nullptr)
    {
        {
            CStyleNode node(TEXT_STYLE_PLAYER_NAME);
            Server_RdlAppend(rdl, node);
        }
        if (senderSlot->HasSelectedCharacter())
        {
            CTextNode node(senderSlot->GetCharacterName(), TEXT_TO_TERMINATOR);
            Server_RdlAppend(rdl, node);
        }
        else
        {
            CTextNode node(L"<unnamed>", TEXT_TO_TERMINATOR);
            Server_RdlAppend(rdl, node);
        }
    }
    else
    {
        {
            CStyleNode node(TEXT_STYLE_CONSOLE_NAME);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(L"CONSOLE", TEXT_TO_TERMINATOR);
            Server_RdlAppend(rdl, node);
        }
    }
    {
        CTextNode node(L": ", TEXT_TO_TERMINATOR);
        Server_RdlAppend(rdl, node);
    }
    unsigned int& encodedSize = message.EncodedSize;
    if (!s_ChatWriter.WriteBuffer(rdl, message.Encoded, sizeof(message.Encoded), encodedSize))
    {
        ChatNotice(__LINE__, "Failed to encode chat sender name.\n");
        return;
    }

    // 6. Append the caller's payload after the header when it fits (32-bit sum), else a
    // red notice appended to the header list and the whole thing re-encoded.
    if (encodedSize + size <= sizeof(message.Encoded))
    {
        memcpy(message.Encoded + encodedSize, data, size);
        encodedSize = encodedSize + size;
    }
    else
    {
        TextRenderAttributes attrs;
        attrs.Packed = CHAT_TOO_BIG_ATTRIBUTES;
        {
            CTRANode node(attrs, ALL_TEXT_ATTRIBUTES, 0);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(L"<message too big>", TEXT_TO_TERMINATOR);
            Server_RdlAppend(rdl, node);
        }
        if (!s_ChatWriter.WriteBuffer(rdl, message.Encoded, sizeof(message.Encoded), encodedSize))
        {
            ChatNotice(__LINE__, "Failed to encode \"too big chat\" error message.\n");
            return;
        }
    }

    // 7. Decode the final message for the hooks.
    s_ChatReader.ExtractTextFromBuffer(message.Text, CHAT_TEXT_CAPACITY, decodedSize,
                                         message.Encoded, encodedSize);

    // 8-12. The routes: by byte 2 of the target, then by the channel ids.
    if (((target.ID >> CHAT_CHANNEL_SHIFT) & CHAT_CHANNEL_MASK) == 0)
    {
        SendPrivateChat(sender, target, senderWord, message);
        return;
    }
    if (target.ID == CHAT_ID_UNIVERSE)
    {
        SendUniverseChat(target, senderSlot, senderWord, message);
        return;
    }
    if (target.ID == CHAT_ID_SYSTEM)
    {
        SendSystemChat(target, senderSlot, systemID, message);
        return;
    }
    if (target.ID == CHAT_ID_LOCAL)
    {
        SendLocalChat(sender, target, senderSlot, senderWord, message);
        return;
    }
    if (target.ID == CHAT_ID_GROUP)
    {
        SendGroupChat(senderSlot, message);
        return;
    }

    ChatNotice(__LINE__, "Received message to unknown chat list. Ignoring.\n");
}

    // IChatServer::SubmitChat; the body touches no member of IServerImpl.
void IServerImpl::SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID)
{
    // Decomp-only: the plugins' SUBMIT_CHAT hooks may drop the line or change its target.
    ServerPluginsChatLine line;
    if (!ServerPluginsSubmitChatBefore(line, sender, size, data, target, systemID,
                                       Server_IsWholeRdlBuffer(data, size)))
    {
        Server_SubmitChat(sender, size, data, ChatID(line.Args.Target), systemID);
    }
    ServerPluginsSubmitChatAfter(line);
}

// Chat hooks. The text is the decoded chat message (ChatMessage::Text); in the original the text
// parameter is an unsigned short*, VC6's wchar_t.
typedef void (__cdecl *ChatHookFn)(wchar_t*, int);

SERVER_API ChatHookFn g_UniverseChatHook = nullptr;

SERVER_API ChatHookFn g_PrivateChatHook = nullptr;

SERVER_API ChatHookFn g_SystemChatHook = nullptr;
