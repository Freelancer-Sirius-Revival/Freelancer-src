// The SpaceSupport controller (the space-side message handler: NPC ship events, GCS, loot,
// docking and gate access).
//
// CreateInstance("SpaceSupport") builds a CSpaceSupport. The shared declarations are in
// SpaceSupport.h.
//
// Retail: Content.dll.

#include "SpaceSupport.h"

#include "NPCs/CombatReputation.h"
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "GateLocks.h"
#include "Decomp/Vc6Sort.h"
#include "DockQueues.h"
#include "NPCs/FactionProps.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "Bases/LootProps.h"
#include "Missions/MissionObject.h"
#include "NPCs/ContentNpcShip.h"
#include "NpcShipEventList.h"
#include "SpacePaths.h"
#include "SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "TradelaneRequests.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"  // the records of controller messages 0x0d, 0x13, 0x39
#include "Decomp/BitCast.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <vector>

// The SpaceSupport controller id. Declared in ContentInternal.h; the message router sets its
// timers on it.
unsigned int g_SpaceSupportControllerID = 0;

// See SpaceSupport.h.
std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

// Types and helpers local to this file.
namespace
{
    // The heartbeat period; nothing changes it.
    float s_SpaceSupportHeartbeat = 1.0f;

    // The reputation group of the Nomads, MakeID("fc_n_grp").
    unsigned int const NOMAD_GROUP_ID = 0x62e8;
    // PrepareLoot gives no phantom loot to the ships of NOMAD_GROUP_ID.
    bool s_PhantomLootExcludesNomads = true;
    // TestExclusionSpheres counts a point within a sphere as inside it (else every point is
    // outside every sphere).
    bool s_ExclusionSpheresActive = true;

    const DecompExtended::Key SPACE_SUPPORT_KEYS[] = {
        DecompExtended::Bool("Loot", "phantom_loot_excludes_nomads", &s_PhantomLootExcludesNomads,
                           true, DecompExtended::SIDE_SERVER,
                           "NPC ships of the Nomads (fc_n_grp) drop no phantom loot; false gives "
                           "them phantom loot like every other NPC ship."),
        DecompExtended::Bool("NpcSpawn", "exclusion_spheres", &s_ExclusionSpheresActive, true,
                           DecompExtended::SIDE_SERVER,
                           "NPC spawns keep out of the exclusion spheres around players, "
                           "spawn points, missions and random-mission vignettes; false lets "
                           "them appear inside every such sphere."),
    };

    DecompExtended::Registration s_SpaceSupportKeysRegistration(SPACE_SUPPORT_KEYS);

    // A module-wide unique id taken at static initialisation. Only read by the timer case:
    // that timer cancels the player's music. g_ContentNextUniqueID is constant-initialised, so
    // it is ready before this dynamic initialiser runs.
    unsigned int s_SpaceSupportMusicTimerID = g_ContentNextUniqueID++;

    // Whether PrepareLoot has reported the missing default loot record of commodities
    // ([0]) and of equipment ([1]).
    bool s_ReportedMissingDefaultLoot[2] = {false, false};

    struct CSpaceSupport : IDLL
    {
        explicit CSpaceSupport(unsigned int controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        void InitGcs();
        // The long cases of HandleMessage.
        void OnFormationRequest(pub::Controller::ShipRequestMessage const* request);
        void OnHeartbeat(float const* elapsed);
        void OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter);
        void OnObjectDestroyed(ObjectDestroyedMessage* event);
        void OnSystemExit(pub::Controller::SystemExitMessage const* systemExit);
        void OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter);
        void OnTimerExpired(pub::Controller::TimerExpired const* timer);
        // The loot of shipID in items -- duplicates merged, counts scaled by the worth of the
        // players near the ship, a random health, and with addPhantomLoot the [PhantomLoot]
        // of its rank.
        void PrepareLoot(CSystemInfo* system, unsigned int shipID, std::vector<EquipDesc>* items,
                         bool addPhantomLoot);
        // Called for SPACE_ENTER in multiplayer: every solar of the system takes the
        // launching player's feeling towards its affiliation as its attitude towards him
        // when the two differ by more than 0.01.
        void SyncSolarAttitudes(pub::Controller::SpaceEnterMessage const* spaceEnter);
        // Called by OnObjectDestroyed for a destroyed NPC ship; system is not read: a
        // destroyed formation leader hands its formation, directives and guide to a new
        // leader (true), or with no NPC wingman left frees the player wingmen (false). False
        // for a wingman or no ship.
        bool PromoteFormationLeader(CSystemInfo* system, CContentNpcShip* ship);
        // The new leader among ships -- NPC ships only, a LARGE_SHIPS member over any other,
        // then the higher reputation rank (the first wins a tie); it is moved to the front of
        // ships.
        CContentShipBase* PickFormationLeader(std::list<CContentShipBase*>* ships);
    };

    // On entry, match each solar's attitude towards the player to the player's standing with its faction.
    // Retail: 0x06f68960
    void CSpaceSupport::SyncSolarAttitudes(pub::Controller::SpaceEnterMessage const* spaceEnter)
    {
        // The largest difference of attitude and feeling that is left as it is.
        constexpr double ATTITUDE_TOLERANCE = 0.01;

        unsigned int shipID = 0;
        pub::Player::GetShip(spaceEnter->PlayerID, shipID);
        if (shipID == 0)
            return;

        // Scan the whole system for solar objects, excluding waypoints.
        unsigned int const MAX_SOLAR_OBJECTS = 1000;
        unsigned int objects[MAX_SOLAR_OBJECTS];
        unsigned int count = 0;
        Vector origin = {0.0f, 0.0f, 0.0f};
        pub::System::ScanObjects(spaceEnter->SystemID, objects, MAX_SOLAR_OBJECTS, origin, FLT_MAX,
                                 OBJ_SOLAR_NO_WAYPOINT_MASK, count);

        int playerRep = -1;
        if (pub::SpaceObj::GetRep(shipID, playerRep) != 0)
            return;
        if (playerRep == -1 || count == 0)
            return;

        for (unsigned int index = 0; index < count; ++index)
        {
            int solarRep = -1;
            unsigned int affiliation = NO_AFFILIATION;
            if (pub::SpaceObj::GetSolarRep(objects[index], solarRep) != 0)
                continue;
            if (pub::Reputation::GetAffiliation(solarRep, affiliation) != 0)
                continue;

            // Both results ignored.
            float attitude = 0.0f;
            float feeling = 0.0f;
            pub::Reputation::GetAttitude(solarRep, playerRep, attitude);
            pub::Reputation::GetReputation(playerRep, affiliation, feeling);

            // Ignore differences of ATTITUDE_TOLERANCE or less and unordered comparisons.
            if (std::fabs((double)attitude - (double)feeling) > ATTITUDE_TOLERANCE)
                pub::Reputation::SetAttitude(solarRep, playerRep, feeling);
        }
    }

    // The radius of the players whose worth scales a loot drop (PrepareLoot).
    float s_SpaceSupportLootRadius = 5000.0f;

    // Move the highest-ranked NPC to the front, preferring large ships. The first ship wins a tie.
    // Retail: 0x06f5e550
    CContentShipBase* CSpaceSupport::PickFormationLeader(std::list<CContentShipBase*>* ships)
    {
        unsigned int const largeShips = CreateID("LARGE_SHIPS");
        CContentShipBase* best = nullptr;
        std::list<CContentShipBase*>::iterator bestIt = ships->end();
        for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end();
             ++it)
        {
            CContentShipBase* candidate = (*it)->IsNpcShip() ? *it : nullptr;
            if (best == nullptr)
            {
                if (candidate != nullptr)
                {
                    best = candidate;
                    bestIt = it;
                }
                continue;
            }
            if (candidate == nullptr)
                continue;

            bool compareRanks = false;
            if (candidate->IsInShipClass(&largeShips))
            {
                if (!best->IsInShipClass(&largeShips))
                {
                    best = candidate;
                    bestIt = it;
                    continue;
                }
                compareRanks = true;
            }
            else if (!best->IsInShipClass(&largeShips))
            {
                compareRanks = true;
            }
            if (!compareRanks)
                continue;

            int const candidateRank = candidate->GetReputationRank();
            if (best->GetReputationRank() < candidateRank)
            {
                best = candidate;
                bestIt = it;
            }
        }

        // The leader moves to the front. ships must hold an NPC ship.
        ships->erase(bestIt);
        ships->push_front(best);
        return best;
    }

    // Transfer the old leader's orders and guide to an NPC wingman. If only players remain,
    // release them from the formation and cancel docking behind the old leader.
    // Retail: 0x06f5e680
    bool CSpaceSupport::PromoteFormationLeader(CSystemInfo* /*System*/, CContentNpcShip* ship)
    {
        if (ship == nullptr)
            return false;
        if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
            return false;

        std::vector<CContentShipBase*> members;
        std::list<CContentShipBase*> npcWingmen;
        std::list<CContentShipBase*> playerWingmen;
        CollectFormationMembers(&members, ship->GetFormationID());

        // The wingmen, split by whether a player flies them.
        for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end();
             ++it)
        {
            CContentShipBase* member = *it;
            if (member->GetFormationSlot() == 0 || member->GetFormationID() == NO_FORMATION_ID)
                continue;
            unsigned int memberID = member->SpaceObjID;
            if (FindContentPlayerStateByShip(&memberID) == nullptr)
                npcWingmen.push_back(member);
            else
                playerWingmen.push_back(member);
        }

        if (npcWingmen.empty())
        {
            // No NPC wingman: every player wingman (looked up again in its system) still in
            // a formation stops docking behind the leader and leaves the formation.
            for (std::list<CContentShipBase*>::iterator it = playerWingmen.begin();
                 it != playerWingmen.end(); ++it)
            {
                CContentShipBase* wingman =
                    static_cast<CContentShipBase*>((*it)->GetSystem()->FindShip((*it)->SpaceObjID));
                if (wingman == nullptr || wingman->GetFormationID() == NO_FORMATION_ID)
                    continue;
                CancelDockingBehindLeader(wingman, wingman->GetFormationID());
                wingman->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            return false;
        }

        // The player wingmen go after the NPC ones.
        for (std::list<CContentShipBase*>::iterator it = playerWingmen.begin();
             it != playerWingmen.end(); ++it)
            npcWingmen.push_back(*it);

        CContentShipBase* newLeader = PickFormationLeader(&npcWingmen);
        FormFormation(&npcWingmen, ship->GetFormation(), false);
        newLeader->FollowDirectivesOf(ship);
        static_cast<CContentNpcShip*>(newLeader)->SetGuide(ship->GetGuide(), true, false);

        // To controller 0.
        pub::Controller::FormationLeaderChangedMessage msg;
        msg.NewLeader = newLeader;
        msg.OldLeader = ship;
        unsigned int const controllerID = 0;
        pub::Controller::_SendMessage(controllerID, pub::Controller::Message::FORMATION_LEADER_CHANGED,
                                      &msg);
        return true;
    }

    // Retail: 0x06f5cd10
    CSpaceSupport::CSpaceSupport(unsigned int controllerID)
    {
        g_SpaceSupportControllerID = controllerID;
        pub::Controller::SetHeartbeatInterval(g_SpaceSupportControllerID, s_SpaceSupportHeartbeat);
        InitGcs();
    }

    // The GCS handlers, category intervals (6.0 computed as 3.0 + 3.0), the default interval
    // (15.0f widened to double), the chances and the speaker / listener categories.
    // Retail: 0x06f5cda0
    void CSpaceSupport::InitGcs()
    {
        int type = GCS_HANDLER_DOCK_HAIL;
        g_GcsHandlers.AddHandler(&type);
        type = GCS_HANDLER_COMBAT;
        g_GcsHandlers.AddHandler(&type);
        type = GCS_HANDLER_FIDGET;
        g_GcsHandlers.AddHandler(&type);

        SetGcsCategoryInterval(GCS_EVENT_DOCK_GRANTED, 12.0f);
        SetGcsCategoryInterval(GCS_EVENT_FIDGET, 30.0f);
        SetGcsDefaultInterval((double)15.0f);
        SetGcsCategoryChance(GCS_EVENT_KILLED, 0.4f);
        SetGcsCategoryChance(GCS_EVENT_DAMAGED, 0.05f);
        SetGcsCategoryInterval(GCS_EVENT_DAMAGED, 3.0f + 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_KILLED, 0.0f);
        SetGcsCategoryInterval(GCS_EVENT_IN_SIGHTS, 3.0f + 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_ENGAGE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_COMBAT_OVER, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_NO_ENGAGE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_DRIFT, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_FLEE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_FRIENDLY_FIRE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_LEADER_CHANGED, 3.0f);

        int const categories[] = {
            GCS_EVENT_DAMAGED, GCS_EVENT_KILLED, GCS_EVENT_IN_SIGHTS, GCS_EVENT_COMBAT_OVER,
            GCS_EVENT_NO_ENGAGE, GCS_EVENT_DRIFT, GCS_EVENT_FLEE, GCS_EVENT_FRIENDLY_FIRE,
            GCS_EVENT_LEADER_CHANGED};
        for (int index = 0; index < (int)(sizeof(categories) / sizeof(categories[0]));
             ++index)
        {
            EnableGcsSpeakerCategory(categories[index]);
            EnableGcsListenerCategory(categories[index]);
        }
    }

    // Retail: 0x06f5cfa0
    void CSpaceSupport::PrepareLoot(CSystemInfo* system, unsigned int shipID,
                                    std::vector<EquipDesc>* items, bool addPhantomLoot)
    {
        // The health of a dropped item: at least LOOT_HEALTH_MIN, plus a random part of
        // LOOT_HEALTH_RANGE.
        constexpr double LOOT_HEALTH_MIN = 0.5;
        constexpr float LOOT_HEALTH_RANGE = 0.3f;

        // VC6's std::sort (Vc6Sort) with an unsigned ArchID compare.
        Vc6Sort::Sort(items->data(), items->data() + items->size(),
                      [](EquipDesc const& a, EquipDesc const& b) { return a.ArchID < b.ArchID; });

        // Runs of one arch id fold into their first item.
        std::vector<EquipDesc>::iterator current = items->begin();
        while (current != items->end())
        {
            std::vector<EquipDesc>::iterator next = current + 1;
            while (next != items->end() && next->ArchID == current->ArchID)
            {
                current->SetCount(current->Count + next->Count);
                next = items->erase(next);
            }
            current = next;
        }

        // A ship in a system with no record keeps its loot as it is.
        if (system == nullptr)
            return;
        CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
        if (ship == nullptr)
            return;

        // The players within s_SpaceSupportLootRadius of the ship.
        std::vector<CContentPlayerState*> players;
        Vector position;
        ship->GetPosition(&position);
        system->FindPlayersNear(&position, &s_SpaceSupportLootRadius, &players);

        // Their worth summed in a float (rounded per player).
        float worth = 0.0f;
        for (std::vector<CContentPlayerState*>::iterator it = players.begin();
             it != players.end(); ++it)
            worth = (float)((*it)->GetWorth() + (double)worth);

        if (!items->empty())
        {
            int const worthValue = (int)worth;

            for (std::vector<EquipDesc>::iterator item = items->begin(); item != items->end();
                 ++item)
            {
                // The loot properties of the item's good, else the default commodity /
                // equipment record. With neither, the item is not dropped.
                // Each item starts at good 0, not a commodity.
                unsigned int const archID = item->ArchID;
                unsigned int goodID = 0;
                bool commodity = false;
                pub::TranslateArchToGood(archID, goodID);
                pub::IsCommodity(goodID, commodity);
                FLootProps* props = FindLootProps(&goodID);
                if (props == nullptr)
                {
                    if (commodity)
                        props = FindDefaultCommodityLootProps();
                    else
                        props = FindDefaultEquipmentLootProps();
                    bool& reported = s_ReportedMissingDefaultLoot[commodity ? 0 : 1];
                    if (props == nullptr && !reported)
                    {
                        reported = true;
                        g_Fdump(FDUMP_ERROR,
                                "%s(%d) : *** ERROR: lootprops.ini has no [mLootProps] %s; "
                                "loot without its own record is not dropped\n",
                                __FILE__, __LINE__,
                                commodity ? "default_commodity" : "default_equipment");
                    }
                }

                int const count = item->Count;
                int newCount = 0;
                // Worth below drop_properties[1] (signed) -> 0.
                if (props != nullptr && worthValue >= props->MinWorth)
                {
                    // The excess worth, per drop_properties[2], capped at the count, rounded;
                    // a divisor 0 keeps the count; no excess gives 0.
                    int const excess = worthValue - props->MinWorth;
                    int scaled = 0;
                    if (excess > 0)
                    {
                        scaled = count;
                        if (props->WorthPerUnit != 0)
                        {
                            int capped = excess / props->WorthPerUnit;
                            if (capped >= count)
                                capped = count;
                            scaled = (int)floor((double)capped + 0.5);
                        }
                    }

                    // + drop_properties[3], at most drop_properties[4], then at most the count.
                    int bounded = props->MaxCandidates;
                    if (props->BonusCount + scaled < props->MaxCandidates)
                        bounded = scaled + props->BonusCount;
                    if (bounded >= count)
                        bounded = count;

                    // x = (float)(n * drop chance); floor(x) items, and one more when
                    // rand()/32768 < the float fraction (unordered skips).
                    float const expected = (float)(
                        (double)bounded * (double)props->DropChance);
                    newCount = (int)floor((double)expected);
                    float const fraction = (float)(
                        (double)expected - floor((double)expected));
                    if ((double)rand() * (double)(1.0f / 32768.0f) <
                        (double)fraction)
                        ++newCount;

                    // At most drop_properties[5].
                    if (newCount >= props->MaxDrops)
                        newCount = props->MaxDrops;
                }

                // Health LOOT_HEALTH_MIN + rand()/32768 * LOOT_HEALTH_RANGE (the range widened
                // to double).
                float const status = (float)(
                    (double)rand() * (double)(1.0f / 32768.0f) *
                        (double)LOOT_HEALTH_RANGE +
                    LOOT_HEALTH_MIN);
                item->SetStatus(status);
                item->SetCount(newCount);
            }
        }

        // Phantom loot only when asked for, for an NPC ship (not a Nomad while
        // s_PhantomLootExcludesNomads).
        if (!addPhantomLoot || !ship->IsNpcShip())
            return;
        if (s_PhantomLootExcludesNomads && ship->GetAffiliation() == NOMAD_GROUP_ID)
            return;

        std::vector<PhantomLoot const*> phantoms;
        int const rank = ship->GetReputationRank();
        CollectPhantomLoot(&rank, &phantoms);
        for (std::vector<PhantomLoot const*>::iterator it = phantoms.begin();
             it != phantoms.end(); ++it)
        {
            // Ignore differences of 0.01 or less and unordered comparisons.
            float const chance = (*it)->PercentChance;
            if (!((double)rand() * (double)(1.0f / 32768.0f) <
                  (double)chance))
                continue;

            // Signed division.
            EquipDesc desc;
            desc.SetArchID((*it)->Nickname.ID);
            int const range = (*it)->NumToDropMax - (*it)->NumToDropMin + 1;
            desc.SetCount(rand() * range / 32768 + (*it)->NumToDropMin);

            items->push_back(desc);
        }
    }

    // The search of g_DockingShips by ship id of several HandleMessage cases.
    std::list<DockQueueEntry>::iterator FindDockingShip(unsigned int shipID)
    {
        return FindDockQueueEntry(&g_DockingShips, shipID);
    }

    // The launch queue erase of the SPACE_EXIT and SYSTEM_EXIT cases.
    void EraseAllDockLaunchQueues()
    {
        g_DockLaunchQueues.erase(g_DockLaunchQueues.begin(), g_DockLaunchQueues.end());
    }

    // The terminal erase of the OBJECT_DESTROYED case: the first terminal state of this
    // target.
    void EraseFirstTerminalOf(std::vector<DockTerminal>* terminals, unsigned int dockTargetID)
    {
        for (std::vector<DockTerminal>::iterator it = terminals->begin(); it != terminals->end();
             ++it)
        {
            if (it->DockTargetID == dockTargetID)
            {
                terminals->erase(it);
                return;
            }
        }
    }

    // msg reads the payload of SYSTEM_LOADED and SYSTEM_UNLOADED, a single system id.
    // Order: some ids first go to the GCS handlers and to the NPC ship event list; then the
    // main switch; then a tail run for every id: SYSTEM_LOADED / SYSTEM_UNLOADED to the GCS
    // handlers, ApplyDockTerminalStates unless JUMPGATE_ACT, and every non-null ship of
    // g_SpaceSupportGuidedShips forwards (id, parms) to its guide before the null entries are
    // erased.
    // Retail: 0x06f5d560
    void CSpaceSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        using pub::Controller::Message;
        unsigned int const* msg = static_cast<unsigned int const*>(parms);

        switch (messageID)
        {
        case Message::OBJECT_DAMAGED:
        case Message::HAIL:
        case Message::HEARTBEAT:
        case Message::PHANTOM_ENTER:
        case Message::PHANTOM_EXIT:
        case Message::DEATH_FUSE_LIT:
        case Message::OBJECT_DESTROYED:
        case Message::TIMER_EXPIRED:
        case Message::COMBAT_STATE:
        case Message::COMBAT_DRIFT:
        case Message::NPC_TURNED_HOSTILE:
        case Message::FLEE_REQUEST:
        case Message::DAMAGE_REPUTATION:
        case Message::FORMATION_LEADER_CHANGED:
        case Message::SHIP_IN_SIGHTS:
            g_GcsHandlers.HandleMessage(messageID, parms);
            break;
        default:
            break;
        }

        if (messageID == Message::COMM_COMPLETE || messageID == Message::OBJECT_DESTROYED ||
            messageID == Message::TIMER_EXPIRED)
            g_NpcShipEvents.HandleMessage(messageID, parms);

        switch (messageID)
        {
        case Message::COMM_COMPLETE:
        {
            // A comm line ended.
            pub::Controller::CommCompleteMessage const* done =
                static_cast<pub::Controller::CommCompleteMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&done->SystemID);
            if (system != nullptr)
                system->SendPendingComms(done->SpeakerID, done->ListenerID,
                                         done->LastTextID);
            g_GcsConversations.OnMessage(done);
            break;
        }
        case Message::OBJECT_DAMAGED:
        {
            ObjectDamagedMessage const* event = static_cast<ObjectDamagedMessage const*>(parms);
            OnDamageReputation(event);
            CSystemInfo* system = FindSystemInfo(&event->SystemID);           // not null-tested
            CContentShipBase* ship =
                static_cast<CContentShipBase*>(system->FindShip(event->ObjID));
            if (ship != nullptr)
                ship->AddDamage(&event->InflictorID, event->Damage);
            break;
        }
        case Message::DOCK_CANCEL:
        {
            pub::Controller::DockCancelMessage const* const cancel =
                static_cast<pub::Controller::DockCancelMessage const*>(parms);
            CancelShipDocking(cancel->ShipID, cancel->TargetID, true);
            break;
        }
        case Message::DOCK_COMPLETE:
        {
            pub::Controller::DockCompleteMessage const* const docked =
                static_cast<pub::Controller::DockCompleteMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&docked->SystemID);
            if (system == nullptr)
                break;
            unsigned int systemID = system->GetSystemID();
            BreakFormationAtDock(&systemID, &docked->ShipID, true, false);
            SetDockEquipment(docked->ShipID, false, false, nullptr);
            std::list<DockQueueEntry>::iterator it = FindDockingShip(docked->ShipID);
            if (it == g_DockingShips.end())
                break;
            FinishDocking(&it);
            UpdateDockQueues();
            break;
        }
        case Message::DOCK_REQUEST:
        {
            pub::Controller::DockRequestMessage const* const request =
                static_cast<pub::Controller::DockRequestMessage const*>(parms);
            std::list<DockQueueEntry>::iterator it = FindDockingShip(request->ShipID);
            if (it != g_DockingShips.end())
                FinishDocking(&it);
            // Its DockHostResponse is not used here.
            HandleDockRequest(request);
            break;
        }
        case Message::EQUIP_DROP_LOOT:
        {
            // Equipment about to drop as loot (Server copies Desc back and loots that). Not
            // inflicted by a player's ship -> the count becomes 0.
            EquipDropLootMessage* event =
                static_cast<EquipDropLootMessage*>(const_cast<void*>(parms));
            if (FindContentPlayerStateByShip(&event->InflictorID) == nullptr)
            {
                event->Desc.SetCount(0);
                break;
            }
            // A one-element copy goes through PrepareLoot and is copied back.
            std::vector<EquipDesc> items;
            items.insert(items.begin(), 1, event->Desc);
            PrepareLoot(FindSystemInfo(&event->SystemID), event->ObjID, &items, false);
            event->Desc = items[0];
            break;
        }
        case Message::TRADELANE_REQUEST:
            HandleTradelaneRequest(static_cast<pub::Controller::TradelaneRequestMessage const*>(parms));
            break;
        case Message::TRADELANE_RELEASE:
            HandleTradelaneRelease(static_cast<pub::Controller::ShipRequestMessage const*>(parms));
            break;
        case Message::FORMATION_REQUEST:
            OnFormationRequest(static_cast<pub::Controller::ShipRequestMessage const*>(parms));
            break;
        case Message::FORMATION_LEAVE:
        {
            pub::Controller::ShipRequestMessage const* const request =
                static_cast<pub::Controller::ShipRequestMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&request->SystemID);         // not null-tested
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(request->ShipID));
            if (ship != nullptr && ship->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(ship, ship->GetFormationID());
                ship->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            ResetFormationState(static_cast<CContentShipBase*>(system->FindShip(request->ShipID)));
            if (!pub::SinglePlayer())
                break;
            CContentPlayerState* player = FindContentPlayerStateByShip(&request->ShipID);
            if (player != nullptr && player->GetManeuverBehaviorID() == BEHAVIOR_FORMATION)
                player->SetManeuverBehaviorID(0);
            break;
        }
        case Message::HEARTBEAT:
            OnHeartbeat(static_cast<float const*>(parms));
            break;
        case Message::SHIP_LEFT_SYSTEM:
        {
            // An object of the system's list is destroyed.
            pub::Controller::ShipLeftSystemMessage const* left =
                static_cast<pub::Controller::ShipLeftSystemMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&left->SystemID);
            if (system == nullptr || system->FindSpaceObj(left->ShipID) == nullptr)
                break;
            pub::SpaceObj::Destroy(left->ShipID, DESTROY_VANISH);
            break;
        }
        case Message::DOCK_EVENT:
        {
            // Landed: the ship's docking ends; otherwise its dock terminal is marked.
            pub::Controller::DockEventMessage const* const dock =
                static_cast<pub::Controller::DockEventMessage const*>(parms);
            if (dock->Land)
            {
                CancelShipDocking(dock->ShipID, 0, false);
                break;
            }
            std::list<DockQueueEntry>::iterator it = FindDockingShip(dock->ShipID);
            if (it == g_DockingShips.end())
                break;
            it->FinishOnClear = true;
            MarkDockTerminal(it->DockTargetID, it->DockIndex, false);
            UpdateDockQueues();
            break;
        }
        case Message::LAUNCH_COMPLETE:
        {
            std::list<DockQueueEntry>::iterator it =
                FindDockingShip(static_cast<pub::Controller::LaunchCompleteMessage const*>(parms)->ShipID);
            if (it != g_DockingShips.end())
                FinishDocking(&it);
            break;
        }
        case Message::PLAYER_MANEUVER:
        {
            pub::Controller::PlayerManeuverMessage const* maneuver =
                static_cast<pub::Controller::PlayerManeuverMessage const*>(parms);
            CContentPlayerState* player = FindContentPlayerState(maneuver->PlayerID);
            if (player == nullptr)
                break;
            player->SetManeuverBehaviorID(maneuver->BehaviorID);
            player->SetManeuverTargetID(maneuver->TargetID);
            break;
        }
        case Message::FREE_TERMINAL_REQUEST:
        {
            // The player's ship arch, its mission properties, a terminal for them (index -1 in
            // multiplayer, 0 in single player; no position) -> ReportFreeTerminal on
            // DOCK_HOST_RESPONSE_PROCEED.
            pub::Controller::FreeTerminalRequestMessage const* request =
                static_cast<pub::Controller::FreeTerminalRequestMessage const*>(parms);
            unsigned int shipArchID;
            pub::Player::GetShipID(request->PlayerID, shipArchID);
            std::vector<unsigned int> classIDs;
            if (GetShipMissionProperties(shipArchID, &classIDs))
            {
                int dockIndex = pub::SinglePlayer() ? 0 : -1;
                if (ChooseDockTerminal(&classIDs, &request->DockTargetID, nullptr, &dockIndex) ==
                    DOCK_HOST_RESPONSE_PROCEED)
                    pub::ReportFreeTerminal(request->DockTargetID, dockIndex);
            }
            break;
        }
        case Message::SPACE_ENTER:
            OnSpaceEnter(static_cast<pub::Controller::SpaceEnterMessage const*>(parms));
            break;
        case Message::SPACE_EXIT:
        {
            // No system or an empty one drops every launch queue.
            pub::Controller::SpaceExitMessage const* spaceExit =
                static_cast<pub::Controller::SpaceExitMessage const*>(parms);
            if ((spaceExit->SystemID & ID_VALUE_MASK) == 0 ||
                !IsContentSystemOccupied(spaceExit->SystemID))
                EraseAllDockLaunchQueues();
            CSystemInfo* system = FindSystemInfo(&spaceExit->SystemID);
            if (system != nullptr)
                system->OnPlayerChanged(
                    FindContentPlayerState(spaceExit->PlayerID));
            break;
        }
        case Message::OBJECT_DESTROYED:
            OnObjectDestroyed(static_cast<ObjectDestroyedMessage*>(const_cast<void*>(parms)));
            break;
        case Message::SYSTEM_EXIT:
            OnSystemExit(static_cast<pub::Controller::SystemExitMessage const*>(parms));
            break;
        case Message::SYSTEM_ENTER:
            OnSystemEnter(static_cast<pub::Controller::SystemEnterMessage const*>(parms));
            break;
        case Message::SYSTEM_LOADED:
            // Not null-tested.
            FindSystemInfo(&msg[0])->LoadFull();
            break;
        case Message::SYSTEM_UNLOADED:
            // Every applied terminal state is forgotten.
            FindSystemInfo(&msg[0])->UnloadFull();
            g_DockTerminalsApplied.clear();
            break;
        case Message::TIMER_EXPIRED:
            OnTimerExpired(static_cast<pub::Controller::TimerExpired const*>(parms));
            break;
        case Message::DAMAGE_REPUTATION:
        {
            // Provoked, and a player's ship sharing its formation group with the other ship
            // -> the ship leaves the formation.
            pub::Controller::DamageReputationMessage const* const reputation =
                static_cast<pub::Controller::DamageReputationMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&reputation->SystemID);
            if (system == nullptr || reputation->Provoked != 1)
                break;
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(reputation->AttackerID));
            CContentShipBase* other = static_cast<CContentShipBase*>(system->FindShip(reputation->VictimID));
            if (ship == nullptr || other == nullptr)
                break;
            if (FindContentPlayerStateByShip(&reputation->AttackerID) == nullptr)
                break;
            if (ship->GetFormationID() == other->GetFormationID())
                RemoveFromFormation(ship);
            break;
        }
        case Message::NPC_SHIP_CREATED:
            // Parms = &ship.
            ResetFormationState(*static_cast<CContentNpcShip* const*>(parms));
            break;
        default:
            break;
        }

        // The tail, for every id.
        if (messageID == Message::SYSTEM_LOADED || messageID == Message::SYSTEM_UNLOADED)
            g_GcsHandlers.HandleMessage(messageID, parms);
        if (messageID != Message::JUMPGATE_ACT)
            ApplyDockTerminalStates();

        for (std::list<CContentNpcShip*>::iterator it = g_SpaceSupportGuidedShips.begin();
             it != g_SpaceSupportGuidedShips.end(); ++it)
        {
            if (*it != nullptr)
                (*it)->ForwardToGuide(messageID, parms);
        }
        std::list<CContentNpcShip*>::iterator it = g_SpaceSupportGuidedShips.begin();
        while (it != g_SpaceSupportGuidedShips.end())
        {
            if (*it != nullptr)
                ++it;
            else
                it = g_SpaceSupportGuidedShips.erase(it);
        }
    }

    // Case FORMATION_REQUEST of HandleMessage: a ship asks to join a formation.
    void CSpaceSupport::OnFormationRequest(pub::Controller::ShipRequestMessage const* request)
    {
        CSystemInfo* system = FindSystemInfo(&request->SystemID);
        FormationRtype const result =
            HandleFormationRequest(&request->ShipID, &request->TargetID, system);
        if (result == FORMATION_RTYPE_OK)
        {
            // The ship (not null-tested) leaves its old formation state, is told OK, and
            // follows a docking leader.
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(request->ShipID));
            ResetFormationState(ship);
            pub::SpaceObj::FormationResponse(request->ShipID, FORMATION_RTYPE_OK);
            FollowLeaderIntoDock(ship);
        }
        else
        {
            pub::SpaceObj::FormationResponse(request->ShipID, result);
        }
    }

    // Ship lifetimes and reputation use the fixed heartbeat interval. Hostile contacts and
    // conversations use the elapsed time reported by the controller.
    void CSpaceSupport::OnHeartbeat(float const* elapsed)
    {
        // Every system runs its NPC ship lives, then every system drops its flagged
        // objects (both with the heartbeat period s_SpaceSupportHeartbeat, not the elapsed
        // time).
        std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
        for (std::map<unsigned int, CSystemInfo>::iterator it = systems->begin();
             it != systems->end(); ++it)
        {
            it->second.UpdateNpcShipLives(s_SpaceSupportHeartbeat);
        }
        for (std::map<unsigned int, CSystemInfo>::iterator it = systems->begin();
             it != systems->end(); ++it)
        {
            it->second.DestroyFlaggedObjectsAwayFromPlayers(s_SpaceSupportHeartbeat);
        }
        UpdateDockQueues();
        LaunchQueuedShips();
        OnHeartbeatReputation(s_SpaceSupportHeartbeat);
        float deltaTime = *elapsed;
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
                 players.begin();
             it != players.end(); ++it)
        {
            CContentPlayerShip* ship = it->second->GetShipObject();
            if (ship != nullptr)
                ship->UpdateHostileContacts(deltaTime);
        }
        g_GcsConversations.Update(deltaTime);
    }

    // Hold the launch terminal until the player clears it and queue the launch conversation.
    void CSpaceSupport::OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter)
    {
        if (!pub::SinglePlayer())
            SyncSolarAttitudes(spaceEnter);
        unsigned int targetType;
        if (pub::SpaceObj::GetType(spaceEnter->LaunchObjID, targetType) != 0)
            return;
        if ((targetType & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING |
                           OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL |
                           OBJ_MINING)) == 0)
            return;
        DockQueueEntry entry;
        entry.SystemID = spaceEnter->SystemID;
        entry.DockTargetID = spaceEnter->LaunchObjID;
        entry.DockIndex = spaceEnter->LaunchIndex;
        pub::Player::GetShip(spaceEnter->PlayerID, entry.ShipID);
        entry.FinishOnClear = true;
        g_DockingShips.push_back(entry);
        if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
        {
            // The dock hail handler keeps quiet about the ship for 30 s.
            int const handlerType = GCS_HANDLER_DOCK_HAIL;
            void* const anyPhantom = nullptr;
            static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType))
                ->SuppressHail(&entry.ShipID, &anyPhantom,
                               CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
        }
        // The launch event (the player state lookup's result is dropped).
        CGcsLaunchEvent event;
        event.System = FindSystemInfo(&spaceEnter->SystemID);
        pub::SpaceObj::TerminalInfo info;
        pub::SpaceObj::GetTerminalInfo(entry.DockTargetID, entry.DockIndex, info);
        event.Speaker = entry.DockTargetID;
        event.TerminalType = info.Type;
        event.Listener = entry.ShipID;
        event.DockIndex = entry.DockIndex;
        g_GcsConversations.QueueConversation(&event);
    }

    // Leaving an empty system clears launch queues in every system.
    void CSpaceSupport::OnSystemExit(pub::Controller::SystemExitMessage const* systemExit)
    {
        if ((systemExit->SystemID & ID_VALUE_MASK) == 0 ||
            !IsContentSystemOccupied(systemExit->SystemID))
            EraseAllDockLaunchQueues();
        CSystemInfo* system = FindSystemInfo(&systemExit->SystemID);
        if (system == nullptr)
            return;
        // Not null-tested.
        CContentPlayerState* player = FindContentPlayerState(systemExit->PlayerID);
        if (player->GetShipObject() != nullptr)
        {
            // The docking entry of the ship is finished unless its system is the one the
            // player goes to.
            std::list<DockQueueEntry>::iterator it =
                FindDockingShip(player->GetShipObject()->SpaceObjID);
            if (it != g_DockingShips.end() && it->SystemID != systemExit->ToSystemID)
                FinishDocking(&it);
        }
        system->RemovePlayer(player);
    }

    // Reset the arriving player's contacts and reserve the airlock until the ship clears it.
    void CSpaceSupport::OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter)
    {
        CSystemInfo* system = FindSystemInfo(&systemEnter->SystemID);
        if (system != nullptr)
        {
            CContentPlayerState* player = FindContentPlayerState(systemEnter->PlayerID);
            system->AddPlayer(player);
            if (player->GetShipObject() != nullptr)
            {
                player->GetShipObject()->ClearScanTarget();
                player->GetShipObject()->ResetHostileState();
            }
        }
        // Arriving through an airlock: the player's ship enters the docking
        // list as launched.
        if (systemEnter->ArrivalObjID == 0)
            return;
        unsigned int arrivalType;
        if (pub::SpaceObj::GetType(systemEnter->ArrivalObjID, arrivalType) != 0 ||
            (arrivalType & OBJ_AIRLOCK_GATE) == 0)
            return;
        DockQueueEntry entry;
        entry.SystemID = systemEnter->SystemID;
        entry.DockTargetID = systemEnter->ArrivalObjID;
        entry.DockIndex = 0;
        pub::Player::GetShip(systemEnter->PlayerID, entry.ShipID);
        entry.FinishOnClear = true;
        g_DockingShips.push_back(entry);
    }

    // The music timer is private to SpaceSupport. Forward other timers to both handlers.
    void CSpaceSupport::OnTimerExpired(pub::Controller::TimerExpired const* timer)
    {
        if (timer->TimerID == s_SpaceSupportMusicTimerID)
        {
            pub::Audio::CancelMusic(timer->UserData);
            return;
        }
        HandleFactionNameTimer(timer);
        g_MessageRouter->OnTimerExpired(timer);
    }

    // Resolve loot, reputation and formation succession while the ship is still registered.
    // Then release docking and gate records for the destroyed object.
    void CSpaceSupport::OnObjectDestroyed(ObjectDestroyedMessage* event)
    {
        unsigned int objectID = event->ObjID;

        // Players whose maneuver target is the object clear it.
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
                 players.begin();
             it != players.end(); ++it)
        {
            if (it->second->GetManeuverTargetID() == objectID)
                it->second->SetManeuverTargetID(0);
        }

        CSystemInfo* system = FindSystemInfo(&event->SystemID);
        CContentShipBase* ship = nullptr;
        if (system != nullptr)
            ship = static_cast<CContentShipBase*>(system->FindShip(objectID));
        if (ship != nullptr)
        {
            if (ship->IsInTradeLane())
            {
                unsigned int entryRing = 0;
                unsigned int endRing = 0;
                ship->GetTradeLaneRings(&entryRing, &endRing);
                system->RemoveTradeLaneShip(&objectID, &entryRing);
            }

            CContentNpcShip* npcShip = nullptr;
            bool guideKept = false;
            if (ship->IsNpcShip())
                npcShip = static_cast<CContentNpcShip*>(ship);

            if (event->Kind == DESTROY_FUSE)
            {
                unsigned int topPlayer = 0;
                unsigned int topAny = 0;
                ship->GetTopDamagers(&topPlayer, &topAny);
                if (topPlayer != 0 && topPlayer == topAny)
                {
                    PrepareLoot(system, ship->SpaceObjID, &event->DroppedEquip, true);
                }
                else
                {
                    // Only a kill a player earned drops loot.
                    event->DroppedEquip.clear();
                }
                // The kill's reputation hit.
                ApplyKillReputation(ship, topPlayer != 0 ? &topPlayer : &event->KillerID);
                if (npcShip != nullptr)
                    guideKept = PromoteFormationLeader(system, npcShip);
                CContentPlayerState* killer = FindContentPlayerStateByShip(&event->KillerID);
                if (killer != nullptr)
                    killer->CountShipTypeKilled(ship->GetShipArchID());
            }

            // An NPC ship's guide loses its ship unless kept.
            if (npcShip != nullptr && !guideKept && npcShip->GetGuide() != nullptr)
                npcShip->GetGuide()->SetShip(nullptr);
        }

        // A killed object owned by a player -> "music_death" for him.
        if (event->OwnerPlayer != 0 && event->Kind == DESTROY_FUSE)
        {
            pub::Audio::Tryptich track;
            track.SpaceMusic = 0;
            track.DangerMusic = 0;
            track.BattleMusic = 0;
            track.OverrideMusic = pub::GetNicknameID("music_death");
            track.PlayOnce = 1;
            float const fade = -1.0f;
            track.FadeBits = BitCast<unsigned int>(fade);
            pub::Audio::SetMusic(event->OwnerPlayer, track);
        }

        g_DockLaunchQueues.erase(objectID);
        RemoveContentNpcGateLock(&objectID);
        unsigned int const allPlayers = 0;
        UnregisterContentGateLock(&allPlayers, &objectID);
        if (system != nullptr)
        {
            system->RemoveSpaceObj(objectID, true);
            system->RemoveMissionObject(objectID);
        }
        CancelShipDocking(objectID, 0, false);
        EraseFirstTerminalOf(&g_DockTerminals, objectID);
        EraseFirstTerminalOf(&g_DockTerminalsApplied, objectID);
    }
} // namespace

// Per sphere: the offset and its squared length stay in x87 precision (z*z + y*y + x*x;
// double here); the length is the square times the fast inverse square root refined once,
// from the square stored as float. Strictly below the radius is inside; equal, greater or
// unordered is outside.
// Retail: 0x06f616e0
bool __cdecl TestExclusionSpheres(Vector const* position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool const* all, bool const* insideFlag)
{
    if (spheres == nullptr)
        return true;

    int inside = 0;
    int outside = 0;
    for (std::vector<SpacePopExclusionSphere>::const_iterator it = spheres->begin();
         it != spheres->end(); ++it)
    {
        double dx = (double)position->x - it->x;
        double dy = (double)position->y - it->y;
        double dz = (double)position->z - it->z;
        double square = dz * dz + dy * dy + dx * dx;
        float storedSquare = (float)square;
        int const bits = 0x5f3759df - (BitCast<int>(storedSquare) >> 1);
        float const guess = BitCast<float>(bits);
        double distance =
            (1.5f - (double)guess * guess * square * 0.5f) * guess * square;
        if (s_ExclusionSpheresActive && distance < it->Radius)
            ++inside;
        else
            ++outside;
    }

    int count = (int)spheres->size();
    if (*all)
        return *insideFlag ? inside == count : outside == count;
    return *insideFlag ? inside > 0 : outside > 0;
}

// Supply a direct flight even when the planner returns false. Preserve its return value.
// Retail: 0x06f5e910
bool __cdecl BuildBestPathLegs(unsigned int /*playerID*/, CSystemInfo* system, Vector const* from,
                               Vector const* to, std::list<NNPathLeg>* legs, int flags,
                               float const* range, int param8)
{
    bool const path = BuildNNPath(system, from, to, legs, flags, range, param8);
    if (path)
        return path;

    legs->clear();

    NNPathLeg leg;
    leg.Kind = NN_PATH_LEG_FLIGHT;
    leg.PointA = *from;
    leg.PointB = *to;
    leg.ObjectA = 0;
    leg.ObjectB = 0;
    legs->push_back(leg);
    return path;
}

IDLL* CreateSpaceSupport(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CSpaceSupport(controllerID);
}
