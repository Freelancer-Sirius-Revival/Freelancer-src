// The functions of DecompServerApi for the ships and equipment of players.
//
// Decomp-only.

#include "ServerPluginApi.h"

#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/EquipDesc.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Server/PlayerDB.h"

// Helpers local to this file.
namespace
{
    // The player if on a base with a character, else null.
    PlayerData* DockedPlayer(GameClientID clientID)
    {
        if (!g_Players.IsValid(clientID))
            return nullptr;
        PlayerData& player = g_Players[clientID];
        return player.HasSelectedCharacter() && IsSetID(player.CurrentBase) ? &player : nullptr;
    }
} // namespace

// The item goes into the snapshot of the landing with no id, so that only its count is taken as
// owned and not the rest of a stack that it joins.
unsigned int __cdecl ServerPluginAddEquipment(unsigned int clientID, unsigned int archID, int count,
                                              float health, char const* hardpoint, int mission)
{
    PlayerData* const player = DockedPlayer((GameClientID)clientID);
    // The test of health also refuses NaN.
    if (player == nullptr || count <= 0 || !(health >= 0.0f && health <= 1.0f) ||
        Archetype::GetEquipment((GameArchetypeID)archID) == nullptr)
    {
        return 0;
    }

    CacheString mountedAt = EquipDesc::CARGO_BAY_HP_NAME;
    if (hardpoint != nullptr)
        mountedAt.Value = StringAlloc(hardpoint, false);

    long long const oldValue = player->TotalEquipmentValue();
    unsigned short const equipID = player->AddEquipment((GameArchetypeID)archID, mountedAt, count, health,
                                                        hardpoint != nullptr, mission != 0,
                                                        /*notify*/true);
    if (equipID == SUBOBJ_ID_NONE)
        return 0;
    player->TotalEarned += player->TotalEquipmentValue() - oldValue;

    EquipDesc owned;
    owned.SetID(SUBOBJ_ID_NONE);
    owned.SetArchID((GameArchetypeID)archID);
    owned.SetHardpoint(mountedAt);
    owned.SetCount(count);
    owned.SetStatus(health);
    owned.SetEquipped(hardpoint != nullptr);
    owned.Mission = mission != 0;
    player->EquipSnapshot.Add(owned);
    return equipID;
}

// The ship of the snapshot stays, so that a ship changed during this visit is still tested.
int __cdecl ServerPluginSetEquipment(unsigned int clientID, void const* equipment)
{
    PlayerData* const player = DockedPlayer((GameClientID)clientID);
    if (player == nullptr || equipment == nullptr)
        return 0;
    long long const oldValue = player->TotalEquipmentValue();
    player->LoadEquipment(*static_cast<EquipDescList const*>(equipment));
    player->TotalEarned += player->TotalEquipmentValue() - oldValue;
    player->EquipSnapshot = player->Equipment;
    return 1;
}
