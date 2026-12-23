// The chat of the server: commands, group messages and the delivery of chat texts. The entry is
// IServerImpl::SubmitChat.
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

// A message to GROUP_CONTROL is an invitation, a leave or a join. A text that starts with '/' can
// be a command, which either ends the message or changes it. Any other text gets the name of the
// sender in front and goes to a player, the universe, a system, the local players or a group. A
// text that is too long is replaced by "<message too big>".

// Constants local to this file.
namespace
{
    // ChatAddress and ChatID: byte 2 is the channel; 0 there means a player.
    constexpr int CHAT_CHANNEL_SHIFT = 16;
    constexpr unsigned int CHAT_CHANNEL_MASK = 0xff;
    constexpr unsigned int GROUP_PARAM_MASK = 0xffff;
    constexpr int CHAT_ENCODED_CAPACITY = 1024;

    constexpr unsigned short TEXT_STYLE_PLAYER_NAME = 0xd5ec;
    constexpr unsigned short TEXT_STYLE_CONSOLE_NAME = 0x6c0e;
    constexpr unsigned int CHAT_TOO_BIG_ATTRIBUTES = 0x1d1dbf11;
    constexpr unsigned int ALL_TEXT_ATTRIBUTES = 0xffffffff;

    // Each record in a BinaryRDL text starts with its type and length.
    constexpr unsigned int RDL_HEADER_BYTES = sizeof(int) + sizeof(unsigned int);
    constexpr unsigned int RDL_TRA_BYTES = sizeof(unsigned long) + sizeof(unsigned int);
    constexpr unsigned int RDL_POSITION_BYTES = sizeof(unsigned char) + 2 * sizeof(float);
    constexpr unsigned int RDL_STYLE_BYTES = sizeof(unsigned short);

    // [Group] max_members.
    int s_MaxGroupMembers = DEFAULT_GROUP_MEMBERS;

    // [Group] block_invites_on_mission.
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

// Retail: 0x06d19110
void Server_BroadcastGroupControl(BaseGroupMessage::Type msgType, unsigned int param)
{
    PlayerData* slot = g_Players.TraverseActive(nullptr);
    if (slot == nullptr)
        return;
    unsigned int const word = param & GROUP_PARAM_MASK;
    do
    {
        ChatID const target = ChatIDForPlayer(slot->ClientID);
        GroupMsgPayload payload;
        payload.MsgType = msgType;
        payload.Param = word;
        g_ChatClientInterface->SendCommonChatMsg(target, ChatID(ChatAddress::GROUP_CONTROL),
                                                  sizeof(payload), &payload);
        slot = g_Players.TraverseActive(slot);
    } while (slot != nullptr);
}

// Helpers local to this file.
namespace
{
    // One message. It is not shared, because a chat hook can send another message meanwhile.
    struct ChatMessage
    {
        wchar_t Text[CHAT_TEXT_CAPACITY];
        char Encoded[CHAT_ENCODED_CAPACITY];        // the text to send
        unsigned int EncodedSize;
    };

    char s_ChatCommandBuffer[CHAT_ENCODED_CAPACITY];  // texts that the server sends itself

    // s_ChatCommandWriter is only for the commands.
    CBinaryRDLReader s_ChatReader;
    CBinaryRDLWriter s_ChatWriter;
    CBinaryRDLWriter s_ChatCommandWriter;

    void ChatNotice(int line, const char* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, line, message);
    }
} // namespace

// The replies to group messages go to GROUP_CONTROL.
struct ChatGroupControl
{
    unsigned int Type;
    unsigned int ClientID;    // the low 16 bits
};

// Helpers local to this file.
namespace
{
    void ChatGroup_Send(unsigned int recipient, BaseGroupMessage::Type type, unsigned int clientID)
    {
        ChatGroupControl payload;
        payload.Type = type;
        payload.ClientID = clientID & CHAT_PLAYER_MASK;
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(recipient),
                                                  ChatID(ChatAddress::GROUP_CONTROL), sizeof(payload), &payload);
    }

    // name can be null; otherwise it must be that of the invited player, without regard to case.
    // Retail: 0x06d19f20
    void ChatGroup_Invite(unsigned int inviter, unsigned int invitee, const wchar_t* name)
    {
        // inviter must be a valid session id; it is not tested.
        PlayerData& inviterSlot = g_Players[inviter];

        if (!g_Players.IsValid(invitee))
            return;
        PlayerData& inviteeSlot = g_Players[invitee];
        if (!inviteeSlot.HasSelectedCharacter())
            return;
        if (name != nullptr &&
            _wcsicmp(name, inviteeSlot.GetCharacterName()) != 0)
            return;

        // A player without a group creates one.
        CPlayerGroup* group = inviterSlot.Group;
        if (group == nullptr)
        {
            group = new CPlayerGroup();
            group->AddMember(inviter);
        }

        if (inviterSlot.ClientID == inviteeSlot.ClientID)
        {
            ChatGroup_Send(inviter, BaseGroupMessage::CANNOT_INVITE_SELF, inviterSlot.ClientID);
            return;
        }
        if (s_BlockInvitesOnMission && inviteeSlot.GroupMissionID != 0)
        {
            ChatGroup_Send(inviterSlot.ClientID, BaseGroupMessage::JOIN_FAILED_MISSION, inviteeSlot.ClientID);
            return;
        }
        if (group->GetMemberCount() >= (unsigned int)s_MaxGroupMembers)
        {
            ChatGroup_Send(inviter, BaseGroupMessage::GROUP_FULL, inviterSlot.ClientID);
            return;
        }
        if (group->IsMember(inviteeSlot.ClientID))
        {
            ChatGroup_Send(inviter, BaseGroupMessage::ALREADY_IN_YOUR_GROUP, inviteeSlot.ClientID);
            return;
        }
        inviterSlot.Group->AddInvite(inviteeSlot.ClientID);
        ChatGroup_Send(inviter, BaseGroupMessage::INVITE_SENT, inviteeSlot.ClientID);
        ChatGroup_Send(inviteeSlot.ClientID, BaseGroupMessage::INVITE_RECEIVED, inviter);
    }

    // The player must have an invitation. He leaves his old group first.
    // Retail: 0x06d1a2e0
    void ChatGroup_Join(unsigned int joiner, unsigned int inviter, const wchar_t* name)
    {
        PlayerData& joinerSlot = g_Players[joiner];                  // not tested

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

    // Retail: 0x06d1a6b0
    void ChatGroup_Leave(unsigned int player)
    {
        PlayerData& slot = g_Players[player];                        // not tested
        CPlayerGroup* const group = slot.Group;
        if (group != nullptr)
        {
            group->DelMember(slot.ClientID);
            return;
        }
        ChatGroup_Send(slot.ClientID, BaseGroupMessage::NOT_IN_GROUP, slot.ClientID);
    }
} // namespace

// What a command gets.
struct ChatCommandContext
{
    ChatID Sender;
    ChatID Target;
    const char* Data;       // the encoded message
    unsigned long Size;
    bool PassThrough;      // the message is sent on with the changes of the command
};

// The result is not used.
typedef bool (__cdecl* ChatCommandFn)(ChatCommandContext* ctx, std::vector<std::wstring>* args);

// Retail: 0x06d1b1b0
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node)
{
    CRDLNode* copy = node.Clone();
    RdlListNode* sentinel = rdl.GetNodeList();
    RdlListNode* tail = sentinel->Prev;
    RdlListNode* entry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    if (entry == nullptr)
    {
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
    // White space of the patterns: tab to CR, space and the Unicode spaces above 0xff. U+0085 and
    // U+00A0 are not in it, unlike in \s of std::wregex.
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
    std::list<ChatCommand> s_ChatCommands;
    bool s_ChatCommandsBuilt = false;

    // Pattern is null without memory.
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

// args gets the whole match and its groups. The result of the command is ignored.
// Retail: 0x06d18be0
bool ChatCommand::Match(ChatCommandContext* ctx, const wchar_t* text) const
{
    if (Pattern == nullptr)
        return false;
    std::wcmatch match;
    // Only a match at the start of the text; '^' alone would also match behind a line break.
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

// Sent by the console. A text of more than CHAT_TEXT_CAPACITY characters is cut.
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
        g_ChatClientInterface->SendCommonChatMsg(ChatID(target), ChatID(ChatAddress::CONSOLE), size,
                                                  s_ChatCommandBuffer);
    }
}

// Helpers local to this file.
namespace
{
    // Turns the message into one for channel with the given style.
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
            CTextNode node(message, TEXT_TO_TERMINATOR);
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

    // "/echo <text>": sends the text back to the player.
    // Retail: 0x06d1a800
    bool __cdecl ChatCommand_Echo(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        RenderDisplayList rdl;
        {
            CStyleNode node(ChatStyle::NOTICE);
            Server_RdlAppend(rdl, node);
        }
        if (args->size() == 2)
        {
            CTextNode node((*args)[1], TEXT_TO_TERMINATOR);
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

    // "/invite <name>", "/i <name>". Only for players.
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

    // "/join <name>", "/j <name>": accepts the invitation of that player.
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

    // "/leave", "/lv".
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

    // "/universe", "/system", "/local" and "/group" with their short forms.
    // Retail: 0x06d1aa30
    bool __cdecl ChatCommand_Universe(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], ChatAddress::UNIVERSE, ChatStyle::UNIVERSE);
        return true;
    }

    // Retail: 0x06d1ac50
    bool __cdecl ChatCommand_System(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], ChatAddress::SYSTEM, ChatStyle::SYSTEM);
        return true;
    }

    // Retail: 0x06d1ac90
    bool __cdecl ChatCommand_Local(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], ChatAddress::LOCAL, ChatStyle::LOCAL);
        return true;
    }

    // Retail: 0x06d1acd0
    bool __cdecl ChatCommand_Group(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], ChatAddress::GROUP, ChatStyle::GROUP);
        return true;
    }

    // Sends a line to the player.
    void ChatCommand_Reply(const ChatCommandContext* ctx, const wchar_t* text)
    {
        RenderDisplayList rdl;
        {
            CStyleNode node(ChatStyle::NOTICE);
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

    // Three finite numbers with white space between them, and nothing else.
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

    // "/teleport <x> <y> <z>": moves the ship of an admin. The answer tells why it is refused.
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

    // Whether data consists of complete records. Each has a header {type, length}; a text must
    // have its terminator inside, and the other records must be long enough for their fields. A
    // client can send anything, so every message must pass this test.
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

    // The targets. Each function sends message.Encoded and gives message.Text to its hook.

    // To a player or the console.
    void SendPrivateChat(ChatID sender, ChatID target, unsigned int senderWord, ChatMessage& message)
    {
        if (g_PrivateChatHook != nullptr)
        {
            if (sender.ID == ChatAddress::CONSOLE)
                g_PrivateChatHook(message.Text, (int)target.GetPlayerID());
            else if (target.ID == ChatAddress::CONSOLE)
                g_PrivateChatHook(message.Text, (int)senderWord);
        }
        bool const targetIsPlayer = g_Players.IsValid(target.GetPlayerID());
        if (targetIsPlayer)
            g_ChatClientInterface->SendCommonChatMsg(target, sender, message.EncodedSize, message.Encoded);
        // The sender gets a copy.
        if (!targetIsPlayer || sender.GetPlayerID() != target.GetPlayerID())
            g_ChatClientInterface->SendCommonChatMsg(sender, target, message.EncodedSize, message.Encoded);
    }

    // Only for admins and the console.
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
            g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(slot->ClientID), target,
                                                      message.EncodedSize, message.Encoded);
        }
    }

    // To the system of the sender or to systemID.
    void SendSystemChat(ChatID target, PlayerData* senderSlot, int systemID, ChatMessage& message)
    {
        if (senderSlot == nullptr && systemID == NO_CHAT_SYSTEM_ID)
        {
            ChatNotice(__LINE__, "System chat attempted without a player or console system.\n");
            return;
        }
        PlayerData* slot = g_Players.TraverseActive(nullptr);
        if (g_SystemChatHook != nullptr)
            g_SystemChatHook(message.Text, senderSlot != nullptr
                                             ? (int)senderSlot->SystemID : systemID);
        for (; slot != nullptr; slot = g_Players.TraverseActive(slot))
        {
            if ((senderSlot != nullptr && slot->SystemID == senderSlot->SystemID) ||
                (int)slot->SystemID == systemID)
            {
                g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(slot->ClientID), target,
                                                          message.EncodedSize, message.Encoded);
            }
        }
    }

    // To the players whose objects the sender sees, and to the sender.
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
                g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(*it), target,
                                                          message.EncodedSize, message.Encoded);
            }
        }
        g_ChatClientInterface->SendCommonChatMsg(sender, target, message.EncodedSize, message.Encoded);
    }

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

    void ChatCommands_Build()
    {
        if (s_ChatCommandsBuilt)
            return;
        // [^\n] stands for '.', which would also exclude '\r'.
        const std::wstring space = ChatCommand_SpaceClass();
        s_ChatCommands.push_back(ChatCommand_Make((L"^echo" + space + L"+([^\n]*)").c_str(), ChatCommand_Echo));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(invite|i)" + space + L"+([^\n]*)").c_str(), ChatCommand_Invite));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(join|j)" + space + L"+([^\n]*)").c_str(), ChatCommand_Join));
        s_ChatCommands.push_back(ChatCommand_Make(L"^(leave|lv)", ChatCommand_Leave));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(universe|u)" + space + L"+([^\n]*)").c_str(), ChatCommand_Universe));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(system|s)" + space + L"+([^\n]*)").c_str(), ChatCommand_System));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(local|l)" + space + L"+([^\n]*)").c_str(), ChatCommand_Local));
        s_ChatCommands.push_back(ChatCommand_Make((L"^(group|g)" + space + L"+([^\n]*)").c_str(), ChatCommand_Group));
        // Decomp-only.
        s_ChatCommands.push_back(ChatCommand_Make((L"^teleport(?:" + space + L"+([^\n]*))?$").c_str(),
                                                  ChatCommand_Teleport));
        s_ChatCommandsBuilt = true;
    }

    // An invitation, a join or a leave. Data of another size is ignored.
    void HandleGroupControl(unsigned int playerID, const void* data, unsigned long size)
    {
        if (size != sizeof(ChatGroupControl))
            return;
        const ChatGroupControl* const control = static_cast<const ChatGroupControl*>(data);
        switch (control->Type)
        {
        case BaseGroupMessage::INVITE:
            ChatGroup_Invite(playerID, control->ClientID, nullptr);
            break;
        case BaseGroupMessage::LEAVE:
            ChatGroup_Leave(playerID);
            break;
        case BaseGroupMessage::JOIN:
            ChatGroup_Join(playerID, control->ClientID, nullptr);
            break;
        }
    }

    // Runs the command in text, a chat line after its '/'. false when the command leaves nothing to
    // send. Otherwise context has the message to send, which is the old one without a command.
    bool RunChatCommand(ChatCommandContext& context, const wchar_t* text)
    {
        // The later commands of the table are tested first.
        std::list<ChatCommand>::reverse_iterator it = s_ChatCommands.rbegin();
        for (; it != s_ChatCommands.rend(); ++it)
        {
            if (it->Match(&context, text))
                return context.PassThrough;
        }
        return true;
    }

    // Writes "<name>: " and data to message.Encoded. A text that does not fit becomes a red
    // "<message too big>". senderSlot is null for the console.
    bool EncodeWithSenderName(PlayerData* senderSlot, const void* data, unsigned long size,
                              ChatMessage& message)
    {
        RenderDisplayList rdl;
        if (senderSlot != nullptr)
        {
            Server_RdlAppend(rdl, CStyleNode(TEXT_STYLE_PLAYER_NAME));
            const wchar_t* const name =
                senderSlot->HasSelectedCharacter() ? senderSlot->GetCharacterName() : L"<unnamed>";
            Server_RdlAppend(rdl, CTextNode(name, TEXT_TO_TERMINATOR));
        }
        else
        {
            Server_RdlAppend(rdl, CStyleNode(TEXT_STYLE_CONSOLE_NAME));
            Server_RdlAppend(rdl, CTextNode(L"CONSOLE", TEXT_TO_TERMINATOR));
        }
        Server_RdlAppend(rdl, CTextNode(L": ", TEXT_TO_TERMINATOR));
        if (!s_ChatWriter.WriteBuffer(rdl, message.Encoded, sizeof(message.Encoded), message.EncodedSize))
        {
            ChatNotice(__LINE__, "Failed to encode chat sender name.\n");
            return false;
        }

        if (message.EncodedSize + size <= sizeof(message.Encoded))
        {
            memcpy(message.Encoded + message.EncodedSize, data, size);
            message.EncodedSize += size;
            return true;
        }

        TextRenderAttributes attrs;
        attrs.Packed = CHAT_TOO_BIG_ATTRIBUTES;
        Server_RdlAppend(rdl, CTRANode(attrs, ALL_TEXT_ATTRIBUTES, 0));
        Server_RdlAppend(rdl, CTextNode(L"<message too big>", TEXT_TO_TERMINATOR));
        if (!s_ChatWriter.WriteBuffer(rdl, message.Encoded, sizeof(message.Encoded), message.EncodedSize))
        {
            ChatNotice(__LINE__, "Failed to encode \"too big chat\" error message.\n");
            return false;
        }
        return true;
    }
} // namespace

// Decomp-only.
bool Server_IsChatCommand(const wchar_t* text)
{
    ChatCommands_Build();
    for (const ChatCommand& command : s_ChatCommands)
    {
        if (command.Pattern != nullptr &&
            std::regex_search(text, *command.Pattern, std::regex_constants::match_continuous))
            return true;
    }
    return false;
}

// Retail: 0x06d191b0
void Server_SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID)
{
    ChatCommands_Build();

    if (target.ID == ChatAddress::GROUP_CONTROL)
    {
        HandleGroupControl(sender.GetPlayerID(), data, size);
        return;
    }

    // Freelancer 1.1 passes on any data.
    if (!Server_IsWholeRdlBuffer(data, size))
        return;

    // decodedSize is not set by the function, so it starts with 1.
    ChatMessage message;
    unsigned int decodedSize = 1;
    s_ChatReader.ExtractTextFromBuffer(message.Text, CHAT_TEXT_CAPACITY, decodedSize,
                                         static_cast<const char*>(data), size);

    if (decodedSize != 0 && message.Text[0] == L'/')
    {
        ChatCommandContext context;
        context.Sender = sender;
        context.Target = target;
        context.Data = static_cast<const char*>(data);
        context.Size = size;
        context.PassThrough = false;
        if (!RunChatCommand(context, message.Text + 1))
            return;
        sender = context.Sender;
        target = context.Target;
        data = context.Data;
        size = context.Size;
    }

    const unsigned int senderWord = sender.GetPlayerID();
    PlayerData* const senderSlot = g_Players.IsValid(senderWord) ? &g_Players[senderWord] : nullptr;
    if (!EncodeWithSenderName(senderSlot, data, size, message))
        return;

    // The hooks get the text with the name.
    s_ChatReader.ExtractTextFromBuffer(message.Text, CHAT_TEXT_CAPACITY, decodedSize,
                                         message.Encoded, message.EncodedSize);

    if (((target.ID >> CHAT_CHANNEL_SHIFT) & CHAT_CHANNEL_MASK) == 0)
    {
        SendPrivateChat(sender, target, senderWord, message);
        return;
    }
    switch (target.ID)
    {
    case ChatAddress::UNIVERSE:
        SendUniverseChat(target, senderSlot, senderWord, message);
        break;
    case ChatAddress::SYSTEM:
        SendSystemChat(target, senderSlot, systemID, message);
        break;
    case ChatAddress::LOCAL:
        SendLocalChat(sender, target, senderSlot, senderWord, message);
        break;
    case ChatAddress::GROUP:
        SendGroupChat(senderSlot, message);
        break;
    default:
        ChatNotice(__LINE__, "Received message to unknown chat list. Ignoring.\n");
        break;
    }
}

void IServerImpl::SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID)
{
    // Decomp-only: a plugin can drop the message or change its target.
    ServerPluginsChatLine line;
    if (!ServerPluginsSubmitChatBefore(line, sender, size, data, target, systemID,
                                       Server_IsWholeRdlBuffer(data, size)))
    {
        Server_SubmitChat(sender, size, data, ChatID(line.Args.Target), systemID);
    }
    ServerPluginsSubmitChatAfter(line);
}

// The hooks get the decoded text.
typedef void (__cdecl *ChatHookFn)(wchar_t*, int);

SERVER_API ChatHookFn g_UniverseChatHook = nullptr;

SERVER_API ChatHookFn g_PrivateChatHook = nullptr;

SERVER_API ChatHookFn g_SystemChatHook = nullptr;
