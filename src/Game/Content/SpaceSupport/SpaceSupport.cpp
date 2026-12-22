// The SpaceSupport controller: it passes the events in space on to the NPC ships, the radio
// chatter, the loot, the docking and the reputation.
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
#include "Server/GameObjectEvents.h"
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

// The message router sets its timers on this controller too.
unsigned int g_SpaceSupportControllerID = 0;

std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

// Types and helpers local to this file.
namespace
{
    // Seconds.
    float s_SpaceSupportHeartbeat = 1.0f;

    // MakeID("fc_n_grp").
    unsigned int const NOMAD_GROUP_ID = 0x62e8;
    bool s_PhantomLootExcludesNomads = true;
    // While false, every point is outside every sphere.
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

    // The timer that stops the music of a player.
    unsigned int s_SpaceSupportMusicTimerID = g_ContentNextUniqueID++;

    // For commodities ([0]) and equipment ([1]).
    bool s_ReportedMissingDefaultLoot[2] = {false, false};

    struct CSpaceSupport : IDLL
    {
        explicit CSpaceSupport(unsigned int controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        void InitGcs();
        void OnFormationRequest(pub::Controller::ShipRequestMessage const* request);
        void OnHeartbeat(float const* elapsed);
        void OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter);
        void OnObjectDestroyed(ObjectDestroyedMessage* event);
        void OnSystemExit(pub::Controller::SystemExitMessage const* systemExit);
        void OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter);
        void OnTimerExpired(pub::Controller::TimerExpired const* timer);
        // Merges duplicates in items, sets the counts from the worth of the players near the
        // ship, and gives each item a random health. With addPhantomLoot, an NPC ship also
        // drops the [PhantomLoot] of its rank.
        void PrepareLoot(CSystemInfo* system, unsigned int shipID, std::vector<EquipDesc>* items,
                         bool addPhantomLoot);
        // Sets the attitude of the solars of the system towards a player to his reputation with
        // their factions. Multiplayer only.
        void SyncSolarAttitudes(pub::Controller::SpaceEnterMessage const* spaceEnter);
        // Gives the formation, directives and guide of a destroyed leader to a new leader.
        // Without an NPC wingman the players leave the formation. True when there is a new
        // leader.
        bool PromoteFormationLeader(CSystemInfo* system, CContentNpcShip* ship);
        // An NPC ship: one of LARGE_SHIPS before any other, then the one with the highest rank.
        // Moves it to the front of ships, which must have an NPC ship.
        CContentShipBase* PickFormationLeader(std::list<CContentShipBase*>* ships);
    };

    // Retail: 0x06f68960
    void CSpaceSupport::SyncSolarAttitudes(pub::Controller::SpaceEnterMessage const* spaceEnter)
    {
        constexpr double ATTITUDE_TOLERANCE = 0.01;

        unsigned int shipID = 0;
        pub::Player::GetShip(spaceEnter->PlayerID, shipID);
        if (shipID == 0)
            return;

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

            float attitude = 0.0f;
            float feeling = 0.0f;
            pub::Reputation::GetAttitude(solarRep, playerRep, attitude);
            pub::Reputation::GetReputation(playerRep, affiliation, feeling);

            if (std::fabs((double)attitude - (double)feeling) > ATTITUDE_TOLERANCE)
                pub::Reputation::SetAttitude(solarRep, playerRep, feeling);
        }
    }

    // Metres. The worth of the players within it sets the loot of a ship.
    float s_SpaceSupportLootRadius = 5000.0f;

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

        ships->erase(bestIt);
        ships->push_front(best);
        return best;
    }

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

        for (CContentShipBase* member : members)
        {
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
            for (CContentShipBase* playerWingman : playerWingmen)
            {
                CContentShipBase* wingman = static_cast<CContentShipBase*>(
                    playerWingman->GetSystem()->FindShip(playerWingman->SpaceObjID));
                if (wingman == nullptr || wingman->GetFormationID() == NO_FORMATION_ID)
                    continue;
                CancelDockingBehindLeader(wingman, wingman->GetFormationID());
                wingman->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            return false;
        }

        for (CContentShipBase* playerWingman : playerWingmen)
            npcWingmen.push_back(playerWingman);

        CContentShipBase* newLeader = PickFormationLeader(&npcWingmen);
        FormFormation(&npcWingmen, ship->GetFormation(), false);
        newLeader->FollowDirectivesOf(ship);
        static_cast<CContentNpcShip*>(newLeader)->SetGuide(ship->GetGuide(), true, false);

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

    // Retail: 0x06f5cda0
    void CSpaceSupport::InitGcs()
    {
        g_GcsHandlers.AddHandler(GCS_HANDLER_DOCK_HAIL);
        g_GcsHandlers.AddHandler(GCS_HANDLER_COMBAT);
        g_GcsHandlers.AddHandler(GCS_HANDLER_FIDGET);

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

        GcsEventType const categories[] = {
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
        constexpr double LOOT_HEALTH_MIN = 0.5;
        constexpr float LOOT_HEALTH_RANGE = 0.3f;

        Vc6Sort::Sort(items->data(), items->data() + items->size(),
                      [](EquipDesc const& a, EquipDesc const& b) { return a.ArchID < b.ArchID; });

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

        if (system == nullptr)
            return;
        CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
        if (ship == nullptr)
            return;

        std::vector<CContentPlayerState*> players;
        Vector position;
        ship->GetPosition(&position);
        system->FindPlayersNear(&position, &s_SpaceSupportLootRadius, &players);

        float worth = 0.0f;
        for (CContentPlayerState* player : players)
            worth = (float)(player->GetWorth() + (double)worth);

        if (!items->empty())
        {
            int const worthValue = (int)worth;

            for (EquipDesc& item : *items)
            {
                // From the good of the item, else from the default for commodities or
                // equipment. An item with neither is not dropped.
                unsigned int const archID = item.ArchID;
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

                int const count = item.Count;
                int newCount = 0;
                if (props != nullptr && worthValue >= props->MinWorth)
                {
                    // No excess gives 0; a divisor of 0 keeps the count.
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

                    int bounded = props->MaxCandidates;
                    if (props->BonusCount + scaled < props->MaxCandidates)
                        bounded = scaled + props->BonusCount;
                    if (bounded >= count)
                        bounded = count;

                    // The fraction is the chance of one more item.
                    float const expected = (float)(
                        (double)bounded * (double)props->DropChance);
                    newCount = (int)floor((double)expected);
                    float const fraction = (float)(
                        (double)expected - floor((double)expected));
                    if ((double)rand() * (double)(1.0f / 32768.0f) <
                        (double)fraction)
                        ++newCount;

                    if (newCount >= props->MaxDrops)
                        newCount = props->MaxDrops;
                }

                float const status = (float)(
                    (double)rand() * (double)(1.0f / 32768.0f) *
                        (double)LOOT_HEALTH_RANGE +
                    LOOT_HEALTH_MIN);
                item.SetStatus(status);
                item.SetCount(newCount);
            }
        }

        if (!addPhantomLoot || !ship->IsNpcShip())
            return;
        if (s_PhantomLootExcludesNomads && ship->GetAffiliation() == NOMAD_GROUP_ID)
            return;

        std::vector<PhantomLoot const*> phantoms;
        int const rank = ship->GetReputationRank();
        CollectPhantomLoot(&rank, &phantoms);
        for (PhantomLoot const* loot : phantoms)
        {
            float const chance = loot->PercentChance;
            if (!((double)rand() * (double)(1.0f / 32768.0f) <
                  (double)chance))
                continue;

            EquipDesc desc;
            desc.SetArchID(loot->Nickname.ID);
            int const range = loot->NumToDropMax - loot->NumToDropMin + 1;
            desc.SetCount(rand() * range / 32768 + loot->NumToDropMin);

            items->push_back(desc);
        }
    }

    std::list<DockQueueEntry>::iterator FindDockingShip(unsigned int shipID)
    {
        return FindDockQueueEntry(&g_DockingShips, shipID);
    }

    void EraseAllDockLaunchQueues()
    {
        g_DockLaunchQueues.erase(g_DockLaunchQueues.begin(), g_DockLaunchQueues.end());
    }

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

    // Some messages go to the radio chatter and the NPC ship timers before the switch. After
    // it, every message goes to the guides of the guided ships.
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
            pub::Controller::CommCompleteMessage const* done =
                static_cast<pub::Controller::CommCompleteMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&done->SystemID);
            if (system != nullptr)
                system->SendPendingComms(done->LastTextID);
            g_GcsConversations.OnMessage(done);
            break;
        }
        case Message::OBJECT_DAMAGED:
        {
            ObjectDamagedMessage const* event = static_cast<ObjectDamagedMessage const*>(parms);
            OnDamageReputation(event);
            CSystemInfo* system = FindSystemInfo(&event->SystemID);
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
            HandleDockRequest(request);
            break;
        }
        case Message::EQUIP_DROP_LOOT:
        {
            // Server drops what Desc has after this. Only a player's hit makes equipment drop.
            EquipDropLootMessage* event =
                static_cast<EquipDropLootMessage*>(const_cast<void*>(parms));
            if (FindContentPlayerStateByShip(&event->InflictorID) == nullptr)
            {
                event->Desc.SetCount(0);
                break;
            }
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
            CSystemInfo* system = FindSystemInfo(&request->SystemID);
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(request->ShipID));
            if (ship != nullptr && ship->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(ship, ship->GetFormationID());
                ship->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            // The ship can be gone already.
            if (ship != nullptr)
                ResetFormationState(ship);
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
            // In single player only the first terminal is tried.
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
                    pub::ReportFreeTerminal(dockIndex);
            }
            break;
        }
        case Message::SPACE_ENTER:
            OnSpaceEnter(static_cast<pub::Controller::SpaceEnterMessage const*>(parms));
            break;
        case Message::SPACE_EXIT:
        {
            // Without a player in the system, all launch queues are emptied, also those of
            // other systems.
            pub::Controller::SpaceExitMessage const* spaceExit =
                static_cast<pub::Controller::SpaceExitMessage const*>(parms);
            if (!IsSetID(spaceExit->SystemID) ||
                !IsContentSystemOccupied(spaceExit->SystemID))
                EraseAllDockLaunchQueues();
            CSystemInfo* system = FindSystemInfo(&spaceExit->SystemID);
            if (system != nullptr)
                system->OnPlayerChanged();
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
            FindSystemInfo(&msg[0])->LoadFull();
            break;
        case Message::SYSTEM_UNLOADED:
            FindSystemInfo(&msg[0])->UnloadFull();
            g_DockTerminalsApplied.clear();
            break;
        case Message::TIMER_EXPIRED:
            OnTimerExpired(static_cast<pub::Controller::TimerExpired const*>(parms));
            break;
        case Message::DAMAGE_REPUTATION:
        {
            // A player who attacks a ship of his own formation leaves the formation.
            pub::Controller::DamageReputationMessage const* const reputation =
                static_cast<pub::Controller::DamageReputationMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&reputation->SystemID);
            if (system == nullptr || !reputation->Provoked)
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
            ResetFormationState(*static_cast<CContentNpcShip* const*>(parms));
            break;
        default:
            break;
        }

        if (messageID == Message::SYSTEM_LOADED || messageID == Message::SYSTEM_UNLOADED)
            g_GcsHandlers.HandleMessage(messageID, parms);
        if (messageID != Message::JUMPGATE_ACT)
            ApplyDockTerminalStates();

        for (CContentNpcShip* guidedShip : g_SpaceSupportGuidedShips)
        {
            if (guidedShip != nullptr)
                guidedShip->ForwardToGuide(messageID, parms);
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

    void CSpaceSupport::OnFormationRequest(pub::Controller::ShipRequestMessage const* request)
    {
        CSystemInfo* system = FindSystemInfo(&request->SystemID);
        FormationRtype const result =
            HandleFormationRequest(&request->ShipID, &request->TargetID, system);
        if (result == FORMATION_RTYPE_OK)
        {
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

    // Lifetimes and reputation use the fixed interval, contacts and conversations the elapsed
    // time.
    void CSpaceSupport::OnHeartbeat(float const* elapsed)
    {
        std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
        for (auto& [systemID, system] : *systems)
        {
            system.UpdateNpcShipLives(s_SpaceSupportHeartbeat);
        }
        for (auto& [systemID, system] : *systems)
        {
            system.DestroyFlaggedObjectsAwayFromPlayers();
        }
        UpdateDockQueues();
        LaunchQueuedShips();
        OnHeartbeatReputation(s_SpaceSupportHeartbeat);
        float deltaTime = *elapsed;
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (auto const& [playerID, player] : players)
        {
            CContentPlayerShip* ship = player->GetShipObject();
            if (ship != nullptr)
                ship->UpdateHostileContacts(deltaTime);
        }
        g_GcsConversations.Update(deltaTime);
    }

    // The launch terminal stays occupied until the ship has left it.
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
            // For all dock targets.
            void* const anyPhantom = nullptr;
            static_cast<CGcsDockHailHandler*>(GetGcsHandler(GCS_HANDLER_DOCK_HAIL))
                ->SuppressHail(&entry.ShipID, &anyPhantom,
                               CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
        }
        CGcsLaunchEvent event;
        event.System = FindSystemInfo(&spaceEnter->SystemID);
        pub::SpaceObj::TerminalInfo info;
        pub::SpaceObj::GetTerminalInfo(entry.DockTargetID, entry.DockIndex, info);
        event.Speaker = entry.DockTargetID;
        event.DockType = info.Type;
        event.Listener = entry.ShipID;
        event.DockIndex = entry.DockIndex;
        g_GcsConversations.QueueConversation(&event);
    }

    // Without a player in the system, all launch queues are emptied, also those of other
    // systems.
    void CSpaceSupport::OnSystemExit(pub::Controller::SystemExitMessage const* systemExit)
    {
        if (!IsSetID(systemExit->SystemID) ||
            !IsContentSystemOccupied(systemExit->SystemID))
            EraseAllDockLaunchQueues();
        CSystemInfo* system = FindSystemInfo(&systemExit->SystemID);
        if (system == nullptr)
            return;
        CContentPlayerState* player = FindContentPlayerState(systemExit->PlayerID);
        if (player->GetShipObject() != nullptr)
        {
            // The ship keeps its docking entry when it stays in the system.
            std::list<DockQueueEntry>::iterator it =
                FindDockingShip(player->GetShipObject()->SpaceObjID);
            if (it != g_DockingShips.end() && it->SystemID != systemExit->ToSystemID)
                FinishDocking(&it);
        }
        system->RemovePlayer(player);
    }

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
        // The airlock stays occupied until the ship has left it.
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

    // Loot, reputation and the new leader need the ship, so its records are removed last.
    void CSpaceSupport::OnObjectDestroyed(ObjectDestroyedMessage* event)
    {
        unsigned int objectID = event->ObjID;

        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (auto const& [playerID, player] : players)
        {
            if (player->GetManeuverTargetID() == objectID)
                player->SetManeuverTargetID(0);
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
                    // A ship drops loot only when a player did the most damage.
                    event->DroppedEquip.clear();
                }
                ApplyKillReputation(ship, topPlayer != 0 ? &topPlayer : &event->KillerID);
                if (npcShip != nullptr)
                    guideKept = PromoteFormationLeader(system, npcShip);
                CContentPlayerState* killer = FindContentPlayerStateByShip(&event->KillerID);
                if (killer != nullptr)
                    killer->CountShipTypeKilled(ship->GetShipArchID());
            }

            // A guide that was not given to a new leader loses its ship.
            if (npcShip != nullptr && !guideKept && npcShip->GetGuide() != nullptr)
                npcShip->GetGuide()->SetShip(nullptr);
        }

        if (event->OwnerPlayer != 0 && event->Kind == DESTROY_FUSE)
        {
            pub::Audio::Tryptich track;
            track.SpaceMusic = 0;
            track.DangerMusic = 0;
            track.BattleMusic = 0;
            track.OverrideMusic = pub::GetNicknameID("music_death");
            track.PlayOnce = true;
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

// Retail: 0x06f616e0
bool __cdecl TestExclusionSpheres(Vector const* position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool const* all, bool const* insideFlag)
{
    if (spheres == nullptr)
        return true;

    int inside = 0;
    int outside = 0;
    for (SpacePopExclusionSphere const& sphere : *spheres)
    {
        double dx = (double)position->x - sphere.x;
        double dy = (double)position->y - sphere.y;
        double dz = (double)position->z - sphere.z;
        double square = dz * dz + dy * dy + dx * dx;
        float storedSquare = (float)square;
        int const bits = 0x5f3759df - (BitCast<int>(storedSquare) >> 1);
        float const guess = BitCast<float>(bits);
        double distance =
            (1.5f - (double)guess * guess * square * 0.5f) * guess * square;
        if (s_ExclusionSpheresActive && distance < sphere.Radius)
            ++inside;
        else
            ++outside;
    }

    int count = (int)spheres->size();
    if (*all)
        return *insideFlag ? inside == count : outside == count;
    return *insideFlag ? inside > 0 : outside > 0;
}

// Without a path legs gets one direct flight.
// Retail: 0x06f5e910
bool __cdecl BuildBestPathLegs(CSystemInfo* system, Vector const* from, Vector const* to,
                               std::list<NNPathLeg>* legs, float const* range)
{
    bool const path = BuildNNPath(system, from, to, legs, range);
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
