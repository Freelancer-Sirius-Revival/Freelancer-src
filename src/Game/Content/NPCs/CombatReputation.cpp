// How damage, kills and nearby fights change attitudes.
//
// Retail: Content.dll.

#include "CombatReputation.h"
#include "Core/StaticIDs.h"
#include "ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "FactionProps.h"
#include "ContentSpaceObj.h"
#include "ContentNpcShip.h"
#include "SpaceSupport/SpacePop.h"
#include "SpaceSupport/SpacePaths.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <vector>

// Types and helpers local to this file.
namespace
{
    int const REPUTATION_SCAN_LIMIT = 32;

    double const FACTION_ATTITUDE_TOLERANCE = 0.02;
    // Each hit makes the victim more hostile by its damage times HOSTILITY_DAMAGE_FACTOR.
    constexpr double HOSTILITY_INTERVAL_SECONDS = 1.0;
    constexpr float HOSTILITY_STEP = 10.0f;
    constexpr double HOSTILITY_DAMAGE_FACTOR = 50.0;
    constexpr float HOSTILITY_WARN_LEVEL = 25.0f;
    constexpr float HOSTILITY_PROVOKE_LEVEL = 50.0f;

    // Attitudes[i] is how this object sees object i.
    struct NpcReputationScanEntry
    {
        bool Valid;
        WorldObjectID SpaceObjID;
        Vector Position;
        unsigned int Type;
        ReputationGroupID Affiliation;
        int Reputation;
        bool Player;
        float Attitudes[REPUTATION_SCAN_LIMIT];

        bool CanParticipate() const { return Valid && SpaceObjID != NO_OBJECT_ID; }

        // Retail: 0x06f70530
        NpcReputationScanEntry()
            : Valid(true)
            , SpaceObjID(NO_OBJECT_ID)
            , Type(0)
            , Affiliation(NO_AFFILIATION)
            , Reputation(-1)
            , Player(false)
        {
            for (int index = 0; index < REPUTATION_SCAN_LIMIT; ++index)
                Attitudes[index] = 0.0f;
        }
    };

    NpcReputationScanEntry s_NpcReputationScan[REPUTATION_SCAN_LIMIT];

    // Meters: around each player ship, and between two objects.
    float s_AllyHostilityRange = 5000.0f;
    // Minimum attitude for an ally.
    float s_AllyAttitude = 0.6f;
    // Attitudes at or above this value are immune to ally hostility.
    float s_AllyHostilityImmuneAttitude = 1.0f;
    // The victim's attitude at or above which damage does not provoke it.
    float s_FriendlyFireAttitude = 1.0f;
    // The reputation change of destroying a destroyable depot's cargo pod.
    float s_DepotDestroyedChange = -0.1f;

    const DecompExtended::Key COMBAT_REPUTATION_KEYS[] = {
        DecompExtended::Float("NpcReputation", "ally_hostility_range", &s_AllyHostilityRange,
                            5000.0f, DecompExtended::SIDE_SERVER, "m",
                            "Reach of the scan that turns NPCs hostile to whoever is hostile to "
                            "their friends: objects within this of a player ship (at most 32), "
                            "and friends and foes within this of each other.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcReputation", "ally_attitude", &s_AllyAttitude, 0.6f,
                            DecompExtended::SIDE_SERVER, "attitude",
                            "Attitude at or above which that scan counts an NPC as the friend "
                            "of another.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("NpcReputation", "ally_hostility_immune_attitude",
                            &s_AllyHostilityImmuneAttitude, 1.0f, DecompExtended::SIDE_SERVER,
                            "attitude",
                            "Attitude at or above which that scan never turns an NPC hostile "
                            "to a party; above 1 no attitude protects.")
            .Range(-1.0, 2.0),
        DecompExtended::Float("NpcReputation", "friendly_fire_attitude", &s_FriendlyFireAttitude,
                            1.0f, DecompExtended::SIDE_SERVER, "attitude",
                            "Attitude of a damaged ship or base towards the attacker at or above "
                            "which the damage does not provoke it; above 1 every hit provokes.")
            .Range(-1.0, 2.0),
        DecompExtended::Float("Reputation", "depot_destroyed_change", &s_DepotDestroyedChange,
                            -0.1f, DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation change with the owner (and its friends) when a player "
                            "destroys a cargo pod of a destroyable depot.")
            .Range(-2.0, 2.0),
    };

    DecompExtended::Registration s_CombatReputationKeysRegistration(COMBAT_REPUTATION_KEYS);

    void SendDamageReputation(bool provoked, ObjectDamagedMessage const& event,
                              CSystemInfo const* system)
    {
        pub::Controller::DamageReputationMessage msg;
        msg.Provoked = provoked;
        msg.AttackerID = event.InflictorID;
        msg.VictimID = event.ObjID;
        msg.SystemID = system->GetSystemID();
        unsigned int const controller = 0;
        pub::Controller::_SendMessage(controller, pub::Controller::Message::DAMAGE_REPUTATION, &msg);
    }

    // Collisions and other causes do not provoke.
    bool IsProvokingCause(DamageCause cause)
    {
        switch (cause)
        {
        case DamageCause::GUN:
        case DamageCause::GUIDED_HIT:
        case DamageCause::EXPLOSION:
        case DamageCause::MISSILE_TORPEDO:
        case DamageCause::CRUISE_DISRUPTER:
        case DamageCause::MINE:
            return true;
        default:
            return false;
        }
    }

    // During a mission fight in single player, friendly fire has no effect.
    bool IsInMissionFight()
    {
        if (!pub::SinglePlayer())
            return false;
        CContentPlayerState const* player = GetFirstContentPlayerState();
        return player != nullptr && player->GetLiveMission() != 0 &&
               player->GetShipObject() != nullptr && player->GetShipObject()->IsInCombat();
    }

    // Adds a hit. The level also grows by HOSTILITY_STEP, at most once per interval.
    void AddHostility(SpaceObjAttacker* slot, WorldObjectID victimID, float damage, double now)
    {
        double elapsed = now - slot->LastTime;
        slot->LastTime = (float)now;
        if (slot->VictimID != victimID)
        {
            slot->VictimID = victimID;
            slot->HostilityTime = (float)now;
            elapsed = 0.0;
        }
        if (elapsed > HOSTILITY_INTERVAL_SECONDS)
            slot->HostilityTime = (float)now;

        if (now - slot->HostilityTime > HOSTILITY_INTERVAL_SECONDS)
        {
            slot->HostilityTime = (float)now;
            slot->Hostility += HOSTILITY_STEP;
        }
        slot->Hostility = (float)((double)damage * HOSTILITY_DAMAGE_FACTOR + slot->Hostility);
    }

    // The ships in the formation of the victim become hostile to attackerRep.
    void ProvokeFormation(CSystemInfo* system, WorldObjectID victimID, int attackerRep)
    {
        CContentShipBase const* victim = system->FindSpaceObj(victimID);
        if (victim == nullptr || victim->GetFormationID() == NO_FORMATION_ID)
            return;
        for (CContentShipBase const* ship : system->GetSpaceObjs())
        {
            if (ship->GetFormationID() != victim->GetFormationID())
                continue;
            int memberRep = -1;
            pub::SpaceObj::GetRep(ship->SpaceObjID, memberRep);
            pub::Reputation::SetAttitude(memberRep, attackerRep, REP_HOSTILE_MAXIMUM);
        }
    }

    double ScanDistance(Vector const& from, Vector const& to)
    {
        double const dx = (double)from.x - to.x;
        double const dy = (double)from.y - to.y;
        double const dz = (double)from.z - to.z;
        return FastLength((dz * dz + dy * dy) + dx * dx);
    }
} // namespace

// Track hostility per victim on the attacking player's ship. Missiles and cruise
// disruptors bypass the buildup and provoke the victim immediately.
// Retail: 0x06f6ff90
void __cdecl HandleDamageReputation(ObjectDamagedMessage const* damageMessage)
{
    ObjectDamagedMessage event = *damageMessage;

    DamageCause const cause = event.Cause;
    if (!IsProvokingCause(cause))
        return;
    if (FindContentPlayerStateByShip(event.InflictorID) == nullptr)
        return;
    if (event.InflictorID == event.ObjID)
        return;

    // A solar part stands for its parent.
    WorldObjectID parent = NO_OBJECT_ID;
    if (pub::SpaceObj::GetSolarParent(event.ObjID, parent) == 0)
        event.ObjID = parent;
    unsigned int victimType = 0;
    if (event.ObjID != NO_OBJECT_ID)
    {
        pub::SpaceObj::GetType(event.ObjID, victimType);
        if ((victimType & (OBJ_SHIP_MASK | OBJ_MISSION_SATELLITE | OBJ_DESTROYABLE_DEPOT |
                           OBJ_WEAPONS_PLATFORM | OBJ_STATION | OBJ_SATELLITE)) == 0)
            return;
    }

    int attackerRep = -1;
    pub::SpaceObj::GetRep(event.InflictorID, attackerRep);
    ReputationGroupID attackerAffiliation = NO_AFFILIATION;
    pub::Reputation::GetAffiliation(attackerRep, attackerAffiliation);
    int victimRep = -1;
    pub::SpaceObj::GetRep(event.ObjID, victimRep);
    ReputationGroupID victimAffiliation = NO_AFFILIATION;
    pub::Reputation::GetAffiliation(victimRep, victimAffiliation);

    if (victimType == OBJ_DESTROYABLE_DEPOT && event.RelativeHealth <= 0.0f && event.DamagedEquipType == EQUIP_TYPE_CARGO_POD)
        ApplyFactionReputationChange(attackerRep, s_DepotDestroyedChange, victimAffiliation, true);

    if (attackerRep == -1)
        return;
    if (victimRep == -1)
        return;
    if (attackerAffiliation == NO_AFFILIATION && victimAffiliation == NO_AFFILIATION)
        return;

    // Only when neither side is hostile yet.
    float attackerAttitude = 0.0f;
    pub::Reputation::GetAttitude(attackerRep, victimRep, attackerAttitude);
    float victimAttitude = 0.0f;
    pub::Reputation::GetAttitude(victimRep, attackerRep, victimAttitude);
    if (attackerAttitude <= REP_HOSTILE_THRESHOLD)
        return;
    if (victimAttitude <= REP_HOSTILE_THRESHOLD)
        return;
    if (victimAttitude >= s_FriendlyFireAttitude)
        return;

    double now = 0.0;
    pub::GetRwTime(now);
    CSystemInfo* system = FindSystemInfo(event.SystemID);
    CContentSpaceObj* attackerShip = system->FindShipOrSolar(event.InflictorID);
    if (attackerShip == nullptr)
        return;

    if (IsInMissionFight())
        return;

    SpaceObjAttacker* slot = nullptr;
    if (!attackerShip->FindOrAllocAttacker(event.ObjID, &slot))
        return;

    if (cause == DamageCause::MISSILE_TORPEDO || cause == DamageCause::CRUISE_DISRUPTER)
    {
        SendDamageReputation(true, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, REP_HOSTILE_MAXIMUM);
        return;
    }

    AddHostility(slot, event.ObjID, event.RelativeDamage, now);
    if (slot->Hostility >= HOSTILITY_PROVOKE_LEVEL && !slot->Provoked)
    {
        slot->Provoked = true;
        SendDamageReputation(true, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, REP_HOSTILE_MAXIMUM);
        ProvokeFormation(system, event.ObjID, attackerRep);
        return;
    }

    if (slot->Hostility <= HOSTILITY_WARN_LEVEL)
        return;
    if (slot->Warned)
        return;
    slot->Warned = true;
    SendDamageReputation(false, event, system);
}

// Retail: 0x06f70490
void __cdecl OnDamageReputation(ObjectDamagedMessage const* event)
{
    HandleDamageReputation(event);
}

// Retail: 0x06f704a0
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, WorldObjectID killerID)
{
    if (g_SpacePopAttackClamp == 1)
        return;
    CContentPlayerState const* killer = FindContentPlayerStateByShip(killerID);
    if (killer == nullptr)
        return;
    int shipRep;
    pub::SpaceObj::GetRep(ship->SpaceObjID, shipRep);
    ReputationGroupID affiliation;
    pub::Reputation::GetAffiliation(shipRep, affiliation);
    float const rate = GetFactionEventRate(affiliation, FACTION_EVENT_OBJECT_DESTRUCTION);
    if (rate == 0.0f)
        return;
    ApplyFactionReputationChange(killer->GetReputation(), rate, affiliation, true);
}

namespace
{
    // In single player, missions control the attitude of their ships.
    bool ExcludedFromReputationScan(CSystemInfo& system, WorldObjectID id, bool multiplayer,
                                    std::vector<WorldObjectID> const& missionObjects)
    {
        CContentNpcShip const* npc = system.FindSpaceObj(id);
        if (npc != nullptr && npc->IsInTradeLane())
            return true;
        if (multiplayer)
            return false;
        if (npc != nullptr && (npc->GetCreationKind() == NPC_CREATION_MISSION ||
                               npc->GetCreationKind() == NPC_CREATION_RANDOM_MISSION))
            return true;
        return std::find(missionObjects.begin(), missionObjects.end(), id) != missionObjects.end();
    }

    void CollectReputationEntries(CSystemInfo& system, std::vector<CContentPlayerState*> const& players,
                                  WorldObjectID const* found, unsigned int count, bool multiplayer)
    {
        std::vector<WorldObjectID> const& missionObjects = *system.GetMissionObjects();
        for (unsigned int index = 0; index < count; ++index)
        {
            NpcReputationScanEntry& entry = s_NpcReputationScan[index];
            entry.Type = 0;
            entry.Affiliation = NO_AFFILIATION;
            entry.Reputation = -1;
            entry.Valid = true;
            entry.Player = false;
            for (float& attitude : entry.Attitudes)
                attitude = 0.0f;
            entry.SpaceObjID = found[index];
            for (CContentPlayerState const* player : players)
            {
                CContentPlayerShip const* ship = player->GetShipObject();
                if (ship != nullptr && ship->SpaceObjID == entry.SpaceObjID)
                    entry.Player = true;
            }
            if (entry.SpaceObjID == NO_OBJECT_ID)
                continue;
            if (ExcludedFromReputationScan(system, entry.SpaceObjID, multiplayer, missionObjects))
            {
                entry.Valid = false;
                continue;
            }

            Matrix orientation;
            int const locationResult =
                pub::SpaceObj::GetLocation(entry.SpaceObjID, entry.Position, orientation);
            entry.Type = 0;
            pub::SpaceObj::GetType(entry.SpaceObjID, entry.Type);

            // A solar has its own reputation.
            int repResult = -1;
            if ((entry.Type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
                repResult = pub::SpaceObj::GetSolarRep(entry.SpaceObjID, entry.Reputation);
            if (repResult != 0)
                repResult = pub::SpaceObj::GetRep(entry.SpaceObjID, entry.Reputation);
            int const affiliationResult =
                pub::Reputation::GetAffiliation(entry.Reputation, entry.Affiliation);
            if (locationResult != 0 || repResult != 0 || affiliationResult != 0)
            {
                entry.SpaceObjID = NO_OBJECT_ID;
                entry.Valid = false;
            }
        }
    }

    // A copy, so that a change does not influence the next pair of the same scan.
    void SnapshotAttitudes(unsigned int count)
    {
        for (unsigned int from = 0; from < count; ++from)
        {
            NpcReputationScanEntry& source = s_NpcReputationScan[from];
            if (!source.CanParticipate())
                continue;
            for (unsigned int to = 0; to < count; ++to)
            {
                NpcReputationScanEntry const& target = s_NpcReputationScan[to];
                if (!target.CanParticipate())
                    continue;
                if (from == to)
                    source.Attitudes[to] = 0.0f;
                else
                    pub::Reputation::GetAttitude(source.Reputation, target.Reputation, source.Attitudes[to]);
            }
        }
    }

    // The other NPCs talk about contact, who needs help. This is not always the target.
    void TurnHostile(CSystemInfo const& system, NpcReputationScanEntry const& observer,
                     NpcReputationScanEntry const& target, NpcReputationScanEntry const& contact)
    {
        pub::Reputation::SetAttitude(observer.Reputation, target.Reputation, REP_HOSTILE_THRESHOLD);
        pub::Controller::ObjectPairMessage msg;
        msg.ObjectID = observer.SpaceObjID;
        msg.OtherID = contact.SpaceObjID;
        msg.SystemID = system.GetSystemID();
        pub::Controller::_SendMessage(g_SpaceSupportControllerID,
                                      pub::Controller::Message::NPC_TURNED_HOSTILE, &msg);
    }

    void CheckAllyConflict(CSystemInfo const& system, NpcReputationScanEntry const& observer,
                           unsigned int allyIndex, unsigned int rivalIndex, float towardAlly)
    {
        NpcReputationScanEntry const& ally = s_NpcReputationScan[allyIndex];
        NpcReputationScanEntry const& rival = s_NpcReputationScan[rivalIndex];
        if (!rival.CanParticipate())
            return;
        if (ally.Player && rival.Player)
            return;
        if (ally.Affiliation == NO_AFFILIATION && rival.Affiliation == NO_AFFILIATION)
            return;
        if ((observer.Type & OBJ_TRADELANE_RING) != 0 && ((ally.Type | rival.Type) & OBJ_TRADELANE_RING) != 0)
            return;
        if (ScanDistance(ally.Position, rival.Position) > (double)s_AllyHostilityRange)
            return;

        float const towardRival = observer.Attitudes[rivalIndex];
        if (towardRival < REP_HOSTILE_THRESHOLD)
            return;

        float const allyToRival = ally.Attitudes[rivalIndex];
        float const rivalToAlly = rival.Attitudes[allyIndex];
        if (rival.Affiliation == NO_AFFILIATION)
        {
            if (allyToRival > REP_HOSTILE_THRESHOLD)
                return;
        }
        else if (rivalToAlly > REP_HOSTILE_THRESHOLD)
            return;

        bool const likesAlly = towardAlly >= s_AllyAttitude;
        bool const likesRival = towardRival >= s_AllyAttitude;
        if (ally.Affiliation == NO_AFFILIATION)
        {
            // When both are friends, the faction standing of the ally decides whom to support.
            if (!likesRival)
                return;
            float standing = 0.0f;
            pub::Reputation::GetReputation(ally.Reputation, rival.Affiliation, standing);
            double const gap = std::fabs((double)standing - rivalToAlly);
            if (gap < FACTION_ATTITUDE_TOLERANCE)
            {
                if (towardRival >= s_AllyHostilityImmuneAttitude)
                    return;
                TurnHostile(system, observer, rival, ally);
            }
            else
            {
                if (towardAlly >= s_AllyHostilityImmuneAttitude)
                    return;
                TurnHostile(system, observer, ally, rival);
            }
            return;
        }

        if (likesAlly)
        {
            if (likesRival || towardRival >= s_AllyHostilityImmuneAttitude)
                return;
            // Together with the test above, only an attitude of exactly -0.6 passes.
            if (towardRival > REP_HOSTILE_THRESHOLD)
                return;
            TurnHostile(system, observer, rival, ally);
        }
        else
        {
            if (towardAlly >= s_AllyHostilityImmuneAttitude ||
                towardAlly > REP_HOSTILE_THRESHOLD)
                return;
            TurnHostile(system, observer, ally, ally);
        }
    }

    void CheckNearbyAllies(CSystemInfo const& system, unsigned int count)
    {
        for (unsigned int index = 0; index < count; ++index)
        {
            NpcReputationScanEntry const& observer = s_NpcReputationScan[index];
            if (!observer.CanParticipate() || observer.Affiliation == NO_AFFILIATION)
                continue;

            for (unsigned int allyIndex = 0; allyIndex < count; ++allyIndex)
            {
                if (index == allyIndex)
                    continue;
                NpcReputationScanEntry const& ally = s_NpcReputationScan[allyIndex];
                if (!ally.CanParticipate())
                    continue;
                if (ScanDistance(observer.Position, ally.Position) > (double)s_AllyHostilityRange)
                    continue;
                float const towardAlly = observer.Attitudes[allyIndex];
                if (towardAlly < s_AllyAttitude)
                    continue;
                for (unsigned int rivalIndex = 0; rivalIndex < count; ++rivalIndex)
                {
                    if (allyIndex != rivalIndex)
                        CheckAllyConflict(system, observer, allyIndex, rivalIndex, towardAlly);
                }
            }
        }
    }
} // namespace

// Each player ship has its own scan, also when two players see the same objects.
// Retail: 0x06f70580
void __cdecl UpdateNpcReputations(float /*heartbeatPeriod*/)
{
    bool const multiplayer = !pub::SinglePlayer();
    WorldObjectID found[REPUTATION_SCAN_LIMIT];
    std::map<StarSystemID, CSystemInfo>* systems = GetSystemInfos();
    for (auto& [id, system] : *systems)
    {
        std::vector<CContentPlayerState*> const& players = *system.GetPlayers();
        if (players.empty())
            continue;

        unsigned int count = 0;
        for (CContentPlayerState const* player : players)
        {
            CContentPlayerShip const* playerShip = player->GetShipObject();
            if (playerShip == nullptr)
                continue;

            Vector position;
            playerShip->GetPosition(&position);
            StarSystemID const systemID = system.GetSystemID();
            pub::System::ScanObjects(systemID, found, REPUTATION_SCAN_LIMIT, position,
                                     s_AllyHostilityRange,
                                     OBJ_SHIP_MASK | OBJ_DESTROYABLE_DEPOT | OBJ_WEAPONS_PLATFORM | OBJ_STATION |
                                     OBJ_TRADELANE_RING | OBJ_JUMP_GATE | OBJ_DOCKING_RING, count);
            CollectReputationEntries(system, players, found, count, multiplayer);
            SnapshotAttitudes(count);
            CheckNearbyAllies(system, count);
        }
    }
}

// Retail: 0x06f70480
void __cdecl OnHeartbeatReputation(float heartbeatPeriod)
{
    UpdateNpcReputations(heartbeatPeriod);
}
