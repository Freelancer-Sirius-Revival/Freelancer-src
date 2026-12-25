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

#include <algorithm>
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
    const unsigned int NOMAD_GROUP_ID = 0x62e8;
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
        void HandleMessage(pub::Controller::Message messageID, const void* parms) override;

        void InitGcs();
        void OnCommComplete(const pub::Controller::CommCompleteMessage& done);
        void OnObjectDamaged(const ObjectDamagedMessage& damaged);
        void OnDockComplete(const pub::Controller::DockCompleteMessage& docked);
        void OnDockRequest(const pub::Controller::DockRequestMessage& request);
        // The server drops what is left in drop.Desc.
        void OnEquipDropLoot(EquipDropLootMessage& drop);
        void OnFormationRequest(const pub::Controller::ShipRequestMessage& request);
        void OnFormationLeave(const pub::Controller::ShipRequestMessage& request);
        void OnHeartbeat(float elapsed);
        void OnShipLeftSystem(const pub::Controller::ShipLeftSystemMessage& left);
        void OnDockEvent(const pub::Controller::DockEventMessage& dock);
        void OnLaunchComplete(const pub::Controller::LaunchCompleteMessage& launch);
        void OnPlayerManeuver(const pub::Controller::PlayerManeuverMessage& maneuver);
        void OnFreeTerminalRequest(const pub::Controller::FreeTerminalRequestMessage& request);
        void OnSpaceEnter(const pub::Controller::SpaceEnterMessage& spaceEnter);
        void OnSpaceExit(const pub::Controller::SpaceExitMessage& spaceExit);
        void OnObjectDestroyed(ObjectDestroyedMessage& destroyed);
        void OnSystemExit(const pub::Controller::SystemExitMessage& systemExit);
        void OnSystemEnter(const pub::Controller::SystemEnterMessage& systemEnter);
        void OnTimerExpired(const pub::Controller::TimerExpired& timer);
        // A player who attacks a ship of his own formation leaves the formation.
        void RemoveAttackerFromFormation(
            const pub::Controller::DamageReputationMessage& reputation);
        // Merges duplicates in items, sets the counts from the worth of the players near the
        // ship, and gives each item a random health. With addPhantomLoot, an NPC ship also
        // drops the [PhantomLoot] of its rank.
        void PrepareLoot(CSystemInfo* system, unsigned int shipID, std::vector<EquipDesc>* items,
                         bool addPhantomLoot);
        // Sets the attitude of the solars of the system towards a player to his reputation with
        // their factions. Multiplayer only.
        void SyncSolarAttitudes(const pub::Controller::SpaceEnterMessage* spaceEnter);
        // Gives the formation, directives and guide of a destroyed leader to a new leader.
        // Without an NPC wingman the players leave the formation. True when there is a new
        // leader.
        bool PromoteFormationLeader(CContentNpcShip* ship);
        // An NPC ship: one of LARGE_SHIPS before any other, then the one with the highest rank.
        // Moves it to the front of ships, which must have an NPC ship.
        CContentShipBase* PickFormationLeader(std::list<CContentShipBase*>* ships);
    };

    // Retail: 0x06f68960
    void CSpaceSupport::SyncSolarAttitudes(const pub::Controller::SpaceEnterMessage* spaceEnter)
    {
        constexpr double ATTITUDE_TOLERANCE = 0.01;

        unsigned int shipID = 0;
        pub::Player::GetShip(spaceEnter->PlayerID, shipID);
        if (shipID == 0)
            return;

        const unsigned int MAX_SOLAR_OBJECTS = 1000;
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

    bool IsBetterLeader(const CContentShipBase* ship, const CContentShipBase* other)
    {
        const unsigned int largeShips = CreateID("LARGE_SHIPS");
        const bool isLarge = ship->IsInShipClass(largeShips);
        if (isLarge != other->IsInShipClass(largeShips))
            return isLarge;
        return other->GetReputationRank() < ship->GetReputationRank();
    }

    // Retail: 0x06f5e550
    CContentShipBase* CSpaceSupport::PickFormationLeader(std::list<CContentShipBase*>* ships)
    {
        std::list<CContentShipBase*>::iterator bestIt = ships->end();
        for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end(); ++it)
        {
            if ((*it)->IsNpcShip() && (bestIt == ships->end() || IsBetterLeader(*it, *bestIt)))
                bestIt = it;
        }

        CContentShipBase* best = *bestIt;
        ships->erase(bestIt);
        ships->push_front(best);
        return best;
    }

    // Retail: 0x06f5e680
    bool CSpaceSupport::PromoteFormationLeader(CContentNpcShip* ship)
    {
        if (ship == nullptr)
            return false;
        if (ship->IsFormationWingman())
            return false;

        std::vector<CContentShipBase*> members;
        std::list<CContentShipBase*> npcWingmen;
        std::list<CContentShipBase*> playerWingmen;
        CollectFormationMembers(&members, ship->GetFormationID());

        for (CContentShipBase* member : members)
        {
            if (!member->IsFormationWingman())
                continue;
            if (FindContentPlayerStateByShip(member->SpaceObjID) == nullptr)
                npcWingmen.push_back(member);
            else
                playerWingmen.push_back(member);
        }

        if (npcWingmen.empty())
        {
            for (CContentShipBase* playerWingman : playerWingmen)
            {
                CContentShipBase* wingman = playerWingman->GetSystem()->FindShip(playerWingman->SpaceObjID);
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
        const unsigned int controllerID = 0;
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

        const GcsEventType categories[] = {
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

    // Sorts the items by archetype.
    void MergeLootItems(std::vector<EquipDesc>* items)
    {
        Vc6Sort::Sort(items->data(), items->data() + items->size(),
                      [](const EquipDesc& a, const EquipDesc& b) { return a.ArchID < b.ArchID; });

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
    }

    // The record of the good of the item, else the default for commodities or equipment. Null
    // when there is neither.
    const FLootProps* FindLootPropsOfItem(unsigned int archID)
    {
        unsigned int goodID = 0;
        bool commodity = false;
        pub::TranslateArchToGood(archID, goodID);
        pub::IsCommodity(goodID, commodity);
        const FLootProps* props = FindLootProps(goodID);
        if (props == nullptr)
            props = commodity ? FindDefaultCommodityLootProps() : FindDefaultEquipmentLootProps();
        bool& reported = s_ReportedMissingDefaultLoot[commodity ? 0 : 1];
        if (props == nullptr && !reported)
        {
            reported = true;
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: lootprops.ini has no [mLootProps] %s; "
                    "loot without its own record is not dropped\n",
                    __FILE__, __LINE__, commodity ? "default_commodity" : "default_equipment");
        }
        return props;
    }

    // How many of count items drop when the players near the ship are worth worth.
    int DrawLootCount(const FLootProps& props, int count, int worth)
    {
        // No excess gives 0; a divisor of 0 keeps the count.
        const int excess = worth - props.MinWorth;
        int candidates = 0;
        if (excess > 0)
            candidates = props.WorthPerUnit != 0 ? (std::min)(excess / props.WorthPerUnit, count) : count;
        candidates = (std::min)({props.BonusCount + candidates, props.MaxCandidates, count});

        // The fraction is the chance of one more item.
        const float expected = (float)((double)candidates * (double)props.DropChance);
        int drops = (int)floor((double)expected);
        const float fraction = (float)((double)expected - floor((double)expected));
        if ((double)rand() * (double)(1.0f / 32768.0f) < (double)fraction)
            ++drops;
        return (std::min)(drops, props.MaxDrops);
    }

    void AddPhantomLootItems(int rank, std::vector<EquipDesc>* items)
    {
        std::vector<const PhantomLoot*> phantoms;
        CollectPhantomLoot(rank, &phantoms);
        for (const PhantomLoot* loot : phantoms)
        {
            if ((double)rand() * (double)(1.0f / 32768.0f) >= (double)loot->PercentChance)
                continue;
            EquipDesc desc;
            desc.SetArchID(loot->Nickname.ID);
            const int range = loot->NumToDropMax - loot->NumToDropMin + 1;
            desc.SetCount(rand() * range / 32768 + loot->NumToDropMin);
            items->push_back(desc);
        }
    }

    // Retail: 0x06f5cfa0
    void CSpaceSupport::PrepareLoot(CSystemInfo* system, unsigned int shipID,
                                    std::vector<EquipDesc>* items, bool addPhantomLoot)
    {
        constexpr double LOOT_HEALTH_MIN = 0.5;
        constexpr float LOOT_HEALTH_RANGE = 0.3f;

        MergeLootItems(items);
        if (system == nullptr)
            return;
        const CContentShipBase* ship = system->FindShip(shipID);
        if (ship == nullptr)
            return;

        std::vector<CContentPlayerState*> players;
        Vector position;
        ship->GetPosition(&position);
        system->FindPlayersNear(position, s_SpaceSupportLootRadius, &players);
        float worth = 0.0f;
        for (const CContentPlayerState* player : players)
            worth = (float)(player->GetWorth() + (double)worth);
        const int worthValue = (int)worth;

        for (EquipDesc& item : *items)
        {
            const FLootProps* props = FindLootPropsOfItem(item.ArchID);
            int newCount = 0;
            if (props != nullptr && worthValue >= props->MinWorth)
                newCount = DrawLootCount(*props, item.Count, worthValue);
            const float status = (float)(
                (double)rand() * (double)(1.0f / 32768.0f) *
                    (double)LOOT_HEALTH_RANGE +
                LOOT_HEALTH_MIN);
            item.SetStatus(status);
            item.SetCount(newCount);
        }

        if (!addPhantomLoot || !ship->IsNpcShip())
            return;
        if (s_PhantomLootExcludesNomads && ship->GetAffiliation() == NOMAD_GROUP_ID)
            return;
        AddPhantomLootItems(ship->GetReputationRank(), items);
    }

    std::list<DockQueueEntry>::iterator FindDockingShip(unsigned int shipID)
    {
        return FindDockQueueEntry(&g_DockingShips, shipID);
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

    // The messages that the radio chatter gets before CSpaceSupport acts on them. It gets
    // SYSTEM_LOADED and SYSTEM_UNLOADED afterwards.
    bool IsChatterMessage(pub::Controller::Message messageID)
    {
        using pub::Controller::Message;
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
            return true;
        default:
            return false;
        }
    }

    // Some messages go to the radio chatter and the NPC ship timers before the switch. After
    // it, every message goes to the guides of the guided ships.
    // Retail: 0x06f5d560
    void CSpaceSupport::HandleMessage(pub::Controller::Message messageID, const void* parms)
    {
        using pub::Controller::Message;

        if (IsChatterMessage(messageID))
            g_GcsHandlers.HandleMessage(messageID, parms);
        if (messageID == Message::COMM_COMPLETE || messageID == Message::OBJECT_DESTROYED ||
            messageID == Message::TIMER_EXPIRED)
            g_NpcShipEvents.HandleMessage(messageID, parms);

        switch (messageID)
        {
        case Message::COMM_COMPLETE:
            OnCommComplete(*static_cast<const pub::Controller::CommCompleteMessage*>(parms));
            break;
        case Message::OBJECT_DAMAGED:
            OnObjectDamaged(*static_cast<const ObjectDamagedMessage*>(parms));
            break;
        case Message::DOCK_CANCEL:
            CancelShipDocking(
                static_cast<const pub::Controller::DockCancelMessage*>(parms)->ShipID, true);
            break;
        case Message::DOCK_COMPLETE:
            OnDockComplete(*static_cast<const pub::Controller::DockCompleteMessage*>(parms));
            break;
        case Message::DOCK_REQUEST:
            OnDockRequest(*static_cast<const pub::Controller::DockRequestMessage*>(parms));
            break;
        case Message::EQUIP_DROP_LOOT:
            OnEquipDropLoot(*static_cast<EquipDropLootMessage*>(const_cast<void*>(parms)));
            break;
        case Message::TRADELANE_REQUEST:
            HandleTradelaneRequest(static_cast<const pub::Controller::TradelaneRequestMessage*>(parms));
            break;
        case Message::TRADELANE_RELEASE:
            HandleTradelaneRelease(static_cast<const pub::Controller::ShipRequestMessage*>(parms));
            break;
        case Message::FORMATION_REQUEST:
            OnFormationRequest(*static_cast<const pub::Controller::ShipRequestMessage*>(parms));
            break;
        case Message::FORMATION_LEAVE:
            OnFormationLeave(*static_cast<const pub::Controller::ShipRequestMessage*>(parms));
            break;
        case Message::HEARTBEAT:
            OnHeartbeat(*static_cast<const float*>(parms));
            break;
        case Message::SHIP_LEFT_SYSTEM:
            OnShipLeftSystem(*static_cast<const pub::Controller::ShipLeftSystemMessage*>(parms));
            break;
        case Message::DOCK_EVENT:
            OnDockEvent(*static_cast<const pub::Controller::DockEventMessage*>(parms));
            break;
        case Message::LAUNCH_COMPLETE:
            OnLaunchComplete(*static_cast<const pub::Controller::LaunchCompleteMessage*>(parms));
            break;
        case Message::PLAYER_MANEUVER:
            OnPlayerManeuver(*static_cast<const pub::Controller::PlayerManeuverMessage*>(parms));
            break;
        case Message::FREE_TERMINAL_REQUEST:
            OnFreeTerminalRequest(
                *static_cast<const pub::Controller::FreeTerminalRequestMessage*>(parms));
            break;
        case Message::SPACE_ENTER:
            OnSpaceEnter(*static_cast<const pub::Controller::SpaceEnterMessage*>(parms));
            break;
        case Message::SPACE_EXIT:
            OnSpaceExit(*static_cast<const pub::Controller::SpaceExitMessage*>(parms));
            break;
        case Message::OBJECT_DESTROYED:
            OnObjectDestroyed(*static_cast<ObjectDestroyedMessage*>(const_cast<void*>(parms)));
            break;
        case Message::SYSTEM_EXIT:
            OnSystemExit(*static_cast<const pub::Controller::SystemExitMessage*>(parms));
            break;
        case Message::SYSTEM_ENTER:
            OnSystemEnter(*static_cast<const pub::Controller::SystemEnterMessage*>(parms));
            break;
        case Message::SYSTEM_LOADED:
            FindSystemInfo(*static_cast<const unsigned int*>(parms))->LoadFull();
            break;
        case Message::SYSTEM_UNLOADED:
            FindSystemInfo(*static_cast<const unsigned int*>(parms))->UnloadFull();
            g_DockTerminalsApplied.clear();
            break;
        case Message::TIMER_EXPIRED:
            OnTimerExpired(*static_cast<const pub::Controller::TimerExpired*>(parms));
            break;
        case Message::DAMAGE_REPUTATION:
            RemoveAttackerFromFormation(
                *static_cast<const pub::Controller::DamageReputationMessage*>(parms));
            break;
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
        g_SpaceSupportGuidedShips.remove(nullptr);
    }

    void CSpaceSupport::OnCommComplete(const pub::Controller::CommCompleteMessage& done)
    {
        CSystemInfo* system = FindSystemInfo(done.SystemID);
        if (system != nullptr)
            system->SendPendingComms(done.LastTextID);
        g_GcsConversations.OnMessage(&done);
    }

    void CSpaceSupport::OnObjectDamaged(const ObjectDamagedMessage& damaged)
    {
        OnDamageReputation(&damaged);
        CSystemInfo* system = FindSystemInfo(damaged.SystemID);
        CContentShipBase* ship = system->FindShip(damaged.ObjID);
        if (ship != nullptr)
            ship->AddDamage(damaged.InflictorID, damaged.Damage);
    }

    void CSpaceSupport::OnDockComplete(const pub::Controller::DockCompleteMessage& docked)
    {
        const CSystemInfo* system = FindSystemInfo(docked.SystemID);
        if (system == nullptr)
            return;
        BreakFormationAtDock(system->GetSystemID(), docked.ShipID, true, false);
        SetDockEquipment(docked.ShipID, false, false, nullptr);
        std::list<DockQueueEntry>::iterator it = FindDockingShip(docked.ShipID);
        if (it == g_DockingShips.end())
            return;
        FinishDocking(&it);
        UpdateDockQueues();
    }

    // A new request replaces the one that the ship already has.
    void CSpaceSupport::OnDockRequest(const pub::Controller::DockRequestMessage& request)
    {
        std::list<DockQueueEntry>::iterator it = FindDockingShip(request.ShipID);
        if (it != g_DockingShips.end())
            FinishDocking(&it);
        HandleDockRequest(&request);
    }

    // Only a player's hit makes equipment drop.
    void CSpaceSupport::OnEquipDropLoot(EquipDropLootMessage& drop)
    {
        if (FindContentPlayerStateByShip(drop.InflictorID) == nullptr)
        {
            drop.Desc.SetCount(0);
            return;
        }
        std::vector<EquipDesc> items;
        items.insert(items.begin(), 1, drop.Desc);
        PrepareLoot(FindSystemInfo(drop.SystemID), drop.ObjID, &items, false);
        drop.Desc = items[0];
    }

    void CSpaceSupport::OnFormationRequest(const pub::Controller::ShipRequestMessage& request)
    {
        CSystemInfo* system = FindSystemInfo(request.SystemID);
        const FormationRtype result =
            HandleFormationRequest(request.ShipID, request.TargetID, system);
        if (result == FORMATION_RTYPE_OK)
        {
            const CContentShipBase* ship = system->FindShip(request.ShipID);
            ResetFormationState(ship);
            pub::SpaceObj::FormationResponse(request.ShipID, FORMATION_RTYPE_OK);
            FollowLeaderIntoDock(ship);
        }
        else
        {
            pub::SpaceObj::FormationResponse(request.ShipID, result);
        }
    }

    void CSpaceSupport::OnFormationLeave(const pub::Controller::ShipRequestMessage& request)
    {
        CSystemInfo* system = FindSystemInfo(request.SystemID);
        CContentShipBase* ship = system->FindShip(request.ShipID);
        // The ship can be gone already.
        if (ship != nullptr)
        {
            if (ship->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(ship, ship->GetFormationID());
                ship->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            ResetFormationState(ship);
        }
        if (!pub::SinglePlayer())
            return;
        CContentPlayerState* player = FindContentPlayerStateByShip(request.ShipID);
        if (player != nullptr && player->GetManeuverBehaviorID() == BEHAVIOR_FORMATION)
            player->SetManeuverBehaviorID(0);
    }

    // Lifetimes and reputation use the fixed interval, contacts and conversations the elapsed
    // time.
    void CSpaceSupport::OnHeartbeat(float elapsed)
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
        const std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (const auto& [playerID, player] : players)
        {
            CContentPlayerShip* ship = player->GetShipObject();
            if (ship != nullptr)
                ship->UpdateHostileContacts(elapsed);
        }
        g_GcsConversations.Update(elapsed);
    }

    void CSpaceSupport::OnShipLeftSystem(const pub::Controller::ShipLeftSystemMessage& left)
    {
        CSystemInfo* system = FindSystemInfo(left.SystemID);
        if (system == nullptr || system->FindSpaceObj(left.ShipID) == nullptr)
            return;
        pub::SpaceObj::Destroy(left.ShipID, DESTROY_VANISH);
    }

    void CSpaceSupport::OnDockEvent(const pub::Controller::DockEventMessage& dock)
    {
        if (dock.Land)
        {
            CancelShipDocking(dock.ShipID, false);
            return;
        }
        std::list<DockQueueEntry>::iterator it = FindDockingShip(dock.ShipID);
        if (it == g_DockingShips.end())
            return;
        it->FinishOnClear = true;
        MarkDockTerminal(it->DockTargetID, it->DockIndex, false);
        UpdateDockQueues();
    }

    void CSpaceSupport::OnLaunchComplete(const pub::Controller::LaunchCompleteMessage& launch)
    {
        std::list<DockQueueEntry>::iterator it = FindDockingShip(launch.ShipID);
        if (it != g_DockingShips.end())
            FinishDocking(&it);
    }

    void CSpaceSupport::OnPlayerManeuver(const pub::Controller::PlayerManeuverMessage& maneuver)
    {
        CContentPlayerState* player = FindContentPlayerState(maneuver.PlayerID);
        if (player == nullptr)
            return;
        player->SetManeuverBehaviorID(maneuver.BehaviorID);
        player->SetManeuverTargetID(maneuver.TargetID);
    }

    // In single player only the first terminal is tried.
    void CSpaceSupport::OnFreeTerminalRequest(
        const pub::Controller::FreeTerminalRequestMessage& request)
    {
        unsigned int shipArchID;
        pub::Player::GetShipID(request.PlayerID, shipArchID);
        std::vector<unsigned int> classIDs;
        if (!GetShipMissionProperties(shipArchID, &classIDs))
            return;
        int dockIndex = pub::SinglePlayer() ? 0 : -1;
        int response = ChooseDockTerminal(classIDs, request.DockTargetID, nullptr, &dockIndex);
        // Terminal 0 is a berth at most stations. With [Docking] players_use_moors a ship that it
        // does not fit gets any terminal that does, as in multiplayer.
        if (g_PlayersUseMoors && pub::SinglePlayer() &&
            response == DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL)
        {
            dockIndex = -1;
            response = ChooseDockTerminal(classIDs, request.DockTargetID, nullptr, &dockIndex);
        }
        if (response == DOCK_HOST_RESPONSE_PROCEED)
            pub::ReportFreeTerminal(dockIndex);
    }

    // The launch terminal stays occupied until the ship has left it.
    void CSpaceSupport::OnSpaceEnter(const pub::Controller::SpaceEnterMessage& spaceEnter)
    {
        if (!pub::SinglePlayer())
            SyncSolarAttitudes(&spaceEnter);
        unsigned int targetType;
        if (pub::SpaceObj::GetType(spaceEnter.LaunchObjID, targetType) != 0)
            return;
        if ((targetType & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING |
                           OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL |
                           OBJ_MINING)) == 0)
            return;
        unsigned int shipID = 0;
        pub::Player::GetShip(spaceEnter.PlayerID, shipID);
        DockQueueEntry entry(spaceEnter.SystemID, shipID, spaceEnter.LaunchObjID,
                             spaceEnter.LaunchIndex);
        entry.FinishOnClear = true;
        g_DockingShips.push_back(entry);
        if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
        {
            // For all dock targets.
            static_cast<CGcsDockHailHandler*>(GetGcsHandler(GCS_HANDLER_DOCK_HAIL))
                ->SuppressHail(entry.ShipID, nullptr,
                               CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
        }
        CGcsLaunchEvent event;
        event.System = FindSystemInfo(spaceEnter.SystemID);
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
    void CSpaceSupport::OnSpaceExit(const pub::Controller::SpaceExitMessage& spaceExit)
    {
        if (!IsSetID(spaceExit.SystemID) || !IsContentSystemOccupied(spaceExit.SystemID))
            g_DockLaunchQueues.clear();
        CSystemInfo* system = FindSystemInfo(spaceExit.SystemID);
        if (system != nullptr)
            system->OnPlayerChanged();
    }

    // Empties the launch queues like OnSpaceExit.
    void CSpaceSupport::OnSystemExit(const pub::Controller::SystemExitMessage& systemExit)
    {
        if (!IsSetID(systemExit.SystemID) ||
            !IsContentSystemOccupied(systemExit.SystemID))
            g_DockLaunchQueues.clear();
        CSystemInfo* system = FindSystemInfo(systemExit.SystemID);
        if (system == nullptr)
            return;
        CContentPlayerState* player = FindContentPlayerState(systemExit.PlayerID);
        if (player->GetShipObject() != nullptr)
        {
            // The ship keeps its docking entry when it stays in the system.
            std::list<DockQueueEntry>::iterator it =
                FindDockingShip(player->GetShipObject()->SpaceObjID);
            if (it != g_DockingShips.end() && it->SystemID != systemExit.ToSystemID)
                FinishDocking(&it);
        }
        system->RemovePlayer(player);
    }

    void CSpaceSupport::OnSystemEnter(const pub::Controller::SystemEnterMessage& systemEnter)
    {
        CSystemInfo* system = FindSystemInfo(systemEnter.SystemID);
        if (system != nullptr)
        {
            CContentPlayerState* player = FindContentPlayerState(systemEnter.PlayerID);
            system->AddPlayer(player);
            if (player->GetShipObject() != nullptr)
            {
                player->GetShipObject()->ClearScanTarget();
                player->GetShipObject()->ResetHostileState();
            }
        }
        // The airlock stays occupied until the ship has left it.
        if (systemEnter.ArrivalObjID == 0)
            return;
        unsigned int arrivalType;
        if (pub::SpaceObj::GetType(systemEnter.ArrivalObjID, arrivalType) != 0 ||
            (arrivalType & OBJ_AIRLOCK_GATE) == 0)
            return;
        unsigned int shipID = 0;
        pub::Player::GetShip(systemEnter.PlayerID, shipID);
        DockQueueEntry entry(systemEnter.SystemID, shipID, systemEnter.ArrivalObjID, 0);
        entry.FinishOnClear = true;
        g_DockingShips.push_back(entry);
    }

    void CSpaceSupport::OnTimerExpired(const pub::Controller::TimerExpired& timer)
    {
        if (timer.TimerID == s_SpaceSupportMusicTimerID)
        {
            pub::Audio::CancelMusic(timer.UserData);
            return;
        }
        HandleFactionNameTimer(&timer);
        g_MessageRouter->OnTimerExpired(&timer);
    }

    void CSpaceSupport::RemoveAttackerFromFormation(
        const pub::Controller::DamageReputationMessage& reputation)
    {
        CSystemInfo* system = FindSystemInfo(reputation.SystemID);
        if (system == nullptr || !reputation.Provoked)
            return;
        CContentShipBase* attacker = system->FindShip(reputation.AttackerID);
        const CContentShipBase* victim = system->FindShip(reputation.VictimID);
        if (attacker == nullptr || victim == nullptr)
            return;
        if (FindContentPlayerStateByShip(reputation.AttackerID) == nullptr)
            return;
        if (attacker->GetFormationID() == victim->GetFormationID())
            RemoveFromFormation(attacker);
    }

    // Loot, reputation and the new leader need the ship, so its records are removed last.
    void CSpaceSupport::OnObjectDestroyed(ObjectDestroyedMessage& destroyed)
    {
        unsigned int objectID = destroyed.ObjID;

        const std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (const auto& [playerID, player] : players)
        {
            if (player->GetManeuverTargetID() == objectID)
                player->SetManeuverTargetID(0);
        }

        CSystemInfo* system = FindSystemInfo(destroyed.SystemID);
        CContentShipBase* ship = nullptr;
        if (system != nullptr)
            ship = system->FindShip(objectID);
        if (ship != nullptr)
        {
            if (ship->IsInTradeLane())
            {
                unsigned int entryRing = 0;
                unsigned int endRing = 0;
                ship->GetTradeLaneRings(&entryRing, &endRing);
                system->RemoveTradeLaneShip(objectID, entryRing);
            }

            CContentNpcShip* npcShip = nullptr;
            bool guideKept = false;
            if (ship->IsNpcShip())
                npcShip = static_cast<CContentNpcShip*>(ship);

            if (destroyed.Kind == DESTROY_FUSE)
            {
                unsigned int topPlayer = 0;
                unsigned int topAny = 0;
                ship->GetTopDamagers(&topPlayer, &topAny);
                if (topPlayer != 0 && topPlayer == topAny)
                {
                    PrepareLoot(system, ship->SpaceObjID, &destroyed.DroppedEquip, true);
                }
                else
                {
                    // A ship drops loot only when a player did the most damage.
                    destroyed.DroppedEquip.clear();
                }
                ApplyKillReputation(ship, topPlayer != 0 ? topPlayer : destroyed.KillerID);
                if (npcShip != nullptr)
                    guideKept = PromoteFormationLeader(npcShip);
                CContentPlayerState* killer = FindContentPlayerStateByShip(destroyed.KillerID);
                if (killer != nullptr)
                    killer->CountShipTypeKilled(ship->GetShipArchID());
            }

            // A guide that was not given to a new leader loses its ship.
            if (npcShip != nullptr && !guideKept && npcShip->GetGuide() != nullptr)
                npcShip->GetGuide()->SetShip(nullptr);
        }

        if (destroyed.OwnerPlayer != 0 && destroyed.Kind == DESTROY_FUSE)
        {
            pub::Audio::Tryptich track;
            track.SpaceMusic = 0;
            track.DangerMusic = 0;
            track.BattleMusic = 0;
            track.OverrideMusic = pub::GetNicknameID("music_death");
            track.PlayOnce = true;
            const float fade = -1.0f;
            track.FadeBits = BitCast<unsigned int>(fade);
            pub::Audio::SetMusic(destroyed.OwnerPlayer, track);
        }

        g_DockLaunchQueues.erase(objectID);
        RemoveContentNpcGateLock(objectID);
        const unsigned int allPlayers = 0;
        UnregisterContentGateLock(allPlayers, objectID);
        if (system != nullptr)
        {
            system->RemoveSpaceObj(objectID, true);
            system->RemoveMissionObject(objectID);
        }
        CancelShipDocking(objectID, false);
        EraseFirstTerminalOf(&g_DockTerminals, objectID);
        EraseFirstTerminalOf(&g_DockTerminalsApplied, objectID);
    }
} // namespace

// Retail: 0x06f616e0
bool __cdecl TestExclusionSpheres(const Vector& position,
                                  const std::vector<SpacePopExclusionSphere>* spheres,
                                  bool all, bool insideFlag)
{
    if (spheres == nullptr)
        return true;

    int inside = 0;
    int outside = 0;
    for (const SpacePopExclusionSphere& sphere : *spheres)
    {
        double dx = (double)position.x - sphere.x;
        double dy = (double)position.y - sphere.y;
        double dz = (double)position.z - sphere.z;
        double square = dz * dz + dy * dy + dx * dx;
        double distance = FastLength(square);
        if (s_ExclusionSpheresActive && distance < sphere.Radius)
            ++inside;
        else
            ++outside;
    }

    int count = (int)spheres->size();
    if (all)
        return insideFlag ? inside == count : outside == count;
    return insideFlag ? inside > 0 : outside > 0;
}

// Without a path legs gets one direct flight.
// Retail: 0x06f5e910
bool __cdecl BuildBestPathLegs(CSystemInfo* system, const Vector& from, const Vector& to,
                               std::list<NNPathLeg>* legs, float range)
{
    const bool path = BuildNNPath(system, from, to, legs, range);
    if (path)
        return path;

    legs->clear();

    NNPathLeg leg;
    leg.Kind = NN_PATH_LEG_FLIGHT;
    leg.PointA = from;
    leg.PointB = to;
    leg.ObjectA = 0;
    leg.ObjectB = 0;
    legs->push_back(leg);
    return path;
}

IDLL* CreateSpaceSupport(const char* /*Name*/, unsigned int controllerID, const void* /*Parms*/)
{
    return new (std::nothrow) CSpaceSupport(controllerID);
}
