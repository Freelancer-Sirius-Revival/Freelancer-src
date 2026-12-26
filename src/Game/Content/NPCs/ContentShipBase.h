// The base class of NPC ships and player ships: runs a list of directives (ObjListDirective.h)
// one after the other.
//
// Retail: Content.dll.

#pragma once

#include "ContentSpaceObj.h"
#include "Missions/ObjListDirective.h"
#include "Common/PubAI.h"

#include <list>
#include <utility>
#include <vector>

struct Formation;

// No place in a formation.
const unsigned int NO_FORMATION_SLOT = 0xffffffff;

struct ContentShipParams : public ContentSpaceObjParams
{
    Formation* FormationArch = nullptr;
    unsigned int FormationSlot = NO_FORMATION_SLOT;
    ShipFormationID FormationID = NO_FORMATION_ID;
    std::vector<unsigned int> ClassIDs;
    // The directives the ship starts with.
    MissionDirectiveList Directives;
    ContentControllerID ControllerID = NO_CONTROLLER_ID;
    int Priority = 0;
    GameArchetypeID ShipArchID = NO_ARCHETYPE_ID;

    ContentShipParams() = default;
    ContentShipParams(const ContentShipParams& other) = default;
    ContentShipParams& operator=(const ContentShipParams&) = delete;
    ~ContentShipParams() = default;
};

class CContentShipBase : public CContentSpaceObj, public pub::AI::CDirectiveCallback
{
public:
    explicit CContentShipBase(const ContentShipParams* params);
    ~CContentShipBase() override;

    // True only for a CContentNpcShip.
    virtual bool IsNpcShip() const;
    virtual bool IsInCombat() const;
    // The directive that was started last, or the one to the last flee destination. Can be null.
    virtual CObjListDirective* GetActiveDirective() const;

    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // Rounded towards zero.
    int GetReputationRank() const;
    unsigned int GetCargoHoldSize() const;
    unsigned int GetCargoSpaceOccupied() const;
    void AddDamage(WorldObjectID attackerID, float amount);
    void GetTopDamagers(WorldObjectID* outTopPlayer, WorldObjectID* outTopAny) const;
    bool HasClassID(unsigned int classID) const;
    // True when the ship has a class of the ship class.
    bool IsInShipClass(unsigned int shipClassID) const;
    CContentShipBase* GetFormationLeader();
    void SetFormation(ShipFormationID formationID, unsigned int formationSlot,
                      Formation* formation);
    // The rings where the ship enters the lane and where the lane ends in its direction.
    void SetTradeLaneRings(WorldObjectID entryRing, WorldObjectID endRing);
    bool IsInTradeLane() const;
    void GetTradeLaneRings(WorldObjectID* entryRing, WorldObjectID* endRing) const;
    void CancelDirectives();
    void AddDirective(CObjListDirective* directive);
    void SetDirectives(const MissionDirectiveList* newList, int priority);
    void AdvanceDirective();
    void RestartDirectives();
    // The two ships share the directives. A first Dock directive gets the docking target of this
    // ship.
    void FollowDirectivesOf(const CContentShipBase* leader);
    bool HasNoDirectives() const;
    bool SubmitDirective(pub::AI::CBaseOp* op);
    int GetPriority() const;
    void SetPriority(int priority);

    bool IsScanTarget() const { return m_ScanTarget; }
    void MarkScanTarget() { m_ScanTarget = true; }
    void ClearScanTarget() { m_ScanTarget = false; }
    const std::vector<unsigned int>& GetClassIDs() const { return m_ClassIDs; }
    GameArchetypeID GetShipArchID() const { return m_ShipArchID; }
    unsigned int GetFormationSlot() const { return m_FormationSlot; }
    Formation* GetFormation() const { return m_Formation; }
    ShipFormationID GetFormationID() const { return m_FormationID; }
    // In a formation, and not its leader.
    bool IsFormationWingman() const { return m_FormationSlot != 0 && m_FormationID != NO_FORMATION_ID; }
    const MissionDirectiveList& GetDirectives() const { return m_Directives; }
    ContentControllerID GetControllerID() const { return m_ControllerID; }

protected:
    // NPC ship: the AI reports a fight. Player ship: hostile objects are near.
    bool m_InCombat = false;

    // Ends what the AI does. The list of directives stays.
    void SubmitCancelOp();

private:
    // A patrol has chosen the ship for a cargo scan.
    bool m_ScanTarget = false;
    WorldObjectID m_TradeLaneEntryRing = NO_OBJECT_ID;
    WorldObjectID m_TradeLaneEndRing = NO_OBJECT_ID;
    std::vector<unsigned int> m_ClassIDs;
    GameArchetypeID m_ShipArchID;
    std::vector<std::pair<WorldObjectID, float>> m_Damage;
    // 0 for the leader.
    unsigned int m_FormationSlot;
    Formation* m_Formation;
    // Ships with the same id fly together.
    ShipFormationID m_FormationID;
    MissionDirectiveList m_Directives;
    MissionDirectiveList::iterator m_CurrentDirective;
    int m_Priority;

protected:
    RefHandle<CObjListDirective> m_ActiveDirective;

private:
    // The mission or population controller that owns the ship.
    ContentControllerID m_ControllerID;
};
