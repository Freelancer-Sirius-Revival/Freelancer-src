// The pub::Player exports: the per-player calls that scripts and controller DLLs make by
// session id. Where the player is, cargo and cash, rank and kill counts, mission messages and
// objectives, camera, group, costume and the interface notifications.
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
#include <windows.h>
#include <cstdint>
#include <new>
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

// The usual pub::Player guard: id != 0, id-1 < the player capacity, and a
// non-zero client id. There is no "active" flag; occupancy is the client id.
namespace pub
{

// ===========================================================================
// pub::Player exports: the PlayerDB::IsValid guard, then field access on the PlayerData
// slot.
// ===========================================================================
namespace Player
{

// CSrvGameObject::MarkForPlayer records the mark, then IClient::SendServerMarkObj
// (FLPACKET_SERVER_MARKOBJ). The plain lookup: an object destroyed earlier in the same update
// is still found, so its unmark still reaches the client.
// Retail: 0x06d54970
SERVER_API int __cdecl MarkObj(unsigned int playerID, unsigned int objID, int markType)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* obj = Server_LookupGameObject(objID);
    if (!obj) return -3;
    obj->MarkForPlayer(playerID, markType);
    g_ClientInterface->SendServerMarkObj(playerID, objID, markType);
    return 0;
}

// IClient::SendServerCfgInterfaceNotification with a
// PayloadServerCfgInterfaceNotification; the three pad bytes stay unwritten.
// Retail: 0x06d54a10
SERVER_API int __cdecl CfgInterfaceNotification(unsigned int playerID, unsigned int notifType,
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
SERVER_API int __cdecl GetSystem(const unsigned int& playerID, unsigned int& outSystemID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outSystemID = player->SystemID;
    return 0;
}

// Returns the live object ID, which can be zero while docked.
// Retail: 0x06d54ad0
SERVER_API int __cdecl GetShip(const unsigned int& playerID, unsigned int& outShipID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outShipID = player->ShipObjectID;
    return 0;
}

// Returns the ship archetype ID, including while docked.
// Retail: 0x06d54b20
SERVER_API int __cdecl GetShipID(const unsigned int& playerID, unsigned int& outShipArch)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outShipArch = player->GetShipArchetype();
    return 0;
}

// -1 on failure.
// Retail: 0x06d54b70
SERVER_API int __cdecl GetRep(const unsigned int& playerID, int& outRep)
{
    outRep = NO_VIBE_ID;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outRep = player->RepVibe;
    return 0;
}

// Retail: 0x06d54bd0
SERVER_API int __cdecl GetBase(const unsigned int& playerID, unsigned int& outBaseID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outBaseID = player->CurrentBase;
    return 0;
}

// Retail: 0x06d54c20
SERVER_API int __cdecl GetLocation(const unsigned int& playerID, unsigned int& outLocationID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outLocationID = player->CurrentLocation;
    return 0;
}

// Retail: 0x06d54c70
SERVER_API int __cdecl GetCharacter(const unsigned int& playerID, unsigned int& outCharID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    outCharID = g_Players[playerID].CharID;
    return 0;
}

// -1.0 on failure.
// Retail: 0x06d54cc0
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& playerID, float& outHealth)
{
    outHealth = HEALTH_UNAVAILABLE;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outHealth = player->GetRelativeHealth();
    return 0;
}

// Over the slot's equipment. Mounted items are skipped. Unlike SpaceObj::EnumerateCargo,
// Arch2Good's answer is not tested.
// Retail: 0x06d54d20
SERVER_API int __cdecl EnumerateCargo(const unsigned int& playerID, CCargoEnumerator& enumerator)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    for (std::list<EquipDesc>::const_iterator it = player->GetEquipment().begin();
         it != player->GetEquipment().end(); ++it)
    {
        EquipDesc const& item = *it;
        if (item.Equipped)
            continue;
        unsigned int const goodID = Arch2Good(item.ArchID);
        enumerator.NotifyCargo(goodID, item.Count, item.ID);
    }
    return 0;
}

// Goes through pub::GetCargoHoldSize (an unsigned value, converted to float) rather than
// HoldSize directly, minus EquipDescList::GetCargoSpaceOccupied of the slot's equipment.
// Retail: 0x06d54db0
SERVER_API int __cdecl GetRemainingHoldSize(const unsigned int& playerID, float& outRemaining)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(player->GetShipArchetype(), holdSize);
    outRemaining = (float)holdSize - player->GetEquipment().GetCargoSpaceOccupied();
    return 0;
}

// In space: CStarSystem::AddCargo on the ship's system. Docked (no ship object):
// PlayerData::AddEquipment into the cargo bay.
// Both paths store missionFlag on the item. Mission cargo stays separate from existing
// cargo stacks.
// Retail: 0x06d54e90
SERVER_API int __cdecl AddCargo(const unsigned int& playerID, const unsigned int& goodID,
                     unsigned int quantity, float health, bool missionFlag)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    // The compares reject NaN as well, hence the negated tests.
    if (!(health >= 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if (!(health <= 1.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    PlayerSlot* player = &g_Players[playerID];

    if (player->ShipObjectID != 0)
    {
        // A failed lookup, or a ship in transit between systems (no system), is
        // PUB_RESULT_NOT_FOUND.
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!Server_FindObject(player->ShipObjectID, shipObj, shipSys))
            return PUB_RESULT_NOT_FOUND;
        if (shipSys == nullptr)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: AddCargo for player %u during a jump; the cargo is "
                  "not added\n",
                  __FILE__, __LINE__, playerID);
            return PUB_RESULT_NOT_FOUND;
        }
        // Good2Arch only after the lookup succeeded.
        shipSys->AddCargo(shipObj, Good2Arch(goodID), quantity, health,
                           missionFlag);
        return 0;
    }

    unsigned int const archID = Good2Arch(goodID);
    player->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                     (int)quantity, health, /*equipped*/false,
                     missionFlag, /*notify*/true);
    return 0;
}

// In space: CStarSystem::RemoveCargo on the ship's system; a failed lookup or a ship in transit
// is PUB_RESULT_NOT_FOUND. Docked: PlayerData::RemoveEquipment.
// Retail: 0x06d54fb0
SERVER_API int __cdecl RemoveCargo(const unsigned int& playerID, unsigned short cargoSlot, unsigned int quantity)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = &g_Players[playerID];

    if (player->ShipObjectID != 0)
    {
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!Server_FindObject(player->ShipObjectID, shipObj, shipSys))
            return PUB_RESULT_NOT_FOUND;
        if (shipSys == nullptr)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: RemoveCargo for player %u during a jump; the cargo is "
                  "not removed\n",
                  __FILE__, __LINE__, playerID);
            return PUB_RESULT_NOT_FOUND;
        }
        shipSys->RemoveCargo(shipObj, cargoSlot, (int)quantity);
        return 0;
    }

    player->RemoveEquipment(cargoSlot, (int)quantity, /*notify*/true);
    return 0;
}

// SetShipArch, then a local list copy of the vector with every id reset to SUBOBJ_ID_NONE,
// so LoadEquipment mints a fresh equip id for each item.
// Retail: 0x06d550a0
SERVER_API int __cdecl SetShipAndLoadout(const unsigned int& playerID, unsigned int shipArch,
                                          const EquipDescVector& equipDescVector)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    player->SetShipArch(shipArch);

    EquipDescList fresh;
    for (EquipDesc const* it = equipDescVector.begin(); it != equipDescVector.End; ++it)
    {
        EquipDesc copy(*it);
        copy.SetID(SUBOBJ_ID_NONE);
        fresh.AddEquipmentItem(copy, false);
    }
    player->LoadEquipment(fresh);
    return 0;
}

// Retail: 0x06d55220
SERVER_API int __cdecl GetRank(const unsigned int& playerID, int& outRank)
{
    outRank = 0;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outRank = (int)player->GetRankLevel();
    return 0;
}

// Retail: 0x06d55280
SERVER_API int __cdecl GetMoneyNeededToNextRank(const unsigned int& playerID, int& outMoney)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    outMoney = player->MoneyNeededToNextRank;
    return 0;
}

// Ship value is FindByShipArch (not FindByArchetype) price * the ship resale fraction. Each item
// of the slot's equipment: combinable -> Count * price; otherwise
// (int)(Health * price) * Count * the used-equipment resale fraction.
// Retail: 0x06d552d0
SERVER_API int __cdecl GetAssetValue(const unsigned int& playerID, float& outValue)
{
    outValue = 0.0f;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;

    unsigned int const shipArch = player->GetShipArchetype();
    if ((shipArch & FLIDMaker::ID_VALUE_MASK) == 0) return PUB_RESULT_NOT_FOUND;

    GoodInfoList* goodList = GoodListGet();
    if (!goodList) return PUB_RESULT_NOT_FOUND;

    const CGoodInfo* shipGood = goodList->FindByShipArch(shipArch);
    if (!shipGood) return PUB_RESULT_NOT_FOUND;

    outValue = Resale::g_ShipFraction * shipGood->Price;

    for (std::list<EquipDesc>::const_iterator it = player->GetEquipment().begin();
         it != player->GetEquipment().end(); ++it)
    {
        EquipDesc const& item = *it;
        if ((item.ArchID & FLIDMaker::ID_VALUE_MASK) == 0) continue;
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

// PlayerData::AdjustCash with its bool true, so the running earned total always
// accumulates (even when the member's MP gate skips the rest).
// Retail: 0x06d553c0
SERVER_API int __cdecl AdjustCash(const unsigned int& playerID, int amount)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    // The client id doubles as the "slot occupied" flag.
    if (player->ClientID == 0) return PUB_RESULT_NOT_FOUND;

    // An MP server only adjusts the cash of a session that has picked a character; the
    // member skips the clamp, the store and both notifications then, and this still returns 0.
    player->AdjustCash(amount, true);
    return 0;
}

// Reads the cash and clamps it on the way out without writing it back. Same slot-occupied
// gate as AdjustCash; outCash is zeroed first.
// Retail: 0x06d55480
SERVER_API int __cdecl InspectCash(const unsigned int& playerID, int& outCash)
{
    outCash = 0;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    if (player->ClientID == 0) return PUB_RESULT_NOT_FOUND;
    outCash = player->GetCash();
    return 0;
}

// Retail: 0x06d55500
SERVER_API int __cdecl SetInitialPos(const unsigned int& playerID, const Vector& pos)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->InitialPos = pos;
    return 0;
}

// Retail: 0x06d55560
SERVER_API int __cdecl SetInitialOrnt(const unsigned int& playerID, const Matrix& orient)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->InitialOrnt = orient;
    return 0;
}

// -1 on failure.
// Retail: 0x06d555c0
SERVER_API int __cdecl GetNumKills(const unsigned int& playerID, int& outKills)
{
    if (!g_Players.IsValid(playerID)) { outKills = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) { outKills = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    outKills = player->NumKills;
    return 0;
}

// Stores NumKills, then FLPACKET_SERVER_SETNUMKILLS to the client id.
// Retail: 0x06d55620
SERVER_API int __cdecl SetNumKills(const unsigned int& playerID, int kills)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->NumKills = kills;
    g_ClientInterface->SendServerSetNumKills(player->ClientID, kills);
    return 0;
}

// -1 on failure.
// Retail: 0x06d55690
SERVER_API int __cdecl GetNumMissionSuccesses(const unsigned int& playerID, int& outCount)
{
    if (!g_Players.IsValid(playerID)) { outCount = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) { outCount = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    outCount = player->NumMissionSuccesses;
    return 0;
}

// As SetNumKills: NumMissionSuccesses, then FLPACKET_SERVER_SETMISSIONSUCCESSES.
// Retail: 0x06d556f0
SERVER_API int __cdecl SetNumMissionSuccesses(const unsigned int& playerID, int count)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->NumMissionSuccesses = count;
    g_ClientInterface->SendServerSetMissionSuccesses(player->ClientID, count);
    return 0;
}

// -1 on failure.
// Retail: 0x06d55760
SERVER_API int __cdecl GetNumMissionFailures(const unsigned int& playerID, int& outCount)
{
    if (!g_Players.IsValid(playerID)) { outCount = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) { outCount = STAT_UNAVAILABLE; return PUB_RESULT_NOT_FOUND; }
    outCount = player->NumMissionFailures;
    return 0;
}

// As SetNumKills: NumMissionFailures, then FLPACKET_SERVER_SETMISSIONFAILURES.
// Retail: 0x06d557c0
SERVER_API int __cdecl SetNumMissionFailures(const unsigned int& playerID, int count)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->NumMissionFailures = count;
    g_ClientInterface->SendServerSetMissionFailures(player->ClientID, count);
    return 0;
}

// MISSION_MSG_FAILURE sets the skip-next-autosave flag. Broadcast goes to the player's
// group when there is one; otherwise SendServerSetMissionMessage.
// Retail: 0x06d55830
SERVER_API int __cdecl DisplayMissionMessage(const unsigned int& playerID, const FmtStr& fmtStr,
                                               MissionMessageType msgType, bool broadcast)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    SetMissionMessageInfo record;
    record.Text = fmtStr;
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

// FLPACKET_SERVER_SET_STORY_CUE. Nothing is stored on the player slot.
// Retail: 0x06d55d90
SERVER_API int __cdecl SetStoryCue(const unsigned int& playerID, unsigned int cueID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    g_ClientInterface->SendServerSetStoryCue(playerID, cueID);
    return 0;
}

// No player validation; FLPACKET_COMMON_POP_UP_DIALOG; always 0.
// Retail: 0x06d55df0
SERVER_API int __cdecl PopUpDialog(unsigned int playerID, const FmtStr& title, const FmtStr& text, unsigned int param)
{
    g_ClientInterface->SendCommonPopUpDialog(playerID, title, text, param);
    return 0;
}

// FLPACKET_COMMON_REQUEST_BEST_PATH. No validation, always 0.
// Retail: 0x06d55e20
SERVER_API int __cdecl ReturnBestPath(unsigned int playerID, unsigned char* data, int dataLen)
{
    g_ClientInterface->SendCommonRequestBestPath(playerID, data, (unsigned int)dataLen);
    return 0;
}

// FLPACKET_COMMON_REQUEST_PLAYER_STATS. No validation, always 0.
// Retail: 0x06d55e40
SERVER_API int __cdecl ReturnPlayerStats(unsigned int playerID, unsigned char* data, int dataLen)
{
    g_ClientInterface->SendCommonRequestPlayerStats(playerID, data, (unsigned int)dataLen);
    return 0;
}

// Converts the camera orientation to a quaternion for the client packet.
// Retail: 0x06d55e60
SERVER_API int __cdecl SetCamera(unsigned int playerID, const Transform& transform, float fov, float aspect)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;

    PayloadServerSetCamera block;
    block.Position = transform.translation;

    // No seed for the quaternion (the call writes all four components).
    Server_MathEngine()->MatrixToQuaternion(block.Orient, transform.rotation);

    block.Fov = fov;
    block.Aspect = aspect;

    // The client interface is not null-tested.
    g_ClientInterface->SendServerSetCamera(playerID, block);
    return 0;
}

// FLPACKET_SERVER_REVERT_CAMERA.
// Retail: 0x06d55f30
SERVER_API int __cdecl RevertCamera(unsigned int playerID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    g_ClientInterface->SendServerRevertCamera(playerID);
    return 0;
}

// FLPACKET_SERVER_LOADHINT. No validation: neither the client interface nor the hint is
// tested; always 0.
// Retail: 0x06d55f80
SERVER_API int __cdecl LoadHint(unsigned int playerID, CBaseHint* hint)
{
    g_ClientInterface->SendServerLoadHint(playerID, hint);
    return 0;
}

// No player validation; no group means a party of one. Always 0.
// Retail: 0x06d55fa0
SERVER_API int __cdecl GetGroupSize(unsigned int playerID, unsigned int& outSize)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* group = player ? player->Group : nullptr;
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

// std::wstring stands in for the original's 16-bit string. Every path returns 0; an
// invalid id leaves the string untouched.
// Retail: 0x06d55fe0
SERVER_API int __cdecl GetName(unsigned int playerID, std::wstring& outName)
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

// No validation. Equal ids answer true; otherwise player1ID's group is asked, and no group
// answers false.
// Retail: 0x06d56170
SERVER_API int __cdecl IsGroupMember(unsigned int player1ID, unsigned int player2ID, bool& outResult)
{
    if (player1ID == player2ID) { outResult = true; return 0; }
    PlayerSlot* firstPlayer = PlayerDB_GetPlayer(player1ID);
    CPlayerGroup* group = firstPlayer ? firstPlayer->Group : nullptr;
    outResult = group ? group->IsMember(player2ID) : false;
    return 0;
}

// No group returns -3. CPlayerGroup::DelMember clears Group, unregisters the player and
// notifies the rest.
// Retail: 0x06d561c0
SERVER_API int __cdecl RemoveFromGroup(unsigned int playerID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* group = player ? player->Group : nullptr;
    if (!group) return -3;
    group->DelMember(playerID);
    return 0;
}

// The slot's group is read raw, before any bounds or occupancy test. With a group:
// RewardMembers. Solo: the usual guard, then PlayerData::AdjustCash(amount, true). Always 0.
// Retail: 0x06d563a0
SERVER_API int __cdecl RewardGroup(unsigned int playerID, int amount)
{
    CPlayerGroup* const group = g_Players[playerID].Group;
    if (group != nullptr)
    {
        group->RewardMembers(amount);
        return 0;
    }
    if (g_Players.IsValid(playerID))
    {
        g_Players[playerID].AdjustCash(amount, true);
    }
    return 0;
}

// Every path returns 0. Stores GroupMissionID / GroupMissionSetBy; flag ->
// SendServerMissionSaveA with the client id; then SendServerMiscObjUpdateMission
// unconditionally. The client interface is not null-tested.
// Retail: 0x06d56460
SERVER_API int __cdecl SetMsnID(unsigned int playerID, unsigned int msnID, unsigned int subID,
                                  bool flag, unsigned int param)
{
    if (!g_Players.IsValid(playerID)) return 0;
    PlayerData& slot = g_Players[playerID];
    slot.SetGroupMission(msnID, subID);
    if (flag)
    {
        g_ClientInterface->SendServerMissionSaveA(slot.ClientID, param);
    }
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, msnID, subID);
    return 0;
}

// outMsnID is untouched for an invalid id; always 0.
// Retail: 0x06d56500
SERVER_API int __cdecl GetMsnID(unsigned int playerID, unsigned int& outMsnID)
{
    if (g_Players.IsValid(playerID))
    {
        outMsnID = g_Players[playerID].GroupMissionID;
    }
    return 0;
}

// Stores RankLevel, then SendServerMiscObjUpdateRank with (id, id, rank): the same id
// twice.
// Retail: 0x06d56550
SERVER_API int __cdecl SetRank(unsigned int playerID, int rank)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->RankLevel = (unsigned int)rank;
    g_ClientInterface->SendServerMiscObjUpdateRank(playerID, playerID, rank);
    return 0;
}

SERVER_API int __cdecl SetMoneyNeededToNextRank(unsigned int playerID, int money)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->MoneyNeededToNextRank = money;
    return 0;
}

// SetMonkey / SetRobot / SetTrent write the session costume (BaseCostume) and send
// nothing. The literals are nickname ids (CreateID hashes). SetMonkey touches only
// PartIDs[COSTUME_HEAD].
// Retail: 0x06d56600
SERVER_API int __cdecl SetMonkey(unsigned int playerID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->BaseCostume.PartIDs[COSTUME_HEAD] = MONKEY_HEAD_ID;
    return 0;
}

// Retail: 0x06d56650
SERVER_API int __cdecl SetRobot(unsigned int playerID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    player->BaseCostume.PartIDs[COSTUME_HEAD] = 0;
    player->BaseCostume.PartIDs[COSTUME_BODY] = ROBOT_BODY_ID;
    player->BaseCostume.PartIDs[COSTUME_LEFT_HAND] = ROBOT_LEFT_HAND_ID;
    player->BaseCostume.PartIDs[COSTUME_RIGHT_HAND] = ROBOT_RIGHT_HAND_ID;
    return 0;
}

// Retail: 0x06d566c0
SERVER_API int __cdecl SetTrent(unsigned int playerID)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (!player) return PUB_RESULT_NOT_FOUND;
    CostumeDescriptions const* costumes = GetCostumeDescriptions();
    if (costumes != nullptr)
    {
        costumes->GetCostume((int)TRENT_COSTUME_ID, player->BaseCostume);
    }
    return 0;
}

// Every failure, an invalid player included, returns PUB_RESULT_INVALID_ARGUMENT.
// Retail: 0x06d56720
SERVER_API int __cdecl SendNNMessage(unsigned int playerID, unsigned int msgID)
{
    if (msgID == 0) return PUB_RESULT_INVALID_ARGUMENT;
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_INVALID_ARGUMENT;
    g_ClientInterface->SendServerSendNNMessage(playerID, msgID);
    return 0;
}

// Lands the player at baseID as IServerImpl::Dock does in single player; the network slot's
// multiplayer test of the dock queue does not apply to the server's own landings.
// Retail: 0x06d56780
SERVER_API int __cdecl ForceLand(unsigned int playerID, unsigned int baseID)
{
    // Decomp-only: an unknown player id is refused.
    if (!g_Players.IsValid(playerID))
        return PUB_RESULT_NOT_FOUND;
    Server_LandPlayer(baseID, playerID);
    return 0;
}

// A no-op on purpose, not unfinished code. Do not "finish" it.
// Retail: 0x06d567c0
SERVER_API int __cdecl SetCostume(const unsigned int& playerID, int costumeID)
{
    (void)playerID; (void)costumeID;
    return 0;
}

// Always GENDER_MALE, no validation.
// Retail: 0x06d567a0
SERVER_API int __cdecl GetGender(const unsigned int& playerID, CostumeGender& outGender)
{
    outGender = GENDER_MALE;
    return 0;
}

// Always 0, no validation.
// Retail: 0x06d567b0
SERVER_API int __cdecl GetBody(const unsigned int& playerID, unsigned int& outBody)
{
    outBody = 0;
    return 0;
}

// Replaces the list with the group members or just the player when flying solo.
// Retail: 0x06d561f0
SERVER_API int __cdecl GetGroupMembers(unsigned int playerID, std::vector<unsigned int>& outMembers)
{
    outMembers.clear();
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;
    PlayerSlot* player = PlayerDB_GetPlayer(playerID);
    if (player && player->Group)
    {
        CPlayerGroup* group = player->Group;
        group->StoreMemberList(outMembers);
    }
    else
    {
        outMembers.push_back(playerID);
    }
    return 0;
}

// Touches no server-side mission log: one ServerSetMissionObjectivesInfo to the client.
// The entry array is an array-new block (count cookie + entries).
// Retail: 0x06d55960
SERVER_API int __cdecl SetMissionObjectives(const unsigned int& playerID, const unsigned int& missionID, const MissionObjective* objs, unsigned int count, const FmtStr& title, unsigned char type, const FmtStr& desc)
{
    if (!g_Players.IsValid(playerID)) return PUB_RESULT_NOT_FOUND;

    ServerSetMissionObjectivesInfo payload;
    payload.MissionID = missionID;
    payload.Count = count;
    payload.Title = title;
    payload.MissionType = type;
    payload.Description = desc;

    ServerMissionObjectiveEntry* entries = nullptr;
    if (count != 0)
    {
        unsigned char* const block = static_cast<unsigned char*>(
            operator new(count * sizeof(ServerMissionObjectiveEntry) + sizeof(count)));
        if (block != nullptr)
        {
            *reinterpret_cast<unsigned int*>(block) = count;
            entries = reinterpret_cast<ServerMissionObjectiveEntry*>(block + sizeof(count));
            for (unsigned int i = 0; i < count; ++i)
                new (&entries[i]) ServerMissionObjectiveEntry;
        }
        for (unsigned int i = 0; i < count; ++i)
        {
            entries[i].Text = objs[i].Description;
            entries[i].State = objs[i].Type;
        }
    }
    payload.Entries = entries;

    g_ClientInterface->SendServerSetMissionObjectives(playerID, payload);

    if (entries == nullptr)
        return 0;
    unsigned char* const block = reinterpret_cast<unsigned char*>(entries) - sizeof(count);
    unsigned int const cookie = *reinterpret_cast<unsigned int*>(block);
    for (unsigned int i = cookie; i != 0; --i)
        entries[i - 1].~ServerMissionObjectiveEntry();
    operator delete(block);
    return 0;
}

// One record to the client. Nothing is written to the player slot (the mission log is not
// touched).
// Retail: 0x06d55c10
SERVER_API int __cdecl ReplaceMissionObjective(const unsigned int& playerID, const unsigned int& missionID, unsigned int index, const MissionObjective& obj)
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

// One record to the client.
// Retail: 0x06d55d20
SERVER_API int __cdecl SetMissionObjectiveState(const unsigned int& playerID, const unsigned int& missionID, int index, unsigned int state)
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
