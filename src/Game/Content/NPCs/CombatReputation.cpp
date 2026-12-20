// Implementation of the combat reputation reactions declared in CombatReputation.h.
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
#include "SpaceSupport/SpacePaths.h"           // FastLength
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
    // The hostility a player's hits build up in a victim: at most once per interval (seconds)
    // the step, plus the relative damage times the factor. The victim is warned above the
    // warning level and provoked at the provoking level.
    constexpr double HOSTILITY_INTERVAL_SECONDS = 1.0;
    constexpr float HOSTILITY_STEP = 10.0f;
    constexpr double HOSTILITY_DAMAGE_FACTOR = 50.0;
    constexpr float HOSTILITY_WARN_LEVEL = 25.0f;
    constexpr float HOSTILITY_PROVOKE_LEVEL = 50.0f;

    // Attitudes are directional. Each row describes how this object sees the others.
    struct NpcReputationScanEntry
    {
        unsigned char Valid;
        unsigned int SpaceObjID;
        Vector Position;
        unsigned int Type;
        unsigned int Affiliation;
        int Reputation;
        unsigned char Player;
        float Attitudes[REPUTATION_SCAN_LIMIT];

        bool CanParticipate() const { return Valid != 0 && SpaceObjID != 0; }

        // Retail: 0x06f70530
        NpcReputationScanEntry()
            : Valid(1)
            , SpaceObjID(0)
            , Type(0)
            , Affiliation(NO_AFFILIATION)
            , Reputation(-1)
            , Player(0)
        {
            for (int index = 0; index < REPUTATION_SCAN_LIMIT; ++index)
                Attitudes[index] = 0.0f;
        }
    };

    // 32 entries, filled per player by UpdateNpcReputations.
    NpcReputationScanEntry s_NpcReputationScan[REPUTATION_SCAN_LIMIT];

    // The reach of the ally hostility scan around each player ship and between its objects.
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

    // Causes Gun..Mine only.
    DamageCause const cause = event.Cause;
    bool provokingCause = false;
    if (cause == DamageCause::GUN)
        provokingCause = true;
    if (cause == DamageCause::GUIDED_HIT)
        provokingCause = true;
    if (cause == DamageCause::EXPLOSION)
        provokingCause = true;
    if (cause == DamageCause::MISSILE_TORPEDO)
        provokingCause = true;
    if (cause == DamageCause::CRUISE_DISRUPTER)
        provokingCause = true;
    if (cause != DamageCause::MINE && !provokingCause)
        return;

    // The attacker is a player's ship and not the victim itself.
    if (FindContentPlayerStateByShip(&event.InflictorID) == nullptr)
        return;
    if (event.InflictorID == event.ObjID)
        return;

    // A solar part stands for its parent.
    unsigned int parent = 0;
    if (pub::SpaceObj::GetSolarParent(event.ObjID, parent) == 0)
        event.ObjID = parent;
    unsigned int victimType = 0;
    if (event.ObjID != 0)
    {
        pub::SpaceObj::GetType(event.ObjID, victimType);
        if ((victimType & (OBJ_SHIP_MASK | OBJ_MISSION_SATELLITE | OBJ_DESTROYABLE_DEPOT |
                           OBJ_WEAPONS_PLATFORM | OBJ_STATION | OBJ_SATELLITE)) == 0)
            return;
    }

    int attackerRep = -1;
    pub::SpaceObj::GetRep(event.InflictorID, attackerRep);
    unsigned int attackerAffiliation = NO_AFFILIATION;
    pub::Reputation::GetAffiliation(attackerRep, attackerAffiliation);
    int victimRep = -1;
    pub::SpaceObj::GetRep(event.ObjID, victimRep);
    unsigned int victimAffiliation = NO_AFFILIATION;
    pub::Reputation::GetAffiliation(victimRep, victimAffiliation);

    // Destroying a depot pod also affects the owning faction and its allies.
    if (victimType == OBJ_DESTROYABLE_DEPOT && event.RelativeHealth <= 0.0f && event.DamagedEquipType == EQUIP_TYPE_CARGO_POD)
        ApplyFactionReputationChange(attackerRep, s_DepotDestroyedChange, victimAffiliation, true);

    if (attackerRep == -1)
        return;
    if (victimRep == -1)
        return;
    if (attackerAffiliation == NO_AFFILIATION && victimAffiliation == NO_AFFILIATION)
        return;

    // A hit can provoke the victim only while neither side is already hostile.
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
    CSystemInfo* system = FindSystemInfo(&event.SystemID);
    CContentSpaceObj* attackerShip = system->FindShipOrSolar(event.InflictorID);
    if (attackerShip == nullptr)
        return;

    // The mission handles friendly fire while the player is in combat.
    if (pub::SinglePlayer())
    {
        CContentPlayerState* first = GetFirstContentPlayerState();
        if (first != nullptr && first->GetLiveMission() != 0 && first->GetShipObject() != nullptr
            && first->GetShipObject()->IsInCombat())
        {
            return;
        }
    }

    // The attacker ship's slot for this victim.
    SpaceObjAttacker* slot = nullptr;
    if (!attackerShip->FindOrAllocAttacker(event.ObjID, &slot))
        return;

    // Missiles and cruise disruptors provoke at once.
    if (cause == DamageCause::MISSILE_TORPEDO || cause == DamageCause::CRUISE_DISRUPTER)
    {
        SendDamageReputation(true, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, REP_HOSTILE_MAXIMUM);
        return;
    }

    // A new victim restarts the slot.
    double elapsed = now - slot->LastTime;
    slot->LastTime = (float)now;
    if (slot->VictimID != event.ObjID)
    {
        slot->VictimID = event.ObjID;
        slot->FirstTime = (float)now;
        slot->HostilityTime = (float)now;
        elapsed = 0.0;
    }
    if (elapsed > HOSTILITY_INTERVAL_SECONDS)
        slot->HostilityTime = (float)now;

    // +10 at most once a second, plus 50 times the relative damage.
    if (now - slot->HostilityTime > HOSTILITY_INTERVAL_SECONDS)
    {
        slot->HostilityTime = (float)now;
        slot->Hostility += HOSTILITY_STEP;
    }
    slot->Hostility =
        (float)((double)event.RelativeDamage * HOSTILITY_DAMAGE_FACTOR + slot->Hostility);

    // At 50 the victim and its formation turn hostile together.
    if (slot->Hostility >= HOSTILITY_PROVOKE_LEVEL && slot->Provoked == 0)
    {
        slot->Provoked = 1;
        SendDamageReputation(true, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, REP_HOSTILE_MAXIMUM);
        CContentSpaceObj* victim = system->FindSpaceObj(event.ObjID);
        if (victim == nullptr)
            return;
        unsigned int const group = static_cast<CContentShipBase*>(victim)->GetFormationID();
        if (group == NO_FORMATION_ID)
            return;
        for (std::list<CContentSpaceObj*>::const_iterator it = system->GetSpaceObjs().begin();
             it != system->GetSpaceObjs().end(); ++it)
        {
            if (static_cast<CContentShipBase*>(*it)->GetFormationID() != group)
                continue;
            int memberRep = -1;
            pub::SpaceObj::GetRep((*it)->SpaceObjID, memberRep);
            pub::Reputation::SetAttitude(memberRep, attackerRep, REP_HOSTILE_MAXIMUM);
        }
        return;
    }

    // Above 25 warns once.
    if (!(slot->Hostility > HOSTILITY_WARN_LEVEL))
        return;
    if (slot->Warned != 0)
        return;
    slot->Warned = 1;
    SendDamageReputation(false, event, system);
}

// Retail: 0x06f70490
void __cdecl OnDamageReputation(ObjectDamagedMessage const* event)
{
    HandleDamageReputation(event);
}

// Retail: 0x06f704a0
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, unsigned int const* killerID)
{
    // The random-population attack clamp.
    if (g_SpacePopAttackClamp == 1)
        return;
    CContentPlayerState* killer = FindContentPlayerStateByShip(killerID);
    if (killer == nullptr)
        return;
    int shipRep;
    pub::SpaceObj::GetRep(ship->SpaceObjID, shipRep);
    unsigned int affiliation;
    pub::Reputation::GetAffiliation(shipRep, affiliation);
    // An unordered destruction rate passes the zero test.
    float const rate = GetFactionEventRate(affiliation, FACTION_EVENT_OBJECT_DESTRUCTION);
    if (rate == 0.0f)
        return;
    ApplyFactionReputationChange(killer->GetReputation(), rate, affiliation, true);
}

namespace
{
    // Single-player missions control their own hostilities. Ships in a trade lane
    // are excluded in both modes.
    bool ExcludedFromReputationScan(CSystemInfo& system, unsigned int id, bool multiplayer,
                                    std::vector<unsigned int> const& missionObjects)
    {
        bool excluded = false;
        CContentSpaceObj* object = system.FindSpaceObj(id);
        if (object != nullptr)
        {
            CContentNpcShip* npc = static_cast<CContentNpcShip*>(object);
            if (!multiplayer && (npc->GetCreationKind() == NPC_CREATION_MISSION ||
                                 npc->GetCreationKind() == NPC_CREATION_RANDOM_MISSION))
                excluded = true;
            if (npc->IsInTradeLane())
                excluded = true;
        }
        if (!multiplayer && std::find(missionObjects.begin(), missionObjects.end(), id) != missionObjects.end())
            return true;
        return excluded;
    }

    void CollectReputationEntries(CSystemInfo& system, std::vector<CContentPlayerState*> const& players,
                                  unsigned int const* found, unsigned int count, bool multiplayer)
    {
        std::vector<unsigned int> const& missionObjects = *system.GetMissionObjects();
        for (unsigned int index = 0; index < count; ++index)
        {
            NpcReputationScanEntry& entry = s_NpcReputationScan[index];
            entry.Type = 0;
            entry.Affiliation = NO_AFFILIATION;
            entry.Reputation = -1;
            entry.Valid = 1;
            entry.Player = 0;
            for (float& attitude : entry.Attitudes)
                attitude = 0.0f;
            entry.SpaceObjID = found[index];
            for (CContentPlayerState* player : players)
            {
                CContentPlayerShip* ship = player->GetShipObject();
                if (ship != nullptr && ship->SpaceObjID == entry.SpaceObjID)
                    entry.Player = 1;
            }
            if (entry.SpaceObjID == 0)
                continue;
            if (ExcludedFromReputationScan(system, entry.SpaceObjID, multiplayer, missionObjects))
            {
                entry.Valid = 0;
                continue;
            }

            Matrix orientation;
            int const locationResult =
                pub::SpaceObj::GetLocation(entry.SpaceObjID, entry.Position, orientation);
            entry.Type = 0;
            pub::SpaceObj::GetType(entry.SpaceObjID, entry.Type);

            // Prefer a solar's own reputation and fall back to the ordinary object lookup.
            int repResult = -1;
            if ((entry.Type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
                repResult = pub::SpaceObj::GetSolarRep(entry.SpaceObjID, entry.Reputation);
            if (repResult != 0)
                repResult = pub::SpaceObj::GetRep(entry.SpaceObjID, entry.Reputation);
            int const affiliationResult =
                pub::Reputation::GetAffiliation(entry.Reputation, entry.Affiliation);
            if (locationResult != 0 || repResult != 0 || affiliationResult != 0)
            {
                entry.SpaceObjID = 0;
                entry.Valid = 0;
            }
        }
    }

    // A change during this scan must not influence the next pair in the same scan.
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

    // The second ID in NPC_TURNED_HOSTILE is the contact for the help conversation.
    // It can differ from the target of the observer's hostility.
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
        if (ally.Player != 0 && rival.Player != 0)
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

        // Test the rival's hostility to the ally unless the rival has no faction.
        float const allyToRival = ally.Attitudes[rivalIndex];
        float const rivalToAlly = rival.Attitudes[allyIndex];
        if (rival.Affiliation == NO_AFFILIATION)
        {
            if (!(allyToRival <= REP_HOSTILE_THRESHOLD))
                return;
        }
        else if (!(rivalToAlly <= REP_HOSTILE_THRESHOLD))
            return;

        bool const likesAlly = towardAlly >= s_AllyAttitude;
        bool const likesRival = towardRival >= s_AllyAttitude;
        if (ally.Affiliation == NO_AFFILIATION)
        {
            // When both are friends, compare the ally's faction standing with the
            // rival's personal attitude to decide which friend to support.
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
            // The earlier lower bound and this upper bound admit exactly -0.6.
            if (!(towardRival <= REP_HOSTILE_THRESHOLD))
                return;
            TurnHostile(system, observer, rival, ally);
        }
        else
        {
            // An unordered attitude can pass the outer scan's lower bound but fail >=.
            if (towardAlly >= s_AllyHostilityImmuneAttitude ||
                !(towardAlly <= REP_HOSTILE_THRESHOLD))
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

// Each player ship starts a separate scan, even when two players can see the same objects.
// Retail: 0x06f70580
void __cdecl UpdateNpcReputations(float /*heartbeatPeriod*/)
{
    bool const multiplayer = !pub::SinglePlayer();
    unsigned int found[REPUTATION_SCAN_LIMIT];
    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
         systemIt != systems->end(); ++systemIt)
    {
        CSystemInfo& system = systemIt->second;
        std::vector<CContentPlayerState*> const& players = *system.GetPlayers();
        if (players.empty())
            continue;

        unsigned int count = 0;
        for (std::vector<CContentPlayerState*>::const_iterator it = players.begin(); it != players.end(); ++it)
        {
            CContentPlayerShip* playerShip = (*it)->GetShipObject();
            if (playerShip == nullptr)
                continue;

            Vector position;
            playerShip->GetPosition(&position);
            unsigned int const systemID = system.GetSystemID();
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
