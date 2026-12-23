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

// No formation.
unsigned int const NO_FORMATION_ID = 0xffffffff;
// No place in a formation.
unsigned int const NO_FORMATION_SLOT = 0xffffffff;

struct ContentShipParams : public ContentSpaceObjParams
{
    Formation* FormationArch = nullptr;
    unsigned int FormationSlot = NO_FORMATION_SLOT;
    unsigned int FormationID = NO_FORMATION_ID;
    std::vector<unsigned int> ClassIDs;
    // The directives the ship starts with.
    MissionDirectiveList Directives;
    unsigned int ControllerID = 0;
    int Priority = 0;
    unsigned int ShipArchID = 0;

    ContentShipParams() = default;
    ContentShipParams(ContentShipParams const& other) = default;
    ContentShipParams& operator=(ContentShipParams const&) = delete;
    ~ContentShipParams() = default;
};

class CContentShipBase : public CContentSpaceObj, public pub::AI::CDirectiveCallback
{
public:
    explicit CContentShipBase(ContentShipParams const* params);
    ~CContentShipBase() override;

    // True only for a CContentNpcShip.
    virtual bool IsNpcShip();
    virtual bool IsInCombat();
    virtual CObjListDirective** GetActiveDirectiveSlot();
    virtual void ReleaseActiveDirective();

    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // Rounded towards zero.
    int GetReputationRank() const;
    unsigned int GetCargoHoldSize() const;
    unsigned int GetCargoSpaceOccupied() const;
    void AddDamage(unsigned int const* attackerID, float amount);
    void GetTopDamagers(unsigned int* outTopPlayer, unsigned int* outTopAny) const;
    bool HasClassID(unsigned int const* classID) const;
    // True when the ship has a class of the ship class.
    bool IsInShipClass(unsigned int const* shipClassID) const;
    CContentShipBase* GetFormationLeader();
    void SetFormation(unsigned int formationID, unsigned int formationSlot,
                      Formation* formation);
    // The rings where the ship enters the lane and where the lane ends in its direction.
    void SetTradeLaneRings(unsigned int const* entryRing, unsigned int const* endRing);
    bool IsInTradeLane() const;
    void GetTradeLaneRings(unsigned int* entryRing, unsigned int* endRing) const;
    void CancelDirectives();
    void AddDirective(CObjListDirective* directive);
    void SetDirectives(std::list<CObjListDirective*> const* newList, int priority);
    void AdvanceDirective();
    void RestartDirectives();
    // The two ships share the directives. A first Dock directive gets the docking target of this
    // ship.
    void FollowDirectivesOf(CContentShipBase* leader);
    // The caller must release each directive.
    std::list<CObjListDirective*> CopyDirectives() const;
    bool HasNoDirectives() const;
    bool SubmitDirective(pub::AI::CBaseOp* op);
    int GetPriority() const;
    void SetPriority(int const* priority);

    bool IsScanTarget() const { return m_ScanTarget; }
    void MarkScanTarget() { m_ScanTarget = true; }
    void ClearScanTarget() { m_ScanTarget = false; }
    std::vector<unsigned int> const& GetClassIDs() const { return m_ClassIDs; }
    unsigned int GetShipArchID() const { return m_ShipArchID; }
    unsigned int GetFormationSlot() const { return m_FormationSlot; }
    Formation* GetFormation() const { return m_Formation; }
    unsigned int GetFormationID() const { return m_FormationID; }
    // In a formation, and not its leader.
    bool IsFormationWingman() const { return m_FormationSlot != 0 && m_FormationID != NO_FORMATION_ID; }
    MissionDirectiveList const& GetDirectives() const { return m_Directives; }
    unsigned int GetControllerID() const { return m_ControllerID; }

protected:
    // NPC ship: the AI reports a fight. Player ship: hostile objects are near.
    bool m_InCombat = false;

private:
    // A patrol has chosen the ship for a cargo scan.
    bool m_ScanTarget = false;
    unsigned int m_TradeLaneEntryRing = 0;
    unsigned int m_TradeLaneEndRing = 0;
    std::vector<unsigned int> m_ClassIDs;
    unsigned int m_ShipArchID;
    std::vector<std::pair<unsigned int, float>> m_Damage;
    // 0 for the leader.
    unsigned int m_FormationSlot;
    Formation* m_Formation;
    // Ships with the same id fly together.
    unsigned int m_FormationID;
    // Holds a reference to each directive.
    MissionDirectiveList m_Directives;
    std::list<CObjListDirective*>::iterator m_CurrentDirective;
    int m_Priority;

protected:
    CObjListDirective* m_ActiveDirective = nullptr;

private:
    // The mission or population controller that owns the ship.
    unsigned int m_ControllerID;
};
