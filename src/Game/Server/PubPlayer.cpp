// pub::Player: the functions for one player, by session id.
//
// Retail: Server.dll, namespace pub::Player.

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/PlayerDB.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"
#include "Common/ResaleFractions.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include "AntiCheat.h"
#include <windows.h>
#include <cstdint>
#include <memory>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

// Constants local to this file.
namespace
{
    constexpr int STAT_UNAVAILABLE = -1;
    constexpr float HEALTH_UNAVAILABLE = -1.0f;

    constexpr unsigned int MONKEY_HEAD_ID = 0x88db0044;
    constexpr unsigned int ROBOT_BODY_ID = 0x8dffc147;
    constexpr unsigned int ROBOT_LEFT_HAND_ID = 0x9dc4c883;
    constexpr unsigned int ROBOT_RIGHT_HAND_ID = 0x93582d4f;
    constexpr unsigned int TRENT_COSTUME_ID = 0xb8249f07;
} // namespace

namespace pub
{

namespace Player
{

// Also finds an object destroyed in this update, so that the client still gets the removal of its
// mark.
// Retail: 0x06d54970
SERVER_API int __cdecl MarkObj(GameClientID playerID, WorldObjectID objectID, MarkObjMode markType)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* obj = Server_LookupGameObject(objectID);
    if (!obj) return -3;
    obj->MarkForPlayer(playerID, markType);
    g_ClientInterface->SendServerMarkObj(playerID, objectID, markType);
    return 0;
}

// Retail: 0x06d54a10
SERVER_API int __cdecl CfgInterfaceNotification(GameClientID playerID, unsigned int notifType,
                                      bool enable, int param)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PayloadServerCfgInterfaceNotification payload;
    payload.NotifType = notifType;
    payload.Param = (unsigned int)param;
    payload.Enable = enable ? 1u : 0u;
    g_ClientInterface->SendServerCfgInterfaceNotification(playerID, payload);
    return 0;
}

// Retail: 0x06d54a80
SERVER_API int __cdecl GetSystem(const GameClientID& playerID, StarSystemID& outSystemID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outSystemID = player->SystemID;
    return 0;
}

// 0 for a docked player.
// Retail: 0x06d54ad0
SERVER_API int __cdecl GetShip(const GameClientID& playerID, WorldObjectID& outShipObjID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outShipObjID = player->ShipObjectID;
    return 0;
}

// Also for a docked player.
// Retail: 0x06d54b20
SERVER_API int __cdecl GetShipID(const GameClientID& playerID, GameArchetypeID& outShipArch)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outShipArch = player->GetShipArchetype();
    return 0;
}

// NO_VIBE_ID for an unknown player.
// Retail: 0x06d54b70
SERVER_API int __cdecl GetRep(const GameClientID& playerID, int& outRep)
{
    outRep = NO_VIBE_ID;
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outRep = player->RepVibe;
    return 0;
}

// Retail: 0x06d54bd0
SERVER_API int __cdecl GetBase(const GameClientID& playerID, UniverseBaseID& outBaseID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outBaseID = player->CurrentBase;
    return 0;
}

// Retail: 0x06d54c20
SERVER_API int __cdecl GetLocation(const GameClientID& playerID, BaseRoomID& outLocationID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outLocationID = player->CurrentLocation;
    return 0;
}

// Retail: 0x06d54c70
SERVER_API int __cdecl GetCharacter(const GameClientID& playerID, unsigned int& outCharID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    outCharID = g_Players[playerID].CharID;
    return 0;
}

// -1.0 for an unknown player.
// Retail: 0x06d54cc0
SERVER_API int __cdecl GetRelativeHealth(const GameClientID& playerID, float& outHealth)
{
    outHealth = HEALTH_UNAVAILABLE;
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outHealth = player->GetRelativeHealth();
    return 0;
}

// Everything that is not mounted. The good id can be 0.
// Retail: 0x06d54d20
SERVER_API int __cdecl EnumerateCargo(const GameClientID& playerID, CCargoEnumerator& enumerator)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    for (EquipDesc const& item : player->GetEquipment())
    {
        if (item.Equipped)
            continue;
        TradeGoodID const goodID = Arch2Good(item.ArchID);
        enumerator.NotifyCargo(goodID, item.Count, item.ID);
    }
    return 0;
}

// Retail: 0x06d54db0
SERVER_API int __cdecl GetRemainingHoldSize(const GameClientID& playerID, float& outRemaining)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(player->GetShipArchetype(), holdSize);
    outRemaining = (float)holdSize - player->GetEquipment().GetCargoSpaceOccupied();
    return 0;
}

// Helpers local to this file.
namespace
{
    // The ship of a player in space and its system. false for a ship in a jump, which is in no system;
    // functionName is for the line in the log.
    bool FindCargoShip(GameClientID playerID, char const* functionName, CSrvGameObject*& outShip,
                       CStarSystem*& outSystem)
    {
        if (!Server_FindObject(g_Players[playerID].ShipObjectID, outShip, outSystem))
            return false;
        if (outSystem != nullptr)
            return true;
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: %s for player %u during a jump; the cargo is not changed\n",
              __FILE__, __LINE__, functionName, (unsigned int)playerID);
        return false;
    }
} // namespace

// Puts the cargo into the ship in space or into the hold of a docked player. Mission cargo does
// not join other stacks.
// Retail: 0x06d54e90
SERVER_API int __cdecl AddCargo(const GameClientID& playerID, const TradeGoodID& goodID,
                     unsigned int quantity, float health, bool missionFlag)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    // Also refuses NaN.
    if (!(health >= 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if (health > 1.0f) return PUB_RESULT_INVALID_ARGUMENT;
    PlayerSlot* player = &g_Players[playerID];

    if (player->ShipObjectID != NO_OBJECT_ID)
    {
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!FindCargoShip(playerID, "AddCargo", shipObj, shipSys))
            return PUB_RESULT_NOT_FOUND;
        shipSys->AddCargo(shipObj, Good2Arch(goodID), quantity, health,
                           missionFlag);
        return 0;
    }

    GameArchetypeID const archID = Good2Arch(goodID);
    player->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                     (int)quantity, health, /*equipped*/false,
                     missionFlag, /*notify*/true);
    return 0;
}

// PUB_RESULT_NOT_FOUND for a ship in a jump.
// Retail: 0x06d54fb0
SERVER_API int __cdecl RemoveCargo(const GameClientID& playerID, unsigned short cargoSlot, unsigned int quantity)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = &g_Players[playerID];

    if (player->ShipObjectID != NO_OBJECT_ID)
    {
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!FindCargoShip(playerID, "RemoveCargo", shipObj, shipSys))
            return PUB_RESULT_NOT_FOUND;
        shipSys->RemoveCargo(shipObj, cargoSlot, (int)quantity);
        return 0;
    }

    player->RemoveEquipment(cargoSlot, (int)quantity, /*notify*/true);
    return 0;
}

// Every item gets a new id.
// Retail: 0x06d550a0
SERVER_API int __cdecl SetShipAndLoadout(const GameClientID& playerID, GameArchetypeID shipArchID,
                                          const EquipDescVector& loadout)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    player->SetShipArch(shipArchID);

    EquipDescList fresh;
    for (EquipDesc const& item : loadout)
    {
        EquipDesc copy(item);
        copy.SetID(SUBOBJ_ID_NONE);
        fresh.AddEquipmentItem(copy, false);
    }
    player->LoadEquipment(fresh);
    return 0;
}

// Retail: 0x06d55220
SERVER_API int __cdecl GetRank(const GameClientID& playerID, int& outRank)
{
    outRank = 0;
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outRank = (int)player->GetRankLevel();
    return 0;
}

// Retail: 0x06d55280
SERVER_API int __cdecl GetMoneyNeededToNextRank(const GameClientID& playerID, int& outMoney)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outMoney = player->MoneyNeededToNextRank;
    return 0;
}

// The ship and the equipment at the resale prices. Equipment that is not stackable also loses
// value with its damage.
// Retail: 0x06d552d0
SERVER_API int __cdecl GetAssetValue(const GameClientID& playerID, float& outValue)
{
    outValue = 0.0f;
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    GameArchetypeID const shipArch = player->GetShipArchetype();
    if (!IsSetID(shipArch)) return PUB_RESULT_NOT_FOUND;

    GoodInfoList const* goodList = GoodListGet();
    if (!goodList) return PUB_RESULT_NOT_FOUND;

    const CGoodInfo* shipGood = goodList->FindByShipArch(shipArch);
    if (!shipGood) return PUB_RESULT_NOT_FOUND;

    outValue = Resale::g_ShipFraction * shipGood->Price;

    for (EquipDesc const& item : player->GetEquipment())
    {
        if (!IsSetID(item.ArchID)) continue;
        const CGoodInfo* itemGood = GoodList::FindByArchetype(item.ArchID);
        if (!itemGood) continue;

        if (itemGood->Combinable)
        {
            outValue += (float)item.Count * itemGood->Price;
        }
        else
        {
            int const unit = (int)(item.Health * itemGood->Price);
            outValue += (float)(unit * item.Count) * Resale::g_UsedEquipmentFraction;
        }
    }
    return 0;
}

// Always counts as earned money. In multiplayer the cash only changes with a selected character,
// and the result is 0 in any case.
// Retail: 0x06d553c0
SERVER_API int __cdecl AdjustCash(const GameClientID& playerID, int amount)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    player->AdjustCash(amount, true);
    return 0;
}

// Retail: 0x06d55480
SERVER_API int __cdecl InspectCash(const GameClientID& playerID, int& outCash)
{
    outCash = 0;
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outCash = player->GetCash();
    return 0;
}

// Retail: 0x06d55500
SERVER_API int __cdecl SetInitialPos(const GameClientID& playerID, const Vector& position)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->InitialPos = position;
    return 0;
}

// Retail: 0x06d55560
SERVER_API int __cdecl SetInitialOrnt(const GameClientID& playerID, const Matrix& orientation)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->InitialOrnt = orientation;
    return 0;
}

// -1 for an unknown player.
// Retail: 0x06d555c0
SERVER_API int __cdecl GetNumKills(const GameClientID& playerID, int& outKills)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) { outKills = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    outKills = player->NumKills;
    return 0;
}

// Retail: 0x06d55620
SERVER_API int __cdecl SetNumKills(const GameClientID& playerID, int kills)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->NumKills = kills;
    g_ClientInterface->SendServerSetNumKills(player->ClientID, kills);
    return 0;
}

// -1 for an unknown player.
// Retail: 0x06d55690
SERVER_API int __cdecl GetNumMissionSuccesses(const GameClientID& playerID, int& outCount)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) { outCount = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    outCount = player->NumMissionSuccesses;
    return 0;
}

// Retail: 0x06d556f0
SERVER_API int __cdecl SetNumMissionSuccesses(const GameClientID& playerID, int count)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->NumMissionSuccesses = count;
    g_ClientInterface->SendServerSetMissionSuccesses(player->ClientID, count);
    return 0;
}

// -1 for an unknown player.
// Retail: 0x06d55760
SERVER_API int __cdecl GetNumMissionFailures(const GameClientID& playerID, int& outCount)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) { outCount = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    outCount = player->NumMissionFailures;
    return 0;
}

// Retail: 0x06d557c0
SERVER_API int __cdecl SetNumMissionFailures(const GameClientID& playerID, int count)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->NumMissionFailures = count;
    g_ClientInterface->SendServerSetMissionFailures(player->ClientID, count);
    return 0;
}

// broadcast sends it to the whole group. A failure message also suppresses the next automatic
// save.
// Retail: 0x06d55830
SERVER_API int __cdecl DisplayMissionMessage(const GameClientID& playerID, const FmtStr& text,
                                               MissionMessageType msgType, bool broadcast)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    SetMissionMessageInfo record;
    record.Text = text;
    record.Type = (unsigned int)msgType;
    if (msgType == MISSION_MSG_FAILURE)
    {
        g_Players[playerID].SkipNextAutosave();
    }
    CPlayerGroup* const group = g_Players[playerID].Group;
    if (broadcast && group != nullptr)
    {
        group->SetMissionMessage(record);
    }
    else
    {
        g_ClientInterface->SendServerSetMissionMessage(playerID, record);
    }
    return 0;
}

// Retail: 0x06d55d90
SERVER_API int __cdecl SetStoryCue(const GameClientID& playerID, unsigned int cueID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    g_ClientInterface->SendServerSetStoryCue(playerID, cueID);
    return 0;
}

// playerID is not tested.
// Retail: 0x06d55df0
SERVER_API int __cdecl PopUpDialog(GameClientID playerID, const FmtStr& title, const FmtStr& text, unsigned int buttons)
{
    g_ClientInterface->SendCommonPopUpDialog(playerID, title, text, buttons);
    return 0;
}

// playerID is not tested.
// Retail: 0x06d55e20
SERVER_API int __cdecl ReturnBestPath(GameClientID playerID, unsigned char const* data, int dataLen)
{
    g_ClientInterface->SendCommonRequestBestPath(playerID, data, (unsigned int)dataLen);
    return 0;
}

// playerID is not tested.
// Retail: 0x06d55e40
SERVER_API int __cdecl ReturnPlayerStats(GameClientID playerID, unsigned char const* data, int dataLen)
{
    g_ClientInterface->SendCommonRequestPlayerStats(playerID, data, (unsigned int)dataLen);
    return 0;
}

// Retail: 0x06d55e60
SERVER_API int __cdecl SetCamera(GameClientID playerID, const Transform& transform, float fov, float aspect)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;

    PayloadServerSetCamera block;
    block.Position = transform.translation;

    block.Orient = MatrixToQuaternion(transform.rotation);

    block.Fov = fov;
    block.Aspect = aspect;

    g_ClientInterface->SendServerSetCamera(playerID, block);
    AntiCheat::OnCameraScene(playerID);
    return 0;
}

// Retail: 0x06d55f30
SERVER_API int __cdecl RevertCamera(GameClientID playerID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    g_ClientInterface->SendServerRevertCamera(playerID);
    return 0;
}

// playerID and hint are not tested.
// Retail: 0x06d55f80
SERVER_API int __cdecl LoadHint(GameClientID playerID, CBaseHint* hint)
{
    g_ClientInterface->SendServerLoadHint(playerID, hint);
    return 0;
}

// 1 without a group. Always returns 0.
// Retail: 0x06d55fa0
SERVER_API int __cdecl GetGroupSize(GameClientID playerID, unsigned int& outSize)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    CPlayerGroup const* group = player ? player->Group : nullptr;
    if (group)
    {
        outSize = group->GetMemberCount();
    }
    else
    {
        outSize = 1;
    }
    return 0;
}

// Always returns 0. An unknown player leaves outName unchanged.
// Retail: 0x06d55fe0
SERVER_API int __cdecl GetName(GameClientID playerID, std::wstring& outName)
{
    if (!g_Players.IsValid(playerID)) return 0;
    const wchar_t* name = g_Players.GetActiveCharacterName(playerID);
    if (name != nullptr)
    {
        outName.assign(name);
    }
    else
    {
        outName.assign(L"<bad name>");
    }
    return 0;
}

// Always returns 0. A player belongs to his own group even when he has none.
// Retail: 0x06d56170
SERVER_API int __cdecl IsGroupMember(GameClientID playerID, GameClientID otherID, bool& outResult)
{
    if (playerID == otherID) { outResult = true; return 0; }
    PlayerSlot const* firstPlayer = PlayerDB_GetPlayer(playerID);
    CPlayerGroup const* group = firstPlayer ? firstPlayer->Group : nullptr;
    outResult = group ? group->IsMember(otherID) : false;
    return 0;
}

// -3 without a group.
// Retail: 0x06d561c0
SERVER_API int __cdecl RemoveFromGroup(GameClientID playerID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* group = player ? player->Group : nullptr;
    if (!group) return -3;
    group->RemoveMember(playerID);
    return 0;
}

// Without a group only the player gets the amount. Always returns 0.
// Retail: 0x06d563a0
SERVER_API int __cdecl RewardGroup(GameClientID playerID, int amount)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(playerID);
    if (player == nullptr)
        return 0;
    if (player->Group != nullptr)
        player->Group->RewardMembers(amount);
    else
        player->AdjustCash(amount, true);
    return 0;
}

// Always returns 0. notify also makes the client save the game for the mission.
// Retail: 0x06d56460
SERVER_API int __cdecl SetMsnID(GameClientID playerID, ContentControllerID missionID, GameClientID subID,
                                  bool notify, unsigned int notifyArg)
{
    if (!g_Players.IsValid(playerID)) return 0;
    PlayerData& slot = g_Players[playerID];
    slot.SetGroupMission(missionID, subID);
    if (notify)
    {
        g_ClientInterface->SendServerMissionSaveA(slot.ClientID, notifyArg);
    }
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, missionID, subID);
    return 0;
}

// Always returns 0. An unknown player leaves outMsnID unchanged.
// Retail: 0x06d56500
SERVER_API int __cdecl GetMsnID(GameClientID playerID, ContentControllerID& outMsnID)
{
    if (g_Players.IsValid(playerID))
    {
        outMsnID = g_Players[playerID].GroupMissionID;
    }
    return 0;
}

// Retail: 0x06d56550
SERVER_API int __cdecl SetRank(GameClientID playerID, int rank)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->RankLevel = (unsigned int)rank;
    g_ClientInterface->SendServerMiscObjUpdateRank(playerID, playerID, rank);
    return 0;
}

SERVER_API int __cdecl SetMoneyNeededToNextRank(GameClientID playerID, int money)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->MoneyNeededToNextRank = money;
    return 0;
}

// These change only the costume on the server, not on the client.
// Retail: 0x06d56600
SERVER_API int __cdecl SetMonkey(GameClientID playerID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->BaseCostume.PartIDs[COSTUME_HEAD] = MONKEY_HEAD_ID;
    return 0;
}

// Retail: 0x06d56650
SERVER_API int __cdecl SetRobot(GameClientID playerID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->BaseCostume.PartIDs[COSTUME_HEAD] = 0;
    player->BaseCostume.PartIDs[COSTUME_BODY] = ROBOT_BODY_ID;
    player->BaseCostume.PartIDs[COSTUME_LEFT_HAND] = ROBOT_LEFT_HAND_ID;
    player->BaseCostume.PartIDs[COSTUME_RIGHT_HAND] = ROBOT_RIGHT_HAND_ID;
    return 0;
}

// Retail: 0x06d566c0
SERVER_API int __cdecl SetTrent(GameClientID playerID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    CostumeDescriptions const* costumes = GetCostumeDescriptions();
    if (costumes != nullptr)
    {
        costumes->GetCostume((int)TRENT_COSTUME_ID, player->BaseCostume);
    }
    return 0;
}

// Retail: 0x06d56720
SERVER_API int __cdecl SendNNMessage(GameClientID playerID, VoiceLineID messageID)
{
    if (messageID == NO_LINE_ID) return PUB_RESULT_INVALID_ARGUMENT;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_INVALID_ARGUMENT;
    g_ClientInterface->SendServerSendNNMessage(playerID, messageID);
    return 0;
}

// Without the test of the dock queue that a landing by a client gets.
// Retail: 0x06d56780
SERVER_API int __cdecl ForceLand(GameClientID playerID, UniverseBaseID baseID)
{
    // Decomp-only.
    if (!g_Players.IsValid(playerID))
        return PUB_RESULT_NOT_FOUND;
    Server_LandPlayer(baseID, playerID);
    return 0;
}

// Only the player himself without a group.
// Retail: 0x06d561f0
SERVER_API int __cdecl GetGroupMembers(GameClientID playerID, std::vector<GameClientID>& outMembers)
{
    outMembers.clear();
    PlayerSlot const* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    if (player->Group)
    {
        player->Group->StoreMemberList(outMembers);
    }
    else
    {
        outMembers.push_back(playerID);
    }
    return 0;
}

// The mission log of the server stays unchanged.
// Retail: 0x06d55960
SERVER_API int __cdecl SetMissionObjectives(const GameClientID& playerID,
                                            const ContentControllerID& missionID,
                                            const MissionObjective* objs, unsigned int count,
                                            const FmtStr& title, RmMissionType type,
                                            const FmtStr& desc)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;

    ServerSetMissionObjectivesInfo payload;
    payload.MissionID = missionID;
    payload.Count = count;
    payload.Title = title;
    payload.MissionType = type;
    payload.Description = desc;

    std::unique_ptr<ServerMissionObjectiveEntry[]> const entries(
        count == 0 ? nullptr : new ServerMissionObjectiveEntry[count]);
    for (unsigned int index = 0; index < count; ++index)
    {
        entries[index].Text = objs[index].Description;
        entries[index].State = objs[index].Type;
    }
    payload.Entries = entries.get();
    g_ClientInterface->SendServerSetMissionObjectives(playerID, payload);
    return 0;
}

// The mission log of the server stays unchanged.
// Retail: 0x06d55c10
SERVER_API int __cdecl ReplaceMissionObjective(const GameClientID& playerID, const ContentControllerID& missionID, unsigned int index, const MissionObjective& obj)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    ServerReplaceMissionObjectiveInfo record;
    record.MissionID = missionID;
    record.ObjectiveIndex = (unsigned char)index;
    record.Text = obj.Description;
    record.ObjectiveType = obj.Type;
    g_ClientInterface->SendServerReplaceMissionObjective(playerID, record);
    return 0;
}

// Retail: 0x06d55d20
SERVER_API int __cdecl SetMissionObjectiveState(const GameClientID& playerID, const ContentControllerID& missionID, int index, unsigned int state)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    ServerMissionObjectiveStateInfo record;
    record.MissionID = missionID;
    record.ObjectiveIndex = (unsigned char)index;
    record.State = state;
    g_ClientInterface->SendServerSetMissionObjectiveState(playerID, record);
    return 0;
}

} // namespace Player

} // namespace pub
