// TargetManager chooses what an AI ship attacks.
//
// Retail: Common.dll, class TargetManager.

#pragma once

#include "Exports.h"
#include "IObjInspect.h"

#include <cstddef>
#include <vector>

class SystemManager;

struct AITarget;
class PathfindManager;

class TargetManager
{
public:
    // False without a ship.
    bool Attach(SystemManager* newOwner);

    // dt is in seconds. After a fight has moved too far away, the ship looks for no new target for
    // 10 seconds.
    void UpdateCommitTimer(float dt);

    IObjRW* GetTarget() const;

    // False if target is the current target or there is no ship.
    bool RetargetOwner(IObjRW* target, unsigned short subTarget);

    // SUBOBJ_ID_NONE for none.
    unsigned short GetSubTarget() const;

    // newState is an AttackState. A change is reported to the content callback.
    // ATTACK_STATE_ENGAGED also stores the place of the fight.
    void SetAttackState(int newState);

    void UpdateAttackTargetOverride();

    // The first two of outLevels are from 0 to 3, the third is 1 in a nebula. Returns 0 in a zone
    // with damage, else 1.
    int QueryZonePropertyLevels(IObjInspect const* probeSrc, int* outLevels);

    // Chooses by the attack preferences, null if none fits. outWeaponFlags gets the weapons for it.
    AITarget* SelectAttackCandidate(AITarget** candidates, int candidateCount,
                                     IObjRW const* stickyTarget, int* outWeaponFlags);

    // 0 to 1.
    double GetHostilePowerRatio();

    pub::AI::ScanResponse GetScanResponse();

    bool MatchesAttackOrder(AITarget* candidate);

    // Up to 8. False if the list is full or has it already.
    COMMON_API bool SubmitForcedTarget(WorldObjectID targetID);  // retail: submit_forced_target
    // False if the list does not have it.
    COMMON_API bool RemoveForcedTarget(WorldObjectID targetID);  // retail: remove_forced_target
    // For all ships together.
    // retail: set_player_enemy_clamp
    COMMON_API void SetPlayerEnemyClamp(int minClamp, int maxClamp);

    enum { MAX_FORCED_TARGETS = 8 };

    enum AttackState
    {
        ATTACK_STATE_ENGAGED = 0,
        ATTACK_STATE_NO_ENGAGE = 1,    // too many enemies
        ATTACK_STATE_COMBAT_OVER = 2,
    };

public:
    int GetAttackState() const { return m_AttackState; }
    float GetAggressionRatio() const { return m_AggressionRatio; }
    int GetAttackWeaponFlags() const { return m_AttackWeaponFlags; }

private:
    struct CandidateScan
    {
        Vector const& SelfPos;
        IObjRW* Leader;           // null without a leader
        PathfindManager* Probe;
        float HostileThreshold;   // -1 to 1
        bool UseZoneTier;
    };

    // The steps of UpdateAttackTargetOverride, in this order. True if the fight has moved too far
    // away.
    bool EndCombatOnDrift(Vector const& selfPos);
    // See Personality::JobStruct::FieldTargetingMode.
    bool IsInTargetableZoneTier(IObjInspect const* object);
    // Returns the attitude up to which a ship is a target.
    float HostileAttitudeLimit(std::vector<AITarget>& targets, Vector const& selfPos);
    bool IsAggressionAboveThreshold();
    // Up to 16.
    int GatherAttackCandidates(std::vector<AITarget>& targets, CandidateScan const& scan,
                               AITarget** slots);
    bool IsAttackCandidate(AITarget* candidate, CandidateScan const& scan, bool skipContainmentTest);
    void EngageTarget(IObjInspect* selectedIface, int weaponFlags, bool followLeader,
                      IObjRW* leaderTarget);
    void FollowLeaderTarget(IObjRW* leaderTarget);
    // Except players.
    void ShareTargetWithFollowers(IObjInspect* selectedIface);

    SystemManager* m_Owner = nullptr;
    int m_AttackState = ATTACK_STATE_ENGAGED;   // an AttackState
    float m_AggressionRatio = 0.0f;
    int m_NumForcedTargets = 0;
    WorldObjectID m_ForcedTargets[MAX_FORCED_TARGETS] = {};
    Vector m_AnchorPosition{0.0f, 0.0f, 0.0f};  // where the fight has started
    bool m_Committed = false;
    float m_CommitTimer = 0.0f;                 // in seconds
    int m_AttackWeaponFlags = 0;
};
