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

    // One entry of the heartbeat's scan table: one object found around a player. The
    // original entry has more bytes after Reputation that nothing references; they are not
    // kept.
    struct NpcReputationScanEntry
    {
        unsigned char Valid;
        unsigned int SpaceObjID;
        Vector Position;               // pub::SpaceObj::GetLocation (not initialised)
        unsigned int Type;             // pub::SpaceObj::GetType
        unsigned int Affiliation;
        int Reputation;
        unsigned char Player;         // the ship of a player of the system
        float Attitudes[REPUTATION_SCAN_LIMIT];           // towards the entry of the same index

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

    // The attitude UpdateNpcReputations sets.
    float s_NpcAllyHostileAttitude = -0.6f;

    // The reach of the ally hostility scan around each player ship and between its objects.
    float s_AllyHostilityRange = 5000.0f;
    // The scan's attitude at or above which A likes B (and C).
    float s_AllyAttitude = 0.6f;
    // The scan's attitude at or above which A does not turn hostile.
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

    void SendDamageReputation(unsigned int provoked, ObjectDamagedMessage const& event,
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

    // Used twice by UpdateNpcReputations; x87 sum order (dz*dz + dy*dy) + dx*dx.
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
void __cdecl HandleDamageReputation(ObjectDamagedMessage const* inEvent)
{
    ObjectDamagedMessage event = *inEvent;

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

    // A destroyable depot's cargo pod at no health: s_DepotDestroyedChange with empathy (x87:
    // unordered skips).
    if (victimType == OBJ_DESTROYABLE_DEPOT && event.RelativeHealth <= 0.0f && event.DamagedEquipType == EQUIP_TYPE_CARGO_POD)
        ApplyFactionReputationChange(attackerRep, s_DepotDestroyedChange, victimAffiliation, true);

    if (attackerRep == -1)
        return;
    if (victimRep == -1)
        return;
    if (attackerAffiliation == NO_AFFILIATION && victimAffiliation == NO_AFFILIATION)
        return;

    // Both attitudes above -0.6, the victim's below s_FriendlyFireAttitude (x87: unordered goes
    // on at that test).
    float attackerAttitude = 0.0f;
    pub::Reputation::GetAttitude(attackerRep, victimRep, attackerAttitude);
    float victimAttitude = 0.0f;
    pub::Reputation::GetAttitude(victimRep, attackerRep, victimAttitude);
    if (attackerAttitude <= -0.6f)
        return;
    if (victimAttitude <= -0.6f)
        return;
    if (victimAttitude >= s_FriendlyFireAttitude)
        return;

    // The system is not null-tested (as retail).
    double now = 0.0;
    pub::GetRwTime(now);
    CSystemInfo* system = FindSystemInfo(&event.SystemID);
    CContentSpaceObj* attackerShip = system->FindShipOrSolar(event.InflictorID);
    if (attackerShip == nullptr)
        return;

    // In single player nothing while the player runs a mission and its ship is in combat.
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
        SendDamageReputation(1, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, -1.0f);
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
    if (elapsed > 1.0)
        slot->HostilityTime = (float)now;

    // +10 at most once a second, plus 50 times the relative damage.
    if (now - slot->HostilityTime > 1.0)
    {
        slot->HostilityTime = (float)now;
        slot->Hostility += 10.0f;
    }
    slot->Hostility =
        (float)((double)event.RelativeDamage * 50.0 + slot->Hostility);

    // 50 provokes the victim and its formation (x87: unordered goes to the 25 test).
    if (slot->Hostility >= 50.0f && slot->Provoked == 0)
    {
        slot->Provoked = 1;
        SendDamageReputation(1, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, -1.0f);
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
            pub::Reputation::SetAttitude(memberRep, attackerRep, -1.0f);
        }
        return;
    }

    // Above 25 warns once.
    if (!(slot->Hostility > 25.0f))
        return;
    if (slot->Warned != 0)
        return;
    slot->Warned = 1;
    SendDamageReputation(0, event, system);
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
    // Retail passes uninitialised slots; both calls always write them.
    int shipRep;
    pub::SpaceObj::GetRep(ship->SpaceObjID, shipRep);
    unsigned int affiliation;
    pub::Reputation::GetAffiliation(shipRep, affiliation);
    // An unordered destruction rate passes the zero test.
    float const rate = GetFactionEventRate(affiliation, FACTION_EVENT_OBJECT_DESTRUCTION);
    if (rate == 0.0f)
        return;
    // With empathy.
    ApplyFactionReputationChange(killer->GetReputation(), rate, affiliation, true);
}

// Each player scan takes a snapshot of pairwise attitudes. Changes made while helping an ally
// leave the remaining comparisons in that scan unchanged.
// Retail: 0x06f70580
void __cdecl UpdateNpcReputations(float /*Unused*/)
{
    bool const multiplayer = !pub::SinglePlayer();
    unsigned int found[REPUTATION_SCAN_LIMIT];
    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
         systemIt != systems->end(); ++systemIt)
    {
        CSystemInfo* system = &systemIt->second;
        std::vector<CContentPlayerState*>* players = system->GetPlayers();
        if (players->empty())
            continue;
        // Once per system.
        unsigned int count = 0;
        for (std::vector<CContentPlayerState*>::iterator playerIt = players->begin();
             playerIt != players->end(); ++playerIt)
        {
            CContentPlayerShip* playerShip = (*playerIt)->GetShipObject();
            if (playerShip == nullptr)
                continue;

            // Up to 32 objects within s_AllyHostilityRange.
            Vector position;
            playerShip->GetPosition(&position);
            unsigned int const systemID = system->GetSystemID();
            pub::System::ScanObjects(systemID, found, REPUTATION_SCAN_LIMIT, position,
                                     s_AllyHostilityRange,
                                     OBJ_SHIP_MASK | OBJ_DESTROYABLE_DEPOT | OBJ_WEAPONS_PLATFORM | OBJ_STATION |
                                     OBJ_TRADELANE_RING | OBJ_JUMP_GATE | OBJ_DOCKING_RING, count);
            std::vector<unsigned int>* missionObjects = system->GetMissionObjects();

            // Fill the table.
            for (unsigned int index = 0; index < count; ++index)
            {
                NpcReputationScanEntry& entry = s_NpcReputationScan[index];
                entry.Type = 0;
                entry.Affiliation = NO_AFFILIATION;
                entry.Reputation = -1;
                entry.Valid = 1;
                entry.Player = 0;
                for (int slot = 0; slot < REPUTATION_SCAN_LIMIT; ++slot)
                    entry.Attitudes[slot] = 0.0f;
                entry.SpaceObjID = found[index];
                for (std::vector<CContentPlayerState*>::iterator it = players->begin();
                     it != players->end(); ++it)
                {
                    CContentPlayerShip* ship = (*it)->GetShipObject();
                    if (ship != nullptr && ship->SpaceObjID == entry.SpaceObjID)
                        entry.Player = 1;
                }
                if (entry.SpaceObjID == 0)
                    continue;

                // Mission ships in single player and ships in a trade lane in either mode are left
                // out.
                bool excluded = false;
                CContentSpaceObj* object = system->FindSpaceObj(entry.SpaceObjID);
                if (object != nullptr)
                {
                    CContentNpcShip* npc = static_cast<CContentNpcShip*>(object);
                    if (!multiplayer && (npc->GetCreationKind() == NPC_CREATION_MISSION ||
                                         npc->GetCreationKind() == NPC_CREATION_RANDOM_MISSION))
                        excluded = true;
                    if (npc->IsInTradeLane())
                        excluded = true;
                }
                // In single player the mission objects too.
                if (!multiplayer
                    && std::find(missionObjects->begin(), missionObjects->end(), found[index])
                           != missionObjects->end())
                {
                    entry.Valid = 0;
                    continue;
                }
                if (excluded)
                {
                    entry.Valid = 0;
                    continue;
                }

                // Place, type, reputation (a solar's first), affiliation.
                Matrix orientation;
                int const locationResult =
                    pub::SpaceObj::GetLocation(entry.SpaceObjID, entry.Position, orientation);
                entry.Type = 0;
                pub::SpaceObj::GetType(entry.SpaceObjID, entry.Type);
                int repResult = 0;
                if ((entry.Type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
                {
                    repResult = pub::SpaceObj::GetSolarRep(entry.SpaceObjID, entry.Reputation);
                    if (repResult != 0)
                        repResult = pub::SpaceObj::GetRep(entry.SpaceObjID, entry.Reputation);
                }
                else
                {
                    repResult = pub::SpaceObj::GetRep(entry.SpaceObjID, entry.Reputation);
                }
                int const affiliationResult =
                    pub::Reputation::GetAffiliation(entry.Reputation, entry.Affiliation);
                if (locationResult != 0 || repResult != 0 || affiliationResult != 0)
                {
                    entry.SpaceObjID = 0;
                    entry.Valid = 0;
                }
            }

            // Every valid entry's attitude towards every other one.
            for (unsigned int a = 0; a < count; ++a)
            {
                NpcReputationScanEntry& entryA = s_NpcReputationScan[a];
                if (entryA.Valid == 0 || entryA.SpaceObjID == 0)
                    continue;
                for (unsigned int b = 0; b < count; ++b)
                {
                    NpcReputationScanEntry& entryB = s_NpcReputationScan[b];
                    if (entryB.Valid == 0 || entryB.SpaceObjID == 0)
                        continue;
                    if (a == b)
                        entryA.Attitudes[b] = 0.0f;
                    else
                        pub::Reputation::GetAttitude(entryA.Reputation, entryB.Reputation,
                                                     entryA.Attitudes[b]);
                }
            }

            // A, liking B within s_AllyHostilityRange, turns hostile when B (or C) is hostile to C
            // (or B) within s_AllyHostilityRange of B. The attitude tests below keep x87 unordered behaviour.
            for (unsigned int a = 0; a < count; ++a)
            {
                NpcReputationScanEntry& entryA = s_NpcReputationScan[a];
                if (entryA.Valid == 0 || entryA.SpaceObjID == 0
                    || entryA.Affiliation == NO_AFFILIATION)
                {
                    continue;
                }
                for (unsigned int b = 0; b < count; ++b)
                {
                    if (a == b)
                        continue;
                    NpcReputationScanEntry& entryB = s_NpcReputationScan[b];
                    if (entryB.Valid == 0 || entryB.SpaceObjID == 0)
                        continue;
                    if (ScanDistance(entryA.Position, entryB.Position) > (double)s_AllyHostilityRange)
                        continue;
                    float const attitudeAB = entryA.Attitudes[b];
                    if (attitudeAB < s_AllyAttitude)
                        continue;
                    for (unsigned int c = 0; c < count; ++c)
                    {
                        if (b == c)
                            continue;
                        NpcReputationScanEntry& entryC = s_NpcReputationScan[c];
                        if (entryC.Valid == 0 || entryC.SpaceObjID == 0)
                            continue;
                        if (entryB.Player != 0 && entryC.Player != 0)
                            continue;
                        if (entryB.Affiliation == NO_AFFILIATION && entryC.Affiliation == NO_AFFILIATION)
                            continue;
                        if ((entryA.Type & OBJ_TRADELANE_RING) != 0)
                        {
                            if ((entryB.Type & OBJ_TRADELANE_RING) != 0)
                                continue;
                            if ((entryC.Type & OBJ_TRADELANE_RING) != 0)
                                continue;
                        }
                        if (ScanDistance(entryB.Position, entryC.Position) >
                            (double)s_AllyHostilityRange)
                            continue;
                        float const attitudeAC = entryA.Attitudes[c];
                        if (attitudeAC < -0.6f)
                            continue;
                        // C hostile to B (B to C when C has no affiliation).
                        float const attitudeBC = entryB.Attitudes[c];
                        float const attitudeCB = entryC.Attitudes[b];
                        bool const hostileCB = attitudeCB <= -0.6f;
                        if (entryC.Affiliation == NO_AFFILIATION)
                        {
                            if (!(attitudeBC <= -0.6f))
                                continue;
                        }
                        else if (!hostileCB)
                        {
                            continue;
                        }
                        bool const likesB = attitudeAB >= s_AllyAttitude;
                        bool const likesC = attitudeAC >= s_AllyAttitude;

                        pub::Controller::ObjectPairMessage msg;
                        if (entryB.Affiliation == NO_AFFILIATION)
                        {
                            if (!likesC)
                                continue;
                            float bReputation = 0.0f;
                            pub::Reputation::GetReputation(entryB.Reputation, entryC.Affiliation,
                                                           bReputation);
                            // Retail compares against 0.01 doubled (x87).
                            double const gap =
                                std::fabs((double)bReputation - attitudeCB);
                            bool const matches = 0.01 + 0.01 > gap;
                            if (matches)
                            {
                                if (attitudeAC >= s_AllyHostilityImmuneAttitude)
                                    continue;
                                pub::Reputation::SetAttitude(entryA.Reputation, entryC.Reputation,
                                                             s_NpcAllyHostileAttitude);
                                msg.ObjectID = entryA.SpaceObjID;
                                msg.OtherID = entryB.SpaceObjID;
                            }
                            else
                            {
                                if (attitudeAB >= s_AllyHostilityImmuneAttitude)
                                    continue;
                                pub::Reputation::SetAttitude(entryA.Reputation, entryB.Reputation,
                                                             s_NpcAllyHostileAttitude);
                                msg.ObjectID = entryA.SpaceObjID;
                                msg.OtherID = entryC.SpaceObjID;
                            }
                        }
                        else if (likesB)
                        {
                            if (likesC)
                                continue;
                            if (attitudeAC >= s_AllyHostilityImmuneAttitude)
                                continue;
                            if (!(attitudeAC <= -0.6f))
                                continue;
                            pub::Reputation::SetAttitude(entryA.Reputation, entryC.Reputation,
                                                         s_NpcAllyHostileAttitude);
                            msg.ObjectID = entryA.SpaceObjID;
                            msg.OtherID = entryB.SpaceObjID;
                        }
                        else
                        {
                            if (attitudeAB >= s_AllyHostilityImmuneAttitude)
                                continue;
                            if (!(attitudeAB <= -0.6f))
                                continue;
                            pub::Reputation::SetAttitude(entryA.Reputation, entryB.Reputation,
                                                         s_NpcAllyHostileAttitude);
                            msg.ObjectID = entryA.SpaceObjID;
                            msg.OtherID = entryB.SpaceObjID;
                        }
                        msg.SystemID = system->GetSystemID();
                        pub::Controller::_SendMessage(g_SpaceSupportControllerID,
                                                      pub::Controller::Message::NPC_TURNED_HOSTILE, &msg);
                    }
                }
            }
        }
    }
}

// Retail: 0x06f70480
void __cdecl OnHeartbeatReputation(float heartbeatPeriod)
{
    UpdateNpcReputations(heartbeatPeriod);
}
