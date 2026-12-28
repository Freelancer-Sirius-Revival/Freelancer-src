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

// Helpers local to this file.
namespace
{
    // The ship of the player carries the id of its group. Nothing happens for a player on a base.
    void SetShipGroup(PlayerData const& player, PlayerGroupID groupID)
    {
        CSrvGameObject const* const shipObj = Server_LookupGameObject(player.ShipObjectID);
        if (shipObj == nullptr)
            return;
        CObject const* const cobj = shipObj->Cobject();
        if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_SHIP))
            return;
        const_cast<CShip*>(static_cast<CShip const*>(cobj))->GroupID = groupID;
        SysDB::SysMapType::iterator const system = SysDB::g_SysMap.find(player.SystemID);
        if (system != SysDB::g_SysMap.end())
            system->second.SendGroupChange(player.ShipObjectID);
    }
} // namespace

// Tells the members and the new one about each other. The mission of the group goes to the new
// member; a group without a mission takes over his. Does not test whether the group is full.
// Retail: 0x06d5b610
bool CPlayerGroup::AddMember(GameClientID playerID)
{
    PlayerData& joiner = g_Players[playerID];                                 // not tested

    for (GameClientID memberID : m_Members)
    {
        Server_SendGroupMessage(memberID, BaseGroupMessage::MEMBER_JOINED, ChatIDForPlayer(playerID).ID);
    }
    for (GameClientID memberID : m_Members)
    {
        Server_SendGroupMessage(playerID, BaseGroupMessage::MEMBER_JOINED, ChatIDForPlayer(memberID).ID);
    }

    ContentControllerID const groupMission = GetMissionID();
    GameClientID const groupSetBy = GetMissionSetBy();
    ContentControllerID const joinerMission = joiner.GroupMissionID;
    if (joinerMission == NO_CONTROLLER_ID || groupMission != NO_CONTROLLER_ID)
    {
        joiner.SetGroupMission(groupMission, groupSetBy);
        g_ClientInterface->SendServerMiscObjUpdateMission(playerID, groupMission, groupSetBy);
    }
    else
    {
        GameClientID const joinerSetBy = joiner.GroupMissionSetBy;
        for (GameClientID memberID : m_Members)
        {
            PlayerData& member = g_Players[memberID];
            member.SetGroupMission(joinerMission, joinerSetBy);
            g_ClientInterface->SendServerMiscObjUpdateMission(memberID, joinerMission, joinerSetBy);
        }
    }

    m_Members.insert(playerID);
    g_Players.SendGroupID(playerID, m_GroupID);
    joiner.Group = this;
    SendToAll<Message::GROUP_MEMBER_JOINED>(playerID);

    SetShipGroup(joiner, m_GroupID);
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

    for (GameClientID memberID : m_Members)
    {
        Server_SendGroupMessage(memberID, BaseGroupMessage::MEMBER_LEFT, ChatIDForPlayer(playerID).ID);
    }
    Server_SendGroupMessage(playerID, BaseGroupMessage::MEMBER_REMOVED_FROM_GROUP, ChatIDForPlayer(playerID).ID);

    leaver.SetGroupMission(NO_CONTROLLER_ID, NO_CLIENT_ID);
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, NO_CONTROLLER_ID, NO_CLIENT_ID);

    ServerSetMissionObjectivesInfo const noObjectives;
    g_ClientInterface->SendServerSetMissionObjectives(playerID, noObjectives);

    g_Players.SendGroupID(playerID, NO_PLAYER_GROUP_ID);
    leaver.Group = nullptr;

    SetShipGroup(leaver, NO_PLAYER_GROUP_ID);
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

// Retail: 0x06d5bb80
unsigned int CPlayerGroup::GetMemberCount() const { return (unsigned int)m_Members.size(); }
// Retail: 0x06d5bcf0
unsigned int CPlayerGroup::GetInviteCount() const { return (unsigned int)m_Invites.size(); }
// Retail: 0x06ce10f0
PlayerGroupID CPlayerGroup::GetID() const { return m_GroupID; }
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
    DelInvite(playerID);
    RemoveMember(playerID);
}

void CPlayerGroup::DelAllInvites(GameClientID playerID)
{
    for (auto const& [groupID, group] : s_GroupIDToGroupPtrMap)
        group->DelInvite(playerID);
}

// Sends a control message of 8 bytes to every member.
// Retail: 0x06d5bdc0
void CPlayerGroup::SendGroup(BaseGroupMessage::Type msgType, unsigned int param)
{
    for (GameClientID memberID : m_Members)
    {
        Server_SendGroupMessage(memberID, msgType, param);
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

    for (GameClientID memberID : m_Members)
    {
        Server_SendStyledChat((unsigned short)style, ChatIDForPlayer(memberID).ID,
                              L"%s", formattedMsg);
    }
}

// Retail: 0x06d5bf20
void CPlayerGroup::DeliverChat(unsigned long size, const void* data)
{
    for (GameClientID memberID : m_Members)
    {
        g_ChatClientInterface->SendCommonChatMsg(ChatIDForPlayer(memberID), ChatID(ChatAddress::GROUP),
                                                  size, data);
    }
}

// Retail: 0x06d5bfd0
void CPlayerGroup::SetMissionObjectives(MissionObjectives const& objs)
{
    for (GameClientID memberID : m_Members)
    {
        g_ClientInterface->SendServerSetMissionObjectives(memberID, objs);
    }
}

// Retail: 0x06d5c050
void CPlayerGroup::SetMissionMessage(SetMissionMessageInfo const& msg)
{
    for (GameClientID memberID : m_Members)
    {
        g_ClientInterface->SendServerSetMissionMessage(memberID, msg);
    }
}

// Appends to outMembers, in the order of the ids.
// Retail: 0x06d5c0d0
void CPlayerGroup::StoreMemberList(std::vector<GameClientID>& outMembers)
{
    for (GameClientID memberID : m_Members)
    {
        outMembers.push_back(memberID);
    }
}

// Every member gets the full amount.
// Retail: 0x06d5c2b0
void CPlayerGroup::RewardMembers(int amount)
{
    for (GameClientID memberID : m_Members)
    {
        g_Players[memberID].AdjustCash(amount, true);
    }
}

// The group has no mission field: this is the first mission found among its members.
// Retail: 0x06d5c330
ContentControllerID CPlayerGroup::GetMissionID() const
{
    for (GameClientID memberID : m_Members)
    {
        if (g_Players[memberID].GroupMissionID != NO_CONTROLLER_ID)
        {
            return g_Players[memberID].GroupMissionID;
        }
    }
    return NO_CONTROLLER_ID;
}

// Retail: 0x06d5c3b0
GameClientID CPlayerGroup::GetMissionSetBy() const
{
    for (GameClientID memberID : m_Members)
    {
        if (g_Players[memberID].GroupMissionSetBy != NO_CLIENT_ID)
        {
            return g_Players[memberID].GroupMissionSetBy;
        }
    }
    return NO_CLIENT_ID;
}

// Retail: 0x06d5c430
void CPlayerGroup::SetMissionID(ContentControllerID missionID, GameClientID setBy)
{
    for (GameClientID memberID : m_Members)
    {
        PlayerData& player = g_Players[memberID];
        player.SetGroupMission(missionID, setBy);
        g_ClientInterface->SendServerMiscObjUpdateMission(memberID, missionID, setBy);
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
