// CPlayerGroup: members, invitations, chat and mission of a group of players.
//
// Retail: Server.dll, class CPlayerGroup.

#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "DALib/MD5Hash.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <list>
#include <set>
#include <io.h>
#include <wchar.h>
#include <stdarg.h>

using pub::Controller::Message;
using pub::Controller::SendToAll;

class IClient;

// All groups by id.
CPlayerGroup::GroupMapType CPlayerGroup::s_GroupIDToGroupPtrMap;

// The id of a deleted group is used again when it was the last one.
PlayerGroupID CPlayerGroup::s_UIGroupID = NO_PLAYER_GROUP_ID;

// Retail: 0x06d5b320
CPlayerGroup::CPlayerGroup()
{
    s_UIGroupID = (PlayerGroupID)((unsigned int)s_UIGroupID + 1);
    m_GroupID = s_UIGroupID;
    s_GroupIDToGroupPtrMap[m_GroupID] = this;
}

// Retail: 0x06d5b440
CPlayerGroup::~CPlayerGroup()
{
    if (m_GroupID == s_UIGroupID)
    {
        s_UIGroupID = (PlayerGroupID)((unsigned int)s_UIGroupID - 1);
    }
    s_GroupIDToGroupPtrMap.erase(m_GroupID);
}

// Retail: 0x06d5b5c0
CPlayerGroup* CPlayerGroup::FromGroupID(PlayerGroupID groupID)
{
    GroupMapType::iterator it = s_GroupIDToGroupPtrMap.find(groupID);
    if (it != s_GroupIDToGroupPtrMap.end())
    {
        return it->second;
    }
    return nullptr;
}

// Tells the members and the new one about each other. The mission of the group goes to the new
// member; a group without a mission takes over his. Does not test whether the group is full.
// Retail: 0x06d5b610
bool CPlayerGroup::AddMember(GameClientID playerID)
{
    PlayerData& joiner = g_Players[playerID];                                 // not tested

    std::set<GameClientID>::const_iterator it;
    for (it = m_Members.begin(); it != m_Members.end(); ++it)
    {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_JOINED;
        payload.Param = (unsigned int)playerID & CHAT_PLAYER_MASK;
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(*it), ChatID(ChatAddress::GROUP_CONTROL),
                                                  sizeof(payload), &payload);
    }
    for (it = m_Members.begin(); it != m_Members.end(); ++it)
    {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_JOINED;
        payload.Param = (unsigned int)*it & CHAT_PLAYER_MASK;
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(playerID), ChatID(ChatAddress::GROUP_CONTROL),
                                                  sizeof(payload), &payload);
    }

    ContentControllerID groupMission = NO_CONTROLLER_ID;
    for (it = m_Members.begin(); it != m_Members.end(); ++it)
    {
        if (g_Players[*it].GroupMissionID != NO_CONTROLLER_ID)
        {
            groupMission = g_Players[*it].GroupMissionID;
            break;
        }
    }
    GameClientID groupSetBy = NO_CLIENT_ID;
    for (it = m_Members.begin(); it != m_Members.end(); ++it)
    {
        if (g_Players[*it].GroupMissionSetBy != NO_CLIENT_ID)
        {
            groupSetBy = g_Players[*it].GroupMissionSetBy;
            break;
        }
    }

    ContentControllerID const joinerMission = joiner.GroupMissionID;
    if (joinerMission == NO_CONTROLLER_ID || groupMission != NO_CONTROLLER_ID)
    {
        joiner.SetGroupMission(groupMission, groupSetBy);
        g_ClientInterface->SendServerMiscObjUpdateMission(playerID, groupMission, groupSetBy);
    }
    else
    {
        GameClientID const joinerSetBy = joiner.GroupMissionSetBy;
        for (it = m_Members.begin(); it != m_Members.end(); ++it)
        {
            PlayerData& member = g_Players[*it];
            member.SetGroupMission(joinerMission, joinerSetBy);
            g_ClientInterface->SendServerMiscObjUpdateMission(*it, joinerMission, joinerSetBy);
        }
    }

    m_Members.insert(playerID);
    g_Players.SendGroupID(playerID, m_GroupID);
    joiner.Group = this;
    SendToAll<Message::GROUP_MEMBER_JOINED>(playerID);

    // The ship carries the id of its group.
    CSrvGameObject const* const shipObj = Server_LookupGameObject(joiner.ShipObjectID);
    if (shipObj == nullptr)
        return true;
    CObject const* const cobj = shipObj->Cobject();
    if (cobj == nullptr)
        return true;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(cobj))->GroupID = m_GroupID;
    SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(joiner.SystemID);
    if (system != SysDB::g_SysMap.end())
        system->second.SendGroupChange(joiner.ShipObjectID);
    return true;
}

// The controllers are told while the player is still a member. He loses the mission of the group.
// Retail: 0x06d5b920
bool CPlayerGroup::DelMember(GameClientID playerID)
{
    std::set<GameClientID>::iterator found = m_Members.find(playerID);
    if (found == m_Members.end())
        return false;

    SendToAll<Message::GROUP_MEMBER_LEFT>(playerID);
    m_Members.erase(found);

    PlayerData& leaver = g_Players[playerID];                                // not tested

    std::set<GameClientID>::const_iterator it;
    for (it = m_Members.begin(); it != m_Members.end(); ++it)
    {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_LEFT;
        payload.Param = (unsigned int)playerID & CHAT_PLAYER_MASK;
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(*it), ChatID(ChatAddress::GROUP_CONTROL),
                                                  sizeof(payload), &payload);
    }
    {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_REMOVED_FROM_GROUP;
        payload.Param = (unsigned int)playerID & CHAT_PLAYER_MASK;
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(playerID), ChatID(ChatAddress::GROUP_CONTROL),
                                                  sizeof(payload), &payload);
    }

    leaver.SetGroupMission(NO_CONTROLLER_ID, NO_CLIENT_ID);
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, NO_CONTROLLER_ID, NO_CLIENT_ID);

    ServerSetMissionObjectivesInfo noObjectives;
    noObjectives.MissionID = NO_CONTROLLER_ID;
    noObjectives.Entries = nullptr;
    noObjectives.Count = 0;
    noObjectives.MissionType = 0;
    g_ClientInterface->SendServerSetMissionObjectives(playerID, noObjectives);

    g_Players.SendGroupID(playerID, NO_PLAYER_GROUP_ID);
    leaver.Group = nullptr;

    CSrvGameObject const* const shipObj = Server_LookupGameObject(leaver.ShipObjectID);
    if (shipObj == nullptr)
        return true;
    CObject const* const cobj = shipObj->Cobject();
    if (cobj == nullptr)
        return true;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(cobj))->GroupID = NO_PLAYER_GROUP_ID;
    SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(leaver.SystemID);
    if (system != SysDB::g_SysMap.end())
        system->second.SendGroupChange(leaver.ShipObjectID);
    return true;
}

// Retail: 0x06d5bb90
bool CPlayerGroup::IsMember(GameClientID playerID) const
{
    return m_Members.find(playerID) != m_Members.end();
}

// Always true.
// Retail: 0x06d5bbf0
bool CPlayerGroup::AddInvite(GameClientID playerID)
{
    m_Invites.insert(playerID);
    return true;
}

// Retail: 0x06d5bc90
bool CPlayerGroup::DelInvite(GameClientID playerID)
{
    std::set<GameClientID>::iterator it = m_Invites.find(playerID);
    if (it == m_Invites.end())
    {
        return false;
    }
    m_Invites.erase(it);
    return true;
}

// Retail: 0x06d5bd00
bool CPlayerGroup::IsInvited(GameClientID playerID) const
{
    return m_Invites.find(playerID) != m_Invites.end();
}

// Not const, because that would change the exported names.
// Retail: 0x06d5bb80
unsigned int CPlayerGroup::GetMemberCount() const { return (unsigned int)m_Members.size(); }
// Retail: 0x06d5bcf0
unsigned int CPlayerGroup::GetInviteCount() const { return (unsigned int)m_Invites.size(); }
// Retail: 0x06ce10f0
PlayerGroupID CPlayerGroup::GetID() { return m_GroupID; }
// Tests for eight members. The chat commands use the configured limit instead.
// Retail: 0x06ce10e0
bool CPlayerGroup::IsFull() const { return m_Members.size() >= DEFAULT_GROUP_MEMBERS; }

void CPlayerGroup::RemoveMember(GameClientID playerID)
{
    DelMember(playerID);
    if (m_Members.empty())
    {
        delete this;
    }
}

// Retail: 0x06d5bd60
void CPlayerGroup::HandleClientLogout(GameClientID playerID)
{
    std::set<GameClientID>::iterator it = m_Invites.find(playerID);
    if (it != m_Invites.end())
    {
        m_Invites.erase(it);
    }
    RemoveMember(playerID);
}

// Sends a control message of 8 bytes to every member.
// Retail: 0x06d5bdc0
void CPlayerGroup::SendGroup(BaseGroupMessage::Type msgType, unsigned int param)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)msgType;
        payload.Param = param;
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(*it), ChatID(ChatAddress::GROUP_CONTROL),
                                                  sizeof(payload), &payload);
    }
}

// A longer text is cut. style is a style of the chat, not a sender.
// Retail: 0x06d5be60
void CPlayerGroup::SendChat(int style, const wchar_t* msg, ...)
{
    wchar_t formattedMsg[CHAT_TEXT_CAPACITY];
    va_list args;
    va_start(args, msg);
    _vsnwprintf_s(formattedMsg, CHAT_TEXT_CAPACITY, _TRUNCATE, msg, args);
    va_end(args);

    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        Server_SendStyledChat((unsigned short)style, ChatIDForPlayer(*it).ID,
                              L"%s", formattedMsg);
    }
}

// msgType is the size of msgData in bytes.
// Retail: 0x06d5bf20
void CPlayerGroup::DeliverChat(unsigned long msgType, const void* msgData)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(*it), ChatID(ChatAddress::GROUP),
                                                  msgType, msgData);
    }
}

// Retail: 0x06d5bfd0
void CPlayerGroup::SetMissionObjectives(MissionObjectives const& objs)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        g_ClientInterface->SendServerSetMissionObjectives(*it, objs);
    }
}

// Retail: 0x06d5c050
void CPlayerGroup::SetMissionMessage(SetMissionMessageInfo const& msg)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        g_ClientInterface->SendServerSetMissionMessage(*it, msg);
    }
}

// Appends to outMembers, in the order of the ids.
// Retail: 0x06d5c0d0
void CPlayerGroup::StoreMemberList(std::vector<GameClientID>& outMembers)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        outMembers.push_back(*it);
    }
}

// Every member gets the full amount.
// Retail: 0x06d5c2b0
void CPlayerGroup::RewardMembers(int amount)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        g_Players[*it].AdjustCash(amount, true);
    }
}

// The group has no mission field: this is the first mission found among its members.
// Retail: 0x06d5c330
ContentControllerID CPlayerGroup::GetMissionID() const
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        if (g_Players[*it].GroupMissionID != NO_CONTROLLER_ID)
        {
            return g_Players[*it].GroupMissionID;
        }
    }
    return NO_CONTROLLER_ID;
}

// Retail: 0x06d5c3b0
GameClientID CPlayerGroup::GetMissionSetBy() const
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        if (g_Players[*it].GroupMissionSetBy != NO_CLIENT_ID)
        {
            return g_Players[*it].GroupMissionSetBy;
        }
    }
    return NO_CLIENT_ID;
}

// Retail: 0x06d5c430
void CPlayerGroup::SetMissionID(ContentControllerID missionID, GameClientID setBy)
{
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it)
    {
        PlayerData& player = g_Players[*it];
        player.SetGroupMission(missionID, setBy);
        g_ClientInterface->SendServerMiscObjUpdateMission(*it, missionID, setBy);
    }
}

// In the order of the ids. 0 for an invalid index.
// Retail: 0x06d5c4c0
GameClientID CPlayerGroup::GetMember(int index) const
{
    if (index < 0 || (unsigned int)index >= m_Members.size())
    {
        return NO_CLIENT_ID;
    }
    std::set<GameClientID>::const_iterator it = m_Members.begin();
    for (int i = 0; i < index; ++i)
    {
        ++it;
    }
    return *it;
}
