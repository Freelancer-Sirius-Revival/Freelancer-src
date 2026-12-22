// How an AI ship chooses its target.
//
// Declared in TargetManager.h.
//
// Retail: Common.dll, class TargetManager.

#include "Common/IObjInspectImpl.h"
#include "Common/Geometry.h"
#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "AITargetList.h"
#include "Common/PathfindManager.h"
#include "Common/Object.h"
#include "Common/IObjDB.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"

#include <cstdlib>
#include <cstring>

// Constants local to this file.
namespace
{
    constexpr int DEFAULT_PLAYER_ENEMY_CLAMP_MIN = 2;
    constexpr int DEFAULT_PLAYER_ENEMY_CLAMP_MAX = 2;
    // In seconds. After a fight that has drifted too far the ship waits this long for a new target.
    constexpr double DRIFT_COMMIT_TIME = 10.0;
    constexpr float MAX_HOSTILE_ATTITUDE = -1.0f;
    constexpr float FRIENDLY_ATTITUDE = 0.6f;
    constexpr double MIN_TOTAL_TOUGHNESS = 0.01;
    constexpr int NO_CANDIDATE_INDEX = -1;
} // namespace

// Helpers local to this file.
namespace
{
    // The first tier that is at least as high in all three values, or 3.
    // Retail: 0x062ee240
    int ClassifyZoneLevelTier(int const* severity)
    {
        static int const TIERS[3][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 2, 1, 1 } };

        for (int tier = 0; tier < 3; ++tier)
        {
            bool dominates = true;
            for (int i = 0; i < 3; ++i)
            {
                if (TIERS[tier][i] < severity[i])
                {
                    dominates = false;
                }
            }
            if (dominates)
            {
                return tier;
            }
        }
        return 3;
    }
} // namespace

// The zones within ZONE_PROBE_RADIUS. outLevels gets two levels from 0 to 3, and 1 for a nebula.
// Returns 0 in a zone with damage.
// Retail: 0x062ed670
int CTargetManager::QueryZonePropertyLevels(IObjInspect const* probeSrc, int* outLevels)
{
    Vector const& pos = probeSrc->GetPosition();

    Universe::ISystem const* const system = m_Owner->ObjectDB->GetZoneDB();

    Geometry::Sphere probe;
    probe.center = pos;
    probe.radius = ZONE_PROBE_RADIUS;

    unsigned const mask = system->GetSphereProperties(&probe);

    if ((mask & Universe::ZONE_PROP_DAMAGE) != 0)
    {
        return 0;
    }

    outLevels[0] = 0;
    outLevels[1] = 0;
    outLevels[2] = 0;
    if (mask & 1) outLevels[0] = 1;
    if (mask & 2) outLevels[0] = 2;
    if (mask & 4) outLevels[0] = 3;
    if (mask & 8) outLevels[1] = 1;
    if (mask & 0x10) outLevels[1] = 2;
    if (mask & 0x20) outLevels[1] = 3;
    if (mask & Universe::ZONE_PROP_NEBULA) outLevels[2] = 1;
    return 1;
}

// Tells the content about the change. m_AnchorPosition is where the fight began.
// Retail: 0x062ee280
void CTargetManager::SetAttackState(int newState)
{
    if (m_AttackState == newState)
    {
        return;
    }

    SystemManager* const sys = m_Owner;
    m_AttackState = newState;
    pub::AI::CContentCallback* const listener = sys->Owner->GetContentCbPtr();

    switch (newState)
    {
    case ATTACK_STATE_ENGAGED:
    {
        if (listener != nullptr)
        {
            unsigned int targetID = 0;
            IObjRW* target = nullptr;
            sys->OwnerObject()->GetTarget(target);
            if (target != nullptr)
            {
                targetID = target->GetID();
            }

            unsigned int const ownerID = sys->OwnerObject()->GetID();
            listener->CombatStateNotification(pub::AI::CContentCallback::CSN_ENGAGE, ownerID, targetID);
        }

        Transform const& xform = sys->SelfTarget.Iface->GetTransform();
        m_AnchorPosition = xform.translation;
        break;
    }
    case ATTACK_STATE_NO_ENGAGE:
        if (listener != nullptr)
        {
            unsigned int const ownerID = sys->OwnerObject()->GetID();
            listener->CombatStateNotification(pub::AI::CContentCallback::CSN_NO_ENGAGE, ownerID, 0);
        }
        break;
    case ATTACK_STATE_COMBAT_OVER:
        if (listener != nullptr)
        {
            unsigned int const ownerID = sys->OwnerObject()->GetID();
            listener->CombatStateNotification(pub::AI::CContentCallback::CSN_COMBAT_OVER, ownerID, 0);
        }
        break;
    default:
        break;
    }
}

namespace
{
    constexpr float TARGET_SCAN_RANGE = 5000.0f;

    int s_TargetManagerEnemyClampMin = DEFAULT_PLAYER_ENEMY_CLAMP_MIN;
    int s_TargetManagerEnemyClampMax = DEFAULT_PLAYER_ENEMY_CLAMP_MAX;
    bool s_PlayerEnemyClamp = true;
    bool s_PlayerMatchesAsFighterFreighter = true;
    bool s_FixNpcAttackCandidateCheck = false;

    // In metres, then two thirds and one third of it.
    float s_TargetScanRange = TARGET_SCAN_RANGE;
    double s_TargetScanRangeTwoThirds = (double)TARGET_SCAN_RANGE * 0.66666666666666663;
    double s_TargetScanRangeOneThird = (double)TARGET_SCAN_RANGE * 0.33333333333333331;

    void UpdateTargetScanRangeParts()
    {
        s_TargetScanRangeTwoThirds = (double)s_TargetScanRange * 0.66666666666666663;
        s_TargetScanRangeOneThird = (double)s_TargetScanRange * 0.33333333333333331;
    }

    const DecompExtended::Key NPC_TARGET_KEYS[] = {
        DecompExtended::Float("NPC", "target_scan_range", &s_TargetScanRange, TARGET_SCAN_RANGE,
                            DecompExtended::SIDE_SERVER, "m",
                            "Radius within which an NPC looks for hostile ships to attack; "
                            "attack_preference ranges apply only to ships inside it. A pilot's "
                            "range threshold uses two thirds or one third of it.")
            .AtLeast(0.0),
        DecompExtended::Int("NPC", "player_enemy_clamp_min", &s_TargetManagerEnemyClampMin,
                          DEFAULT_PLAYER_ENEMY_CLAMP_MIN,
                          DecompExtended::SIDE_SERVER, "ships",
                          "An NPC attacks a player outright when fewer than this many enemies "
                          "target him. Act_PlayerEnemyClamp of a mission replaces the value for "
                          "the rest of the session.")
            .AtLeast(0.0),
        DecompExtended::Int("NPC", "player_enemy_clamp_max", &s_TargetManagerEnemyClampMax,
                          DEFAULT_PLAYER_ENEMY_CLAMP_MAX,
                          DecompExtended::SIDE_SERVER, "ships",
                          "An NPC passes over a player that more than this many enemies target "
                          "while it has other candidates. Act_PlayerEnemyClamp of a mission "
                          "replaces the value for the rest of the session.")
            .AtLeast(0.0),
        DecompExtended::Bool("NPC", "player_enemy_clamp", &s_PlayerEnemyClamp, true,
                           DecompExtended::SIDE_SERVER,
                           "NPCs apply player_enemy_clamp_min and player_enemy_clamp_max when "
                           "they choose a player to attack; false picks among the candidates "
                           "at random."),
        DecompExtended::Bool("NPC", "player_matches_as_fighter_freighter",
                           &s_PlayerMatchesAsFighterFreighter, true, DecompExtended::SIDE_SERVER,
                           "A player's ship matches an NPC's attack_preference entries as a "
                           "fighter or freighter whatever it is; false matches it by its own "
                           "ship type."),
        DecompExtended::Bool("Fixes", "npc_attack_candidate_check", &s_FixNpcAttackCandidateCheck,
                             false, DecompExtended::SIDE_SERVER,
                             "When an NPC passes over a player that more than "
                             "player_enemy_clamp_max enemies target, the original does not "
                             "examine the next candidate, so that player escapes both clamp "
                             "limits. On, he is examined: in multiplayer with several players, "
                             "attackers spread a little more evenly between them."),
    };

    DecompExtended::Registration s_NpcTargetKeysRegistration(NPC_TARGET_KEYS,
                                                            UpdateTargetScanRangeParts);
} // namespace

// Retail: 0x062ee5e0
void CTargetManager::SetPlayerEnemyClamp(int minClamp, int maxClamp)
{
    // Applies to all ships.
    s_TargetManagerEnemyClampMin = minClamp;
    s_TargetManagerEnemyClampMax = maxClamp;
}

// Retail: 0x062eec10
bool CTargetManager::SubmitForcedTarget(unsigned int targetID)
{
    int const count = m_NumForcedTargets;
    if (count >= MAX_FORCED_TARGETS)
        return false;
    for (int index = 0; index < count; ++index)
    {
        if (m_ForcedTargets[index] == targetID)
            return false;
    }
    m_ForcedTargets[count] = targetID;
    ++m_NumForcedTargets;
    return true;
}

// Retail: 0x062eec50
bool CTargetManager::RemoveForcedTarget(unsigned int targetID)
{
    int const count = m_NumForcedTargets;
    int index = 0;
    for (; index < count; ++index)
    {
        if (m_ForcedTargets[index] == targetID)
            break;
    }
    if (index >= count)
        return false;
    for (int move = index; move < m_NumForcedTargets - 1; ++move)
        m_ForcedTargets[move] = m_ForcedTargets[move + 1];
    --m_NumForcedTargets;
    return true;
}

// Retail: 0x062ed620
bool CTargetManager::Attach(SystemManager* newOwner)
{
    if (newOwner == nullptr)
        return false;
    CWatchable const* const watched = newOwner->Watcher.Target();
    if (watched == nullptr)
        return false;
    if (ObjRwFromWatchable(watched) == nullptr)
        return false;
    m_Owner = newOwner;
    m_AttackState = ATTACK_STATE_COMBAT_OVER;
    m_NumForcedTargets = 0;
    m_AggressionRatio = 0.5f;
    m_AnchorPosition.z = 0.0f;
    m_AnchorPosition.y = 0.0f;
    m_AnchorPosition.x = 0.0f;
    m_CommitTimer = 0.0f;
    m_Committed = false;
    return true;
}

// Ends the wait after a fight that has drifted too far.
// Retail: 0x062ed740
void CTargetManager::UpdateCommitTimer(float dt)
{
    if (!m_Committed)
        return;
    double const sum = (double)dt + m_CommitTimer;
    m_CommitTimer = (float)sum;
    if (!(sum > DRIFT_COMMIT_TIME))
        return;

    m_CommitTimer = 0.0f;
    m_AnchorPosition.z = 0.0f;
    m_AnchorPosition.y = 0.0f;
    m_AnchorPosition.x = 0.0f;
    m_Committed = false;
}

// Retail: 0x062ed5a0
IObjRW* CTargetManager::GetTarget() const
{
    IObjRW* target = nullptr;
    IObjRW* const obj = m_Owner->OwnerObject();
    obj->GetTarget(target);
    return target;
}

// Retail: 0x062ed5e0
unsigned short CTargetManager::GetSubTarget() const
{
    unsigned short subTarget = SUBOBJ_ID_NONE;
    IObjRW* const obj = m_Owner->OwnerObject();
    obj->GetSubtarget(subTarget);
    return subTarget;
}

// The part of the hostile objects in the whole toughness. The ship itself counts as friendly.
// Retail: 0x062ee390
double CTargetManager::GetHostilePowerRatio()
{
    float hostile = 0.0f;

    IObjRW* const self = m_Owner->OwnerObject();
    float own = (float)(self->GetToughness());

    m_Owner->SelfTarget.RefreshPos();

    std::vector<AITarget>& list = GetAITargetList(m_Owner)->BuildAITargetList();
    for (AITarget& target : list)
    {
        if ((target.GetFlags() & (OBJ_SHIP_MASK | OBJ_MISSION_SATELLITE | OBJ_STATION | OBJ_SATELLITE)) == 0)
            continue;

        float attitude = 0.0f;
        float reverse = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverse);
        bool hostileFlag = (reverse <= HOSTILE_ATTITUDE);
        if (!hostileFlag)
        {
            target.GetCachedAttitudes(&attitude, &reverse);
            hostileFlag = (attitude <= HOSTILE_ATTITUDE);
        }

        if (hostileFlag)
        {
            hostile = (float)((double)(target.Iface->GetToughness())
                                         + (double)hostile);
            continue;
        }

        target.GetCachedAttitudes(&attitude, &reverse);
        if (reverse >= FRIENDLY_ATTITUDE)
        {
            own = (float)((double)(target.Iface->GetToughness())
                                     + (double)own);
        }
    }

    float const total = own + hostile;

    if ((double)total > MIN_TOTAL_TOUGHNESS)
        return (double)hostile / total;
    return 0.0;
}

// Retail: 0x062eeb70
pub::AI::ScanResponse CTargetManager::GetScanResponse()
{
    GetAITargetList(m_Owner)->ResetAITargetList();

    double const ratio = GetHostilePowerRatio();

    float const threshold = pub::AI::Personality::GetToughnessRatio(
        m_Owner->PersonalityData.JobParams.LootFleeThreshold);

    if (!(ratio >= (double)threshold))
        return pub::AI::SCAN_RESP_FRIENDLY;
    return pub::AI::SCAN_RESP_NONE;
}

// Helpers local to this file.
namespace
{
    int const ATTACK_CANDIDATE_CAPACITY = 16;
    int const ALL_ATTACK_WEAPONS = pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUNS |
                                   pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUIDED |
                                   pub::AI::Personality::JobStruct::ATTACK_WEAPON_UNGUIDED |
                                   pub::AI::Personality::JobStruct::ATTACK_WEAPON_TORPEDO;

    // Indexed by AttackPreference::ShipClass.
    unsigned const ATTACK_ORDER_CLASS_MASKS[pub::AI::Personality::JobStruct::ATTACK_CLASS_END] = {
        OBJ_FIGHTER, OBJ_FREIGHTER, OBJ_TRANSPORT, OBJ_GUNBOAT, OBJ_CRUISER, OBJ_CAPITAL,
        OBJ_TRADELANE_RING, OBJ_JUMP_GATE, OBJ_WEAPONS_PLATFORM, OBJ_DESTROYABLE_DEPOT,
        OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE | OBJ_SATELLITE | OBJ_DOCKING_RING | OBJ_STATION |
            OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE,
        0xffffffff,
    };

    // A personality can have any other value from outside. It matches nothing.
    unsigned AttackOrderClassMask(int32_t shipClass)
    {
        if (shipClass < 0 || shipClass > pub::AI::Personality::JobStruct::ATTACK_CLASS_ANYTHING)
            return 0;
        return ATTACK_ORDER_CLASS_MASKS[shipClass];
    }
} // namespace

// The range is not tested here.
// Retail: 0x062ee530
bool CTargetManager::MatchesAttackOrder(AITarget* candidate)
{
    // The list must end with ATTACK_CLASS_END.
    pub::AI::Personality::JobStruct::AttackPreference const* const records =
        m_Owner->PersonalityData.JobParams.AttackPreferences;
    int count = 0;
    while (records[count].ShipClass != pub::AI::Personality::JobStruct::ATTACK_CLASS_END)
        ++count;

    for (int index = 0; index < count; ++index)
    {
        unsigned const mask = AttackOrderClassMask(
            m_Owner->PersonalityData.JobParams.AttackPreferences[index].ShipClass);

        if ((mask & candidate->GetFlags()) != 0)
            return true;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    int FilterPlayerEnemyClamp(AITarget** candidatesOut, int& matchCount, int clampMin, int clampMax)
    {
        for (int i = 0; i < matchCount; ++i)
        {
            IObjInspect const* const candIface = candidatesOut[i]->Iface;
            if (!candIface->IsPlayer())
                continue;

            CShip* ship = (CShip*)candIface->Cobject();
            if (ship == nullptr || !IsObjectClass(ship, CObject::CLASS_SHIP))
                continue;

            int const enemyCount = ship->GetTargetedEnemyCount();
            if (!s_PlayerEnemyClamp)
                continue;

            if (enemyCount > clampMax && matchCount >= 2)
            {
                std::memmove(&candidatesOut[i], &candidatesOut[i + 1],
                             (size_t)(matchCount - (i + 1)) * sizeof(AITarget*));
                --matchCount;
                // Freelancer 1.1 does not test the candidate that moves up into this place. [Fixes]
                // npc_attack_candidate_check does.
                if (s_FixNpcAttackCandidateCheck)
                {
                    --i;
                    continue;
                }
            }

            if (enemyCount < clampMin)
                return i;
        }
        return NO_CANDIDATE_INDEX;
    }
} // namespace

// The first preference with a match decides. A player with fewer enemies than the minimum comes
// first, then stickyTarget, then a random match. Players with more enemies than the maximum only
// count if there is nobody else.
// Retail: 0x062ee600
AITarget* CTargetManager::SelectAttackCandidate(
    AITarget** candidates, int candidateCount, IObjRW const* stickyTarget, int* outWeaponFlags)
{
    int const ENEMY_CLAMP_MIN = s_TargetManagerEnemyClampMin;
    int const ENEMY_CLAMP_MAX = s_TargetManagerEnemyClampMax;

    *outWeaponFlags = ALL_ATTACK_WEAPONS;

    pub::AI::Personality::JobStruct::AttackPreference const* const prefs =
        m_Owner->PersonalityData.JobParams.AttackPreferences;

    int tierCount = 0;
    while (prefs[tierCount].ShipClass != pub::AI::Personality::JobStruct::ATTACK_CLASS_END)
        ++tierCount;

    AITarget* candidatesOut[ATTACK_CANDIDATE_CAPACITY] = {};
    int matchCount = 0;

    for (int tier = 0; tier < tierCount; ++tier)
    {
        pub::AI::Personality::JobStruct::AttackPreference const& pref = prefs[tier];
        unsigned const classMask = AttackOrderClassMask(pref.ShipClass);

        matchCount = 0;
        for (int i = 0; i < candidateCount; ++i)
        {
            AITarget* const cand = candidates[i];

            unsigned typeFlags = classMask & cand->GetFlags();
            if (cand->Iface->IsPlayer() != 0 && s_PlayerMatchesAsFighterFreighter)
                typeFlags = classMask & (OBJ_FIGHTER | OBJ_FREIGHTER);
            if (typeFlags == 0)
                continue;

            Vector const ownerPos = m_Owner->OwnerObject()->GetPosition();
            cand->RefreshPos();

            double const dx = (double)cand->CachedPos.x - ownerPos.x;
            double const dy = (double)cand->CachedPos.y - ownerPos.y;
            double const dz = (double)cand->CachedPos.z - ownerPos.z;
            double const dist = CmnAiSteer::InlineFastLength((dz * dz + dy * dy) + dx * dx);

            if (dist <= (double)pref.Range)
            {
                // candidateCount is at most ATTACK_CANDIDATE_CAPACITY.
                candidatesOut[matchCount] = cand;
                ++matchCount;
                *outWeaponFlags = (int)pref.WeaponFlags;
            }
        }

        if (matchCount > 0)
            break;
    }

    if (matchCount <= 0)
        return nullptr;

    int const bestIndex = FilterPlayerEnemyClamp(candidatesOut, matchCount, ENEMY_CLAMP_MIN, ENEMY_CLAMP_MAX);
    if (matchCount <= 0)
        return nullptr;

    // Always drawn, so that the sequence of random numbers stays the same.
    int const scaledIndex = rand() * matchCount / (RAND_MAX + 1);
    if (bestIndex != NO_CANDIDATE_INDEX)
        return candidatesOut[bestIndex];

    if (stickyTarget != nullptr)
    {
        for (int i = 0; i < matchCount; ++i)
        {
            if (candidatesOut[i]->Iface == stickyTarget)
                return candidatesOut[i];
        }
    }
    return candidatesOut[scaledIndex];
}

// Helpers local to this file.
namespace
{
    void ClearOwnerTarget(SystemManager* sys)
    {
        IObjRW* ownerTarget = nullptr;
        sys->OwnerObject()->GetTarget(ownerTarget);
        if (ownerTarget == nullptr)
        {
            return;
        }
        IObjRW* const owner = sys->OwnerObject();
        static_cast<IObjAffect*>(owner)->SetTarget(nullptr, SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);
    }

    double TargetingRangeLimit(int rangeThreshold)
    {
        if (rangeThreshold == pub::AI::RANGE_THRESHOLD_TWO_THIRDS)
            return s_TargetScanRangeTwoThirds;
        if (rangeThreshold == pub::AI::RANGE_THRESHOLD_ONE_THIRD)
            return s_TargetScanRangeOneThird;
        return (double)s_TargetScanRange;
    }
} // namespace

// Looks for a new target, or takes the one of the leader.
// Retail: 0x062ed780
void CTargetManager::UpdateAttackTargetOverride()
{
    SystemManager* const sys = m_Owner;
    IBehaviorManager* behaviorMgr = sys->Owner;
    PathfindManager* const probe = behaviorMgr->GetPathfind();
    IObjRW* const ownerAtEntry = sys->OwnerObject();
    pub::AI::Personality::JobStruct const& job = sys->PersonalityData.JobParams;

    // A follower does not test its own orders.
    IObjRW* const currentLeader = sys->FormationLeaders.GetCurrentLeader();
    bool const followLeader = currentLeader != nullptr && currentLeader != ownerAtEntry;
    IObjRW* leaderTarget = nullptr;
    if (followLeader)
    {
        if (sys->FormationLeaders.LeaderHasForcedOrder())
        {
            ClearOwnerTarget(sys);
            return;
        }

        currentLeader->GetTarget(leaderTarget);
        if (job.WaitForLeaderTarget == 1 && leaderTarget == nullptr)
            return;
    }
    else
    {
        IDirectiveInfo const* directive = behaviorMgr->GetCurrentDirective();
        int const behaviorID = (int)directive->BehaviorID;
        if (directive->Kind == DIRECTIVE_INFO_BEHAVIOR && directive->IsAlwaysExecute() &&
            behaviorID != BEHAVIOR_DELAY && behaviorID != BEHAVIOR_IDLE)
            return;
    }

    if (m_Committed == 1)
        return;

    Vector const selfPos = sys->OwnerObject()->GetPosition();
    if (EndCombatOnDrift(selfPos))
    {
        ClearOwnerTarget(sys);
        return;
    }

    bool const useAmbientTier = IsInTargetableZoneTier(sys->SelfTarget.Iface);

    std::vector<AITarget>& targets = GetAITargetList(sys)->BuildAITargetList();
    float const hostileThreshold = CountHostileNeighbours(targets, selfPos);

    if (IsAggressionAboveThreshold())
    {
        SetAttackState(ATTACK_STATE_NO_ENGAGE);
        return;
    }

    IObjRW* const leader = followLeader ? currentLeader : nullptr;
    CandidateScan const scan = { selfPos, leader, probe, hostileThreshold, useAmbientTier };
    AITarget* candidateSlots[ATTACK_CANDIDATE_CAPACITY] = {};
    int const matchCount = GatherAttackCandidates(targets, scan, candidateSlots);

    if (matchCount > 0)
    {
        IObjRW* stickyTarget = nullptr;
        m_Owner->OwnerObject()->GetTarget(stickyTarget);

        int weaponFlags = ALL_ATTACK_WEAPONS;
        AITarget* const selected = SelectAttackCandidate(candidateSlots, matchCount,
                                                          stickyTarget, &weaponFlags);
        if (selected != nullptr)
        {
            EngageTarget(selected->Iface, weaponFlags, followLeader, leaderTarget);
            return;
        }
    }

    ClearOwnerTarget(m_Owner);
    SetAttackState(ATTACK_STATE_COMBAT_OVER);
}

// Ends the fight if the ship is too far away from the place where it began.
bool CTargetManager::EndCombatOnDrift(Vector const& selfPos)
{
    if (m_AttackState != ATTACK_STATE_ENGAGED)
        return false;

    float const dx = m_AnchorPosition.x - selfPos.x;
    float const dy = m_AnchorPosition.y - selfPos.y;
    float const dz = m_AnchorPosition.z - selfPos.z;
    double const dist = CmnAiSteer::InlineFastLength(
        ((double)dx * dx + (double)dz * dz) + (double)dy * dy);

    if (!(dist >= (double)m_Owner->PersonalityData.JobParams.CombatDriftDistance))
        return false;

    pub::AI::CContentCallback* const listener = m_Owner->Owner->GetContentCbPtr();
    if (listener != nullptr)
    {
        listener->CombatDriftEvent();
    }
    m_Committed = true;
    SetAttackState(ATTACK_STATE_COMBAT_OVER);
    return true;
}

bool CTargetManager::IsInTargetableZoneTier(IObjInspect const* object)
{
    int ambientFlags[3] = { 0, 0, 0 };
    if (QueryZonePropertyLevels(object, ambientFlags) == 0)
        return false;
    return ClassifyZoneLevelTier(ambientFlags) <= m_Owner->PersonalityData.JobParams.FieldTargetingMode;
}

// Returns the highest attitude that still counts as hostile. It is lower if a completely hostile
// object is near.
float CTargetManager::CountHostileNeighbours(std::vector<AITarget>& targets, Vector const& selfPos)
{
    float hostileThreshold = HOSTILE_ATTITUDE;
    double const proximityLimit = TargetingRangeLimit(m_Owner->PersonalityData.JobParams.RangeThreshold);

    for (AITarget& target : targets)
    {
        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);

        if (!(attitude <= HOSTILE_ATTITUDE))
        {
            continue;
        }

        if (!(attitude <= MAX_HOSTILE_ATTITUDE))
        {
            continue;
        }

        Vector const& elemPos = target.Iface->GetTransform().translation;

        float const ndx = elemPos.x - selfPos.x;
        float const ndy = elemPos.y - selfPos.y;
        float const ndz = elemPos.z - selfPos.z;
        double const nDist = CmnAiSteer::InlineFastLength(
            ((double)ndx * ndx + (double)ndz * ndz) + (double)ndy * ndy);

        if (nDist < proximityLimit)
        {
            hostileThreshold = MAX_HOSTILE_ATTITUDE;
        }
    }
    return hostileThreshold;
}

bool CTargetManager::IsAggressionAboveThreshold()
{
    float const aggressionThreshold = pub::AI::Personality::GetToughnessRatio(
        m_Owner->PersonalityData.JobParams.SceneToughnessThreshold);

    double const aggressionRatio = GetHostilePowerRatio();
    m_AggressionRatio = (float)aggressionRatio;
    return aggressionRatio != 0.0 && (double)aggressionThreshold < aggressionRatio;
}

// Returns at most ATTACK_CANDIDATE_CAPACITY candidates.
int CTargetManager::GatherAttackCandidates(std::vector<AITarget>& targets, CandidateScan const& scan,
                                           AITarget** slots)
{
    // While the ship has to return to its user zone, targets outside of the zone count, too.
    Vector probeDirScratch = { 0.0f, 0.0f, 0.0f };
    bool const skipContainmentTest =
        (scan.Probe->GetUserZoneApproachDirection(&probeDirScratch) == 0);

    int matchCount = 0;
    for (AITarget& candidate : targets)
    {
        // A forced target that also passes the tests is in the list twice.
        for (int pinned = 0; pinned < m_NumForcedTargets; ++pinned)
        {
            if (candidate.Iface->GetID() != m_ForcedTargets[pinned])
            {
                continue;
            }
            if (matchCount < ATTACK_CANDIDATE_CAPACITY)
            {
                slots[matchCount] = &candidate;
                ++matchCount;
            }
        }

        if (!IsAttackCandidate(&candidate, scan, skipContainmentTest))
        {
            continue;
        }

        if (matchCount < ATTACK_CANDIDATE_CAPACITY)
        {
            slots[matchCount] = &candidate;
            ++matchCount;
        }
    }
    return matchCount;
}

bool CTargetManager::IsAttackCandidate(AITarget* cand, CandidateScan const& scan, bool skipContainmentTest)
{
    pub::AI::Personality::JobStruct const& job = m_Owner->PersonalityData.JobParams;

    if ((cand->GetFlags() & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
    {
        float health = 1.0f;
        cand->Iface->GetStatus(health);
        if ((double)health == 0.0)
        {
            return false;
        }
    }

    if (job.AllowPlayerTargeting == 0 && cand->Iface->IsPlayer())
    {
        return false;
    }

    float candAttitude = 0.0f;
    float candReverseAttitude = 0.0f;
    cand->GetCachedAttitudes(&candAttitude, &candReverseAttitude);
    if (!(candAttitude <= scan.HostileThreshold))
    {
        return false;
    }

    Vector const& candPos = cand->Iface->GetTransform().translation;
    double const cdx = (double)candPos.x - scan.SelfPos.x;
    double const cdy = (double)candPos.y - scan.SelfPos.y;
    double const cdz = (double)candPos.z - scan.SelfPos.z;
    double const candDist = CmnAiSteer::InlineFastLength((cdz * cdz + cdy * cdy) + cdx * cdx);
    if (!(candDist < TargetingRangeLimit(job.RangeThreshold)))
    {
        return false;
    }

    if (scan.Leader != nullptr)
    {
        Vector const& candPos2 = cand->Iface->GetTransform().translation;
        Vector const& leaderPosition = scan.Leader->GetPosition();
        double const odx = (double)candPos2.x - leaderPosition.x;
        double const ody = (double)candPos2.y - leaderPosition.y;
        double const odz = (double)candPos2.z - leaderPosition.z;
        double const leaderDistance = CmnAiSteer::InlineFastLength((odz * odz + ody * ody) + odx * odx);
        if (leaderDistance > (double)job.MaximumLeaderTargetDistance)
        {
            return false;
        }
    }

    if (scan.UseZoneTier && !IsInTargetableZoneTier(cand->Iface))
    {
        return false;
    }

    if (skipContainmentTest)
    {
        return true;
    }
    if (cand->PosValid == 0)
    {
        cand->Iface->GetPhysicalRadius(cand->CachedRadius, cand->CachedPos);
        cand->PosValid = 1;
    }
    return scan.Probe->UserZoneContainsPoint(&cand->CachedPos);
}

// With ForceAttackFormation the followers get the target too, or a follower takes the one of its
// leader.
void CTargetManager::EngageTarget(IObjInspect* selectedIface, int weaponFlags, bool followLeader,
                                  IObjRW* leaderTarget)
{
    m_AttackWeaponFlags = weaponFlags;

    (void)RetargetOwner(static_cast<IObjRW*>(selectedIface), SUBOBJ_ID_NONE);

    SetAttackState(ATTACK_STATE_ENGAGED);
    if (m_Owner->PersonalityData.JobParams.ForceAttackFormation == 0)
    {
        return;
    }

    if (followLeader)
    {
        FollowLeaderTarget(leaderTarget);
        return;
    }
    ShareTargetWithFollowers(selectedIface);
}

void CTargetManager::FollowLeaderTarget(IObjRW* leaderTarget)
{
    IObjRW* ownerTarget = nullptr;
    m_Owner->OwnerObject()->GetTarget(ownerTarget);
    if (leaderTarget == ownerTarget)
    {
        return;
    }
    (void)RetargetOwner(leaderTarget, SUBOBJ_ID_NONE);
}

// Players among the followers keep their target.
void CTargetManager::ShareTargetWithFollowers(IObjInspect* selectedIface)
{
    CShip* ownerShip = (CShip*)
        m_Owner->OwnerObject()->Cobject();
    if (ownerShip == nullptr || !IsObjectClass(ownerShip, CObject::CLASS_SHIP))
    {
        ownerShip = nullptr;
    }
    IObjRW* followers[AI_FORMATION_FOLLOWER_CAPACITY] = { nullptr };
    unsigned const followerCount =
        ownerShip != nullptr ? (unsigned)ownerShip->GetFormationFollowers(followers, AI_FORMATION_FOLLOWER_CAPACITY) : 0;
    for (unsigned f = 0; f < followerCount; ++f)
    {
        IObjRW* const follower = followers[f];
        if (follower == nullptr || follower->IsPlayer())
        {
            continue;
        }
        (void)ObjAffectOf(follower)->SetTarget(static_cast<IObjRW*>(selectedIface),
                                           SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);
    }
}

// False if the ship already has this target. If only the pointer differs, the result is true
// without a change.
// Retail: 0x062ee940
bool CTargetManager::RetargetOwner(IObjRW* target, unsigned short subTarget)
{
    IObjRW* current = nullptr;
    IObjRW* const ship = m_Owner->OwnerObject();
    ship->GetTarget(current);

    if (current == target)
        return false;
    if (current != nullptr && target != nullptr &&
        current->GetID() == target->GetID())
        return true;

    IObjRW* const again = m_Owner->OwnerObject();
    static_cast<IObjAffect*>(again)->SetTarget(target, subTarget, NO_SOURCE_CLIENT);
    return true;
}
