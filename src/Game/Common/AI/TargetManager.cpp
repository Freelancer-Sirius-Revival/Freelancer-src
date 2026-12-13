// CTargetManager, the AI's target arbiter: it selects the attack target from the candidates,
// handles forced targets and attack orders, and answers scan queries.
//
// It is embedded in SystemManager as SystemManager::Targeting. Only SubmitForcedTarget,
// RemoveForcedTarget and SetPlayerEnemyClamp are exported. The class is declared in
// Common/TargetManager.h.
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

// ============================================================================
// UpdateAttackTargetOverride and its helpers
// ============================================================================
//
// The receiver is SystemManager::Targeting. m_Owner is the SystemManager, whose Owner is the
// owning IBehaviorManager (the source of GetCurrentDirective and the content callback).

// Helpers local to this file.
namespace
{
    // Severity vector -> the first tier of ({0,0,0}, {1,0,0}, {2,1,1}) that dominates it
    // component-wise, or 3. What the tiers stand for is not known. Only caller:
    // CTargetManager::IsInTargetableZoneTier.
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

// Zone properties of a 20.0f sphere around probeSrc (the same query PathfindManager::Update
// makes). Universe::ZONE_PROP_DAMAGE fails (returns 0, out3 untouched); otherwise out3 =
// {level from bits 0x1/0x2/0x4, level from 0x8/0x10/0x20, Universe::ZONE_PROP_NEBULA} and 1.
// Retail: 0x062ed670
int CTargetManager::QueryZonePropertyLevels(IObjInspect const* probeSrc, int* out3)
{
    Vector const& pos = probeSrc->GetPosition();

    Universe::ISystem const* const system = m_Owner->ObjectDB->GetZoneDB();

    Geometry::Sphere probe;
    probe.center = pos;
    probe.radius = 20.0f;

    unsigned const mask = system->GetSphereProperties(&probe);

    if ((mask & Universe::ZONE_PROP_DAMAGE) != 0)
    {
        return 0;
    }

    out3[0] = 0;
    out3[1] = 0;
    out3[2] = 0;
    if (mask & 1) out3[0] = 1;
    if (mask & 2) out3[0] = 2;
    if (mask & 4) out3[0] = 3;
    if (mask & 8) out3[1] = 1;
    if (mask & 0x10) out3[1] = 2;
    if (mask & 0x20) out3[1] = 3;
    if (mask & Universe::ZONE_PROP_NEBULA) out3[2] = 1;
    return 1;
}

// Callers: ScanAutoTurretTargets (ATTACK_STATE_ENGAGED or ATTACK_STATE_COMBAT_OVER) and four
// sites in UpdateAttackTargetOverride. No-op when m_AttackState already equals newState;
// otherwise stores it and, when the owning IBehaviorManager has a content callback, reports
// the matching CombatStateNotification; other states only store. ATTACK_STATE_ENGAGED also
// refreshes m_AnchorPosition, callback or not. The owner object is resolved with no null
// guard, as in retail.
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

            // The owner is re-resolved here.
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

// CTargetManager's two enemy-count clamp bounds, the target scan range and the candidate
// switches, with their [NPC] keys of decomp_extended.ini. SetPlayerEnemyClamp also writes the
// clamp bounds; SelectAttackCandidate reads them.
// Variables local to this file.
namespace
{
    // The default of the [NPC] target_scan_range key below.
    constexpr float TARGET_SCAN_RANGE = 5000.0f;

    int s_TargetManagerEnemyClampMin = 2;
    int s_TargetManagerEnemyClampMax = 2;
    // Whether SelectAttackCandidate applies the two clamp bounds to a player candidate.
    bool s_PlayerEnemyClamp = true;
    // Whether a player candidate matches an attack preference tier as FIGHTER | FREIGHTER
    // whatever ship he flies.
    bool s_PlayerMatchesAsFighterFreighter = true;
    // SelectAttackCandidate examines the candidate that slides into the slot of a dropped
    // player ([Fixes] npc_attack_candidate_check); off, it steps past it.
    bool s_FixNpcAttackCandidateCheck = false;

    // The radius of UpdateAttackTargetOverride's neighbour scans, and its two-thirds and
    // one-third parts that JobParams.RangeThreshold selects.
    float s_TargetScanRange = TARGET_SCAN_RANGE;
    double s_TargetScanRangeTwoThirds = (double)TARGET_SCAN_RANGE * 0.66666666666666663;
    double s_TargetScanRangeOneThird = (double)TARGET_SCAN_RANGE * 0.33333333333333331;

    // Derives the two parts of the scan range again after decomp_extended.ini has set a key.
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
        DecompExtended::Int("NPC", "player_enemy_clamp_min", &s_TargetManagerEnemyClampMin, 2,
                          DecompExtended::SIDE_SERVER, "ships",
                          "An NPC attacks a player outright when fewer than this many enemies "
                          "target him. Act_PlayerEnemyClamp of a mission replaces the value for "
                          "the rest of the session.")
            .AtLeast(0.0),
        DecompExtended::Int("NPC", "player_enemy_clamp_max", &s_TargetManagerEnemyClampMax, 2,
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
    // `this` is not touched.
    s_TargetManagerEnemyClampMin = minClamp;
    s_TargetManagerEnemyClampMax = maxClamp;
}

// Retail: 0x062eec10
int CTargetManager::SubmitForcedTarget(unsigned int targetID)
{
    int const count = m_NumForcedTargets;
    if (count >= MAX_FORCED_TARGETS)
        return 0;
    for (int index = 0; index < count; ++index)
    {
        if (m_ForcedTargets[index] == targetID)
            return 0;
    }
    m_ForcedTargets[count] = targetID;
    ++m_NumForcedTargets;
    return 1;
}

// Retail: 0x062eec50
int CTargetManager::RemoveForcedTarget(unsigned int targetID)
{
    // The shift loop re-reads the count each pass.
    int const count = m_NumForcedTargets;
    int index = 0;
    for (; index < count; ++index)
    {
        if (m_ForcedTargets[index] == targetID)
            break;
    }
    if (index >= count)
        return 0;
    for (int move = index; move < m_NumForcedTargets - 1; ++move)
        m_ForcedTargets[move] = m_ForcedTargets[move + 1];
    --m_NumForcedTargets;
    return 1;
}

// Retail: 0x062ed570
CTargetManager::CTargetManager()
{
    // Only these are written; m_Owner, m_AttackState, m_AggressionRatio,
    // m_SubtargetDistanceSq, m_NumForcedTargets, m_ForcedTargets, m_AnchorPosition, m_Committed,
    // m_CommitTimer and m_AttackWeaponFlags are left as the allocation found them.
    m_NumHostileCandidates = 0;
    m_NumMaxHostileCandidates = 0;
    m_NumSelected = 0;
    m_SelectedIsPlayer = false;
    m_TargetedEnemyCount = 0;
    m_PlayerOverClampKept = false;
    m_PlayerOverClampDropped = false;
    m_SubtargetID = SUBOBJ_ID_NONE;
}

// Only guns on the near side qualify. Rank them by distance to the target center.
// Retail: 0x062ee9d0
bool CTargetManager::EnumerateEquip(unsigned short id, unsigned type)
{
    // Only guns (EQUIP_TYPE_GUN) score: a subpart facing the owner (dot < 0; unordered does
    // not) scores the squared distance to the target; anything else scores FLT_MAX. The value
    // stays unrounded to the compare. The owner's object and the target are not null-tested,
    // as in retail. Never stops the walk.
    double value = FLT_MAX;
    if (type == EQUIP_TYPE_GUN)
    {
        m_Owner->SelfTarget.RefreshPos();

        IObjRW* target = nullptr;
        IObjRW* const obj = m_Owner->OwnerObject();
        obj->GetTarget(target);

        Vector subCenter = {0.0f, 0.0f, 0.0f};
        target->GetSubObjCenterOfMass(id, subCenter);

        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, target);

        Vector toTarget;
        toTarget.x = targetPos.x - m_Owner->SelfTarget.CachedPos.x;
        toTarget.y = targetPos.y - m_Owner->SelfTarget.CachedPos.y;
        toTarget.z = targetPos.z - m_Owner->SelfTarget.CachedPos.z;
        Vector subOffset;
        subOffset.x = subCenter.x - targetPos.x;
        subOffset.y = subCenter.y - targetPos.y;
        subOffset.z = subCenter.z - targetPos.z;

        if (ClampedDot3(subOffset, toTarget) < 0.0f)
        {
            m_Owner->SelfTarget.RefreshPos();
            double const dx = (double)targetPos.x - m_Owner->SelfTarget.CachedPos.x;
            double const dy = (double)targetPos.y - m_Owner->SelfTarget.CachedPos.y;
            double const dz = (double)targetPos.z - m_Owner->SelfTarget.CachedPos.z;
            value = (dz * dz + dy * dy) + dx * dx;
        }
    }

    // Only strictly less (ordered) is kept.
    if (value < (double)m_SubtargetDistanceSq)
    {
        m_SubtargetDistanceSq = (float)value;
        m_SubtargetID = id;
    }
    return false;
}

// Retail: 0x0632c0c0
bool CTargetManager::EnumerateSubpart(unsigned short id, unsigned collisionGroup)
{
    (void)id;
    (void)collisionGroup;
    return false;
}

// Retail: 0x062ed620
bool CTargetManager::Attach(SystemManager* newOwner)
{
    // The ObjRwFromWatchable test cannot fail for a non-null target but is kept as in the
    // original.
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

// After combat drift, wait ten seconds before allowing a new target.
// Retail: 0x062ed740
void CTargetManager::UpdateCommitTimer(float dt)
{
    // The stored sum is rounded, the compare with 10.0f reads the unrounded one; the commit
    // lapses only on strictly greater.
    if (!m_Committed)
        return;
    double const sum = (double)dt + m_CommitTimer;
    m_CommitTimer = (float)sum;
    if (!(sum > 10.0))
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
    // The owner object is not null-tested, as in retail.
    IObjRW* target = nullptr;
    IObjRW* const obj = m_Owner->OwnerObject();
    obj->GetTarget(target);
    return target;
}

// Retail: 0x062ed5e0
unsigned short CTargetManager::GetSubTarget() const
{
    // Resolved as in GetTarget.
    unsigned short subTarget = SUBOBJ_ID_NONE;
    IObjRW* const obj = m_Owner->OwnerObject();
    obj->GetSubtarget(subTarget);
    return subTarget;
}

// Return the hostile share of total toughness, including the owner on the friendly side.
// Retail: 0x062ee390
double CTargetManager::GetHostilePowerRatio()
{
    float hostile = 0.0f;

    // The owner object is not null-tested, as in retail.
    IObjRW* const self = m_Owner->OwnerObject();
    float own = (float)(self->GetToughness());

    m_Owner->SelfTarget.RefreshPos();

    // End is re-read on every pass.
    AITargetVector* const list = GetAITargetList(m_Owner)->BuildAITargetList();
    for (AITarget* elem = list->Begin; elem != list->End; ++elem)
    {
        if ((elem->GetFlags() & (OBJ_SHIP_MASK | OBJ_MISSION_SATELLITE | OBJ_STATION | OBJ_SATELLITE)) == 0)
            continue;

        // Three GetCachedAttitudes calls: reverse attitude, then attitude, <= -0.6f (ordered) add
        // to the hostile sum; otherwise a reverse attitude >= 0.6f (ordered) adds to our own.
        float attitude = 0.0f;
        float reverse = 0.0f;
        elem->GetCachedAttitudes(&attitude, &reverse);
        bool hostileFlag = (reverse <= -0.6f);
        if (!hostileFlag)
        {
            elem->GetCachedAttitudes(&attitude, &reverse);
            hostileFlag = (attitude <= -0.6f);
        }

        if (hostileFlag)
        {
            hostile = (float)((double)(elem->Iface->GetToughness())
                                         + (double)hostile);
            continue;
        }

        elem->GetCachedAttitudes(&attitude, &reverse);
        if (reverse >= 0.6f)
        {
            own = (float)((double)(elem->Iface->GetToughness())
                                     + (double)own);
        }
    }

    float const total = own + hostile;

    // 0.01 is a double; unordered returns 0. The quotient is returned unrounded.
    if ((double)total > 0.01)
        return (double)hostile / total;
    return 0.0;
}

// Refresh the scan and compare hostile strength with the loot flee threshold.
// Retail: 0x062eeb70
pub::AI::ScanResponse CTargetManager::GetScanResponse(Uint type)
{
    // type is looked up as an object id and the result dropped, as in the original.
    m_Owner->ObjectDB->FindByID(&type);

    // Drop the cached AI target list.
    GetAITargetList(m_Owner)->ResetAITargetList();

    double const ratio = GetHostilePowerRatio(); // unrounded, compared below

    // JobParams.LootFleeThreshold, a ToughnessType. Anything outside 0..4 takes 0.5f. The
    // same table as Personality::GetToughnessRatio, which is not called here.
    float threshold;
    switch (m_Owner->PersonalityData.JobParams.LootFleeThreshold)
    {
    case pub::AI::Personality::TOUGHNESS_EASIEST:
        threshold = 0.15f;
        break;
    case pub::AI::Personality::TOUGHNESS_EASY:
        threshold = 0.35f;
        break;
    case pub::AI::Personality::TOUGHNESS_EQUAL:
        threshold = 0.65f;
        break;
    case pub::AI::Personality::TOUGHNESS_HARD:
        threshold = 0.85f;
        break;
    case pub::AI::Personality::TOUGHNESS_HARDEST:
        threshold = 1.0f;
        break;
    default:
        threshold = 0.5f;
        break;
    }

    // An unordered ratio also gives the friendly response.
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

    // The job attack-order class-mask table, indexed by an attack-order record's class id
    // (ATTACK_CLASS_FIGHTER .. ATTACK_CLASS_ANYTHING). Read by MatchesAttackOrder and
    // SelectAttackCandidate.
    unsigned const ATTACK_ORDER_CLASS_MASKS[pub::AI::Personality::JobStruct::ATTACK_CLASS_END] = {
        OBJ_FIGHTER, OBJ_FREIGHTER, OBJ_TRANSPORT, OBJ_GUNBOAT, OBJ_CRUISER, OBJ_CAPITAL,
        OBJ_TRADELANE_RING, OBJ_JUMP_GATE, OBJ_WEAPONS_PLATFORM, OBJ_DESTROYABLE_DEPOT,
        OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE | OBJ_SATELLITE | OBJ_DOCKING_RING | OBJ_STATION |
            OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE,
        0xffffffff,
    };

    // The original indexes ATTACK_ORDER_CLASS_MASKS with a record's class id and no bounds
    // test. The loaders only write 0..11 and the terminator 12, but a personality set through
    // SetPersonality / CSetPersonalityParams can carry any value; for an id outside
    // 0..ATTACK_CLASS_ANYTHING this answers mask 0, which matches no candidate.
    unsigned AttackOrderClassMask(int32_t shipClass)
    {
        if (shipClass < 0 || shipClass > pub::AI::Personality::JobStruct::ATTACK_CLASS_ANYTHING)
            return 0;
        return ATTACK_ORDER_CLASS_MASKS[shipClass];
    }
} // namespace

// Turret selection checks only ship class here. It applies its own range test later.
// Retail: 0x062ee530
bool CTargetManager::MatchesAttackOrder(AITarget* candidate)
{
    // Counts the AttackPreferences records up to ATTACK_CLASS_END with no bound, and indexes
    // the mask table through AttackOrderClassMask.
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

// Candidate/target arbitration. Walks the AttackPreferences tiers (class id, range, weapon
// flags), keeps the first non-empty tier's matches within range, then prefers players whose
// targeted-enemy count is below the clamp minimum (dropping over-clamp players when others
// remain), before falling back to a random pick with a sticky-target tie-break.
// Retail: 0x062ee600
AITarget* CTargetManager::SelectAttackCandidate(
    AITarget** candidates, int candidateCount, IObjRW const* stickyTarget, int* outWeaponFlags)
{
    // Read at every call.
    int const ENEMY_CLAMP_MIN = s_TargetManagerEnemyClampMin;
    int const ENEMY_CLAMP_MAX = s_TargetManagerEnemyClampMax;

    *outWeaponFlags = ALL_ATTACK_WEAPONS;

    // The personality's JobParams.AttackPreferences, ended by ATTACK_CLASS_END.
    pub::AI::Personality::JobStruct::AttackPreference const* const prefs =
        m_Owner->PersonalityData.JobParams.AttackPreferences;

    int tierCount = 0;
    while (prefs[tierCount].ShipClass != pub::AI::Personality::JobStruct::ATTACK_CLASS_END)
    {
        ++tierCount;
    }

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
            {
                typeFlags = classMask & (OBJ_FIGHTER | OBJ_FREIGHTER);
            }

            if (typeFlags == 0)
            {
                continue;
            }

            // The owner object is not null-tested, as in retail.
            Vector const ownerPos =
                m_Owner->OwnerObject()->GetPosition();

            cand->RefreshPos();

            // Unrounded throughout, with CmnAiSteer::InlineFastLength.
            double const dx = (double)cand->CachedPos.x - ownerPos.x;
            double const dy = (double)cand->CachedPos.y - ownerPos.y;
            double const dz = (double)cand->CachedPos.z - ownerPos.z;
            double const dist = CmnAiSteer::InlineFastLength((dz * dz + dy * dy) + dx * dx);

            if (dist <= (double)pref.Range)
            {
                // Stored with no bound; cannot overflow, since the only caller passes at most 16
                // candidates and only one tier's matches survive.
                candidatesOut[matchCount] = cand;
                ++matchCount;
                // The record's weapon-type mask is what is reported.
                *outWeaponFlags = (int)pref.WeaponFlags;
            }
        }

        if (matchCount > 0)
        {
            break;
        }
    }

    int bestIndex = -1;
    if (matchCount > 0)
    {
        for (int i = 0; i < matchCount; ++i)
        {
            IObjInspect const* const candIface = candidatesOut[i]->Iface;
            if (!candIface->IsPlayer())
            {
                continue;
            }

            // Cobject() is declared as returning CObject const*; this site needs the CShip it
            // is, checked by the class test below.
            CShip* ship = (CShip*)candIface->Cobject();
            if (ship == nullptr || !IsObjectClass(ship, CObject::CLASS_SHIP))
            {
                continue;
            }

            int const enemyCount = ship->GetTargetedEnemyCount();
            if (!s_PlayerEnemyClamp)
            {
                continue;
            }

            if (enemyCount > ENEMY_CLAMP_MAX)
            {
                if (matchCount < 2)
                {
                    m_PlayerOverClampKept = true;
                }
                else
                {
                    std::memmove(&candidatesOut[i], &candidatesOut[i + 1],
                                 (size_t)(matchCount - (i + 1)) * sizeof(AITarget*));
                    --matchCount;
                    m_PlayerOverClampDropped = true;
                    // The original steps i forward after the shift, so the candidate moved into
                    // slot i escapes the clamp test, and the minimum test below sees the
                    // dropped player's count. [Fixes] npc_attack_candidate_check examines the
                    // moved candidate instead.
                    if (s_FixNpcAttackCandidateCheck)
                    {
                        --i;
                        continue;
                    }
                }
            }

            if (enemyCount < ENEMY_CLAMP_MIN)
            {
                bestIndex = i;
                break;
            }
        }

        if (matchCount > 0)
        {
            // rand() runs before the bestIndex test, so a clamp-selected pick still advances
            // the CRT generator.
            // The draw is in [0, 32767] and at most 16 candidates remain.
            int const scaledIndex = rand() * matchCount / 32768;
            if (bestIndex != -1)
            {
                return candidatesOut[bestIndex];
            }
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
    }

    return nullptr;
}

// Helpers local to this file.
namespace
{
    // When the owner has a target, clears it through the owner's IObjAffect sub-object:
    // SetTarget(nullptr, SUBOBJ_ID_NONE, -1). Neither owner resolution has a null guard, as
    // in the original.
    void ClearOwnerTarget(SystemManager* sys)
    {
        IObjRW* ownerTarget = nullptr;
        sys->OwnerObject()->GetTarget(ownerTarget);
        if (ownerTarget == nullptr)
        {
            return;
        }
        IObjRW* const owner = sys->OwnerObject();
        static_cast<IObjAffect*>(owner)->SetTarget(nullptr, SUBOBJ_ID_NONE, -1);
    }

    // The JobParams.RangeThreshold values; any other value means the full range.
    int const RANGE_THRESHOLD_TWO_THIRDS = 1;
    int const RANGE_THRESHOLD_ONE_THIRD = 2;

    // JobParams.RangeThreshold picks a part of s_TargetScanRange: two thirds, one third, else
    // all of it. The callers compare in double.
    double TargetingRangeLimit(int rangeThreshold)
    {
        if (rangeThreshold == RANGE_THRESHOLD_TWO_THIRDS)
            return s_TargetScanRangeTwoThirds;
        if (rangeThreshold == RANGE_THRESHOLD_ONE_THIRD)
            return s_TargetScanRangeOneThird;
        return (double)s_TargetScanRange;
    }
} // namespace

// The per-tick wingman attack-coordination dispatcher on SystemManager::Targeting. It (a)
// resolves a leader-driven target override via SystemManager::FormationLeaders, (b) handles
// the already-committed / drift case, (c) decodes the zone tier and the aggression-ratio gate
// (GetHostilePowerRatio) that can short-circuit into SetAttackState, and (d) gathers nearby
// attack candidates in two neighbour scans and arbitrates them via SelectAttackCandidate.
// Retail: 0x062ed780
void CTargetManager::UpdateAttackTargetOverride()
{
    SystemManager* const sys = m_Owner;
    IBehaviorManager* behaviorMgr = sys->Owner;
    // Loaded at entry; the receiver of the two user-zone probes.
    PathfindManager* const probe = behaviorMgr->GetPathfind();
    IObjRW* const ownerAtEntry = sys->OwnerObject();
    pub::AI::Personality::JobStruct const& job = sys->PersonalityData.JobParams;

    m_NumHostileCandidates = 0;
    m_NumMaxHostileCandidates = 0;
    m_NumSelected = 0;
    m_SelectedIsPlayer = false;
    m_TargetedEnemyCount = 0;
    m_PlayerOverClampKept = false;
    m_PlayerOverClampDropped = false;

    // --- (a) leader override ---
    IObjRW* const currentLeader = sys->FormationLeaders.GetCurrentLeader();

    // Set on the leader path, which goes straight on to the committed check.
    bool skipDirectiveGate = false;
    // Read again deep in the arbitration tail, so declared here.
    IObjRW* leaderTarget = nullptr;
    if (currentLeader != nullptr && currentLeader != ownerAtEntry)
    {
        unsigned char const leaderIdle = sys->FormationLeaders.GetLeaderIdleFormation();
        if (leaderIdle == 1)
        {
            ClearOwnerTarget(sys);
            return;
        }

        // With JobParams.WaitForLeaderTarget set and a leader without a target, suppress this
        // tick. Otherwise skip the directive gate and go on to the
        // committed check; the override is not applied on this path either way.
        currentLeader->GetTarget(leaderTarget);
        if (job.WaitForLeaderTarget == 1 && leaderTarget == nullptr)
        {
            return;
        }
        skipDirectiveGate = true;
    }

    // --- directive gate ---
    if (!skipDirectiveGate)
    {
        IDirectiveInfo const* directive = behaviorMgr->GetCurrentDirective();
        DirectiveInfoKind const directiveKind = directive->Kind;
        int const priority = directive->Priority;
        int const behaviorID = (int)directive->BehaviorID;
        bool const unprioritizedBehavior = (directiveKind == DIRECTIVE_INFO_BEHAVIOR && priority == pub::AI::DIR_PRI_NONE);
        if (behaviorID != BEHAVIOR_DELAY && behaviorID != BEHAVIOR_IDLE && unprioritizedBehavior)
        {
            return;
        }
    }

    // --- (b) already committed / drifted from the anchor ---
    if (m_Committed == 1)
    {
        return;
    }

    // The owner object is not null-tested, as in retail.
    Vector const selfPos =
        sys->OwnerObject()->GetPosition();

    // The same tail as (a).
    if (EndCombatOnDrift(selfPos))
    {
        ClearOwnerTarget(sys);
        return;
    }

    // --- (c) zone tier ---
    // `useAmbientTier` gates one filter in the candidate scan.
    bool const useAmbientTier = IsInTargetableZoneTier(sys->SelfTarget.Iface);

    // --- (d) first neighbour scan ---
    // The candidate scan walks the same list object.
    AITargetVector const* const targets = GetAITargetList(sys)->BuildAITargetList();
    float const hostileThreshold = CountHostileNeighbours(targets, selfPos);

    // --- aggression-ratio early return ---
    if (IsAggressionAboveThreshold())
    {
        SetAttackState(ATTACK_STATE_NO_ENGAGE);
        return;
    }

    // --- second neighbour scan ---
    // The probe receiver is the PathfindManager loaded at entry.
    IObjRW* const leader = (currentLeader != nullptr && currentLeader != ownerAtEntry) ? currentLeader : nullptr;
    CandidateScan const scan = { selfPos, leader, probe, hostileThreshold, useAmbientTier };
    AITarget* candidateSlots[ATTACK_CANDIDATE_CAPACITY] = {};
    int const matchCount = GatherAttackCandidates(targets, scan, candidateSlots);

    // --- arbitration ---
    m_NumSelected = matchCount;
    if (matchCount > 0)
    {
        // The current target is the sticky candidate; retail re-reads the owner here, with no
        // null guard.
        IObjRW* stickyTarget = nullptr;
        m_Owner->OwnerObject()->GetTarget(stickyTarget);

        int weaponFlags = ALL_ATTACK_WEAPONS; // retail's own seed
        AITarget* const selected = SelectAttackCandidate(candidateSlots, matchCount,
                                                          stickyTarget, &weaponFlags);
        if (selected != nullptr)
        {
            EngageTarget(selected->Iface, weaponFlags, skipDirectiveGate, leaderTarget);
            return;
        }
        // A null pick falls through to the tail below.
    }

    // --- nothing selected ---
    ClearOwnerTarget(m_Owner);
    SetAttackState(ATTACK_STATE_COMBAT_OVER);
}

// While engaged: when the owner has drifted at least JobParams.CombatDriftDistance from the
// anchor, reports the drift to the content callback, sets m_Committed and ends combat. Returns
// whether it did.
bool CTargetManager::EndCombatOnDrift(Vector const& selfPos)
{
    if (m_AttackState != ATTACK_STATE_ENGAGED)
        return false;

    // The differences are rounded to float; the length runs on the unrounded sum.
    float const dx = m_AnchorPosition.x - selfPos.x;
    float const dy = m_AnchorPosition.y - selfPos.y;
    float const dz = m_AnchorPosition.z - selfPos.z;
    double const dist = CmnAiSteer::InlineFastLength(
        ((double)dx * dx + (double)dz * dz) + (double)dy * dy);

    // Below or unordered skips.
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

// The object's zone property levels decode and their tier is at most
// JobParams.FieldTargetingMode.
bool CTargetManager::IsInTargetableZoneTier(IObjInspect const* object)
{
    // AmbientScriptInfo::clear (exported) is a 3-dword zero-fill of this local buffer; its
    // class is not modelled.
    int ambientFlags[3] = { 0, 0, 0 };
    if (QueryZonePropertyLevels(object, ambientFlags) == 0)
        return false;
    return ClassifyZoneLevelTier(ambientFlags) <= m_Owner->PersonalityData.JobParams.FieldTargetingMode;
}

// Walks the owner's AI target list: every hostile entry bumps the counters, and anything
// maximally hostile and close tightens the hostility threshold the candidate scan uses.
float CTargetManager::CountHostileNeighbours(AITargetVector const* targets, Vector const& selfPos)
{
    float hostileThreshold = -0.6f;
    double const proximityLimit = TargetingRangeLimit(m_Owner->PersonalityData.JobParams.RangeThreshold);

    for (AITarget* elem = targets->Begin; elem != targets->End; ++elem)
    {
        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        elem->GetCachedAttitudes(&attitude, &reverseAttitude);

        if (!(attitude <= -0.6f))
        {
            continue;
        }
        ++m_NumHostileCandidates;

        // Only maximally hostile entries reach the proximity test.
        if (!(attitude <= -1.0f))
        {
            continue;
        }
        ++m_NumMaxHostileCandidates;

        Vector const& elemPos = elem->Iface->GetTransform().translation;

        // selfPos is the owner position taken at the start of the tick. The differences are
        // rounded to float; the length runs unrounded.
        float const ndx = elemPos.x - selfPos.x;
        float const ndy = elemPos.y - selfPos.y;
        float const ndz = elemPos.z - selfPos.z;
        double const nDist = CmnAiSteer::InlineFastLength(
            ((double)ndx * ndx + (double)ndz * ndz) + (double)ndy * ndy);

        // Only strictly below passes.
        if (nDist < proximityLimit)
        {
            hostileThreshold = -1.0f;
        }
    }
    return hostileThreshold;
}

// Stores the hostile power ratio in m_AggressionRatio; true when it is nonzero and above the
// threshold JobParams.SceneToughnessThreshold selects.
bool CTargetManager::IsAggressionAboveThreshold()
{
    static float const AGGRESSION_THRESHOLDS[5] = { 0.15f, 0.35f, 0.65f, 0.85f, 1.0f };
    float const AGGRESSION_THRESHOLD_DEFAULT = 0.5f;
    int const aggressionTierSel = m_Owner->PersonalityData.JobParams.SceneToughnessThreshold;
    float const aggressionThreshold =
        (aggressionTierSel >= 0 && aggressionTierSel <= 4)
            ? AGGRESSION_THRESHOLDS[aggressionTierSel]
            : AGGRESSION_THRESHOLD_DEFAULT;

    // The stored copy is rounded; both compares read the unrounded ratio.
    double const aggressionRatio = GetHostilePowerRatio();
    m_AggressionRatio = (float)aggressionRatio;
    return aggressionRatio != 0.0 && (double)aggressionThreshold < aggressionRatio;
}

// The candidate scan: forced targets are admitted at once, every entry that passes
// IsAttackCandidate is added. 16 slots; a candidate beyond them is dropped.
int CTargetManager::GatherAttackCandidates(AITargetVector const* targets, CandidateScan const& scan,
                                           AITarget** slots)
{
    // One up-front probe query whose direction is discarded; only "did it answer" is kept.
    Vector probeDirScratch = { 0.0f, 0.0f, 0.0f };
    bool const skipContainmentTest =
        (scan.Probe->GetUserZoneApproachDirection(&probeDirScratch) == 0);

    int matchCount = 0;
    for (AITarget* cand = targets->Begin; cand != targets->End; ++cand)
    {
        // A side effect, not a filter: refresh the targeted-enemy count from any player CShip
        // in the list.
        if (cand->Iface->IsPlayer())
        {
            CShip* const candShip =
                (CShip*)cand->Iface->Cobject();
            if (candShip != nullptr && IsObjectClass(candShip, CObject::CLASS_SHIP))
            {
                m_TargetedEnemyCount = candShip->GetTargetedEnemyCount();
            }
        }

        // Forced targets are admitted immediately -- and retail still runs the whole filter
        // chain on them, so one that also passes is inserted twice. Retail quirk kept; no
        // early break, count re-read each pass.
        for (int pinned = 0; pinned < m_NumForcedTargets; ++pinned)
        {
            if (cand->Iface->GetID() != m_ForcedTargets[pinned])
            {
                continue;
            }
            if (matchCount < ATTACK_CANDIDATE_CAPACITY)
            {
                slots[matchCount] = cand;
                ++matchCount;
            }
        }

        if (!IsAttackCandidate(cand, scan, skipContainmentTest))
        {
            continue;
        }

        if (matchCount < ATTACK_CANDIDATE_CAPACITY)
        {
            slots[matchCount] = cand;
            ++matchCount;
        }
    }
    return matchCount;
}

// The filter chain of the candidate scan: alive, player targeting allowed, hostile enough, close
// to the owner, close to the leader, zone tier, and inside the user zone.
bool CTargetManager::IsAttackCandidate(AITarget* cand, CandidateScan const& scan, bool skipContainmentTest)
{
    pub::AI::Personality::JobStruct const& job = m_Owner->PersonalityData.JobParams;

    // Anything whose flags meet OBJ_SOLAR_NO_WAYPOINT_MASK must also be alive. Only health
    // exactly equal to 0.0 rejects: NaN passes.
    if ((cand->GetFlags() & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
    {
        float health = 1.0f; // the out value is seeded with 1.0f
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

    // The first scan's gate, against its possibly tightened threshold.
    float candAttitude = 0.0f;
    float candReverseAttitude = 0.0f;
    cand->GetCachedAttitudes(&candAttitude, &candReverseAttitude);
    if (!(candAttitude <= scan.HostileThreshold))
    {
        return false;
    }

    // Proximity to the owner against the same part of s_TargetScanRange, all unrounded with
    // CmnAiSteer::InlineFastLength; only strictly closer passes.
    Vector const& candPos = cand->Iface->GetTransform().translation;
    double const cdx = (double)candPos.x - scan.SelfPos.x;
    double const cdy = (double)candPos.y - scan.SelfPos.y;
    double const cdz = (double)candPos.z - scan.SelfPos.z;
    double const candDist = CmnAiSteer::InlineFastLength((cdz * cdz + cdy * cdy) + cdx * cdx);
    if (!(candDist < TargetingRangeLimit(job.RangeThreshold)))
    {
        return false;
    }

    // With a leader override, the candidate must also be within
    // JobParams.MaximumLeaderTargetDistance of the leader; strictly greater rejects.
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

    // The zone-tier gate, per candidate this time.
    if (scan.UseZoneTier && !IsInTargetableZoneTier(cand->Iface))
    {
        return false;
    }

    // The volume-containment test, skipped when the up-front probe query returned 0.
    if (skipContainmentTest)
    {
        return true;
    }
    if (cand->PosValid == 0)
    {
        cand->Iface->GetPhysicalRadius(cand->CachedRadius, cand->CachedPos);
        cand->PosValid = 1;
    }
    // The original also passes the cached radius, which UserZoneContainsPoint never reads, and
    // repeats the PosValid refresh here; neither is reproduced.
    return scan.Probe->UserZoneContainsPoint(&cand->CachedPos);
}

// Engages the selected target: m_SelectedIsPlayer, m_AttackWeaponFlags, the owner retargeted
// unless already on it, ENGAGED. With JobParams.ForceAttackFormation the target
// is handed on: on the leader-override path the owner follows the leader's target instead,
// otherwise every follower gets it.
void CTargetManager::EngageTarget(IObjInspect* selectedIface, int weaponFlags, bool followLeader,
                                  IObjRW* leaderTarget)
{
    if (selectedIface->IsPlayer())
    {
        m_SelectedIsPlayer = true;
    }
    m_AttackWeaponFlags = weaponFlags;

    // The owner is re-resolved with no null guard, as in retail.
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

// The owner is re-pointed at the leader's target unless already on it. The owner's target is
// read once here and once more inside RetargetOwner, as in retail. No null guards on the owner.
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

// Pushes the target onto every non-player formation follower of the owner's ship.
void CTargetManager::ShareTargetWithFollowers(IObjInspect* selectedIface)
{
    CShip* ownerShip = (CShip*)
        m_Owner->OwnerObject()->Cobject();
    if (ownerShip == nullptr || !IsObjectClass(ownerShip, CObject::CLASS_SHIP))
    {
        ownerShip = nullptr;
    }
    IObjRW* followers[AI_FORMATION_FOLLOWER_CAPACITY] = { nullptr };
    // The original calls GetFormationFollowers even on a null ship and faults in the callee;
    // here a non-ship owner has no followers.
    unsigned const followerCount =
        ownerShip != nullptr ? (unsigned)ownerShip->GetFormationFollowers(followers, AI_FORMATION_FOLLOWER_CAPACITY) : 0;
    // Unsigned count and index.
    for (unsigned f = 0; f < followerCount; ++f)
    {
        IObjRW* const follower = followers[f];
        if (follower == nullptr || follower->IsPlayer())
        {
            continue;
        }
        (void)ObjAffectOf(follower)->SetTarget(static_cast<IObjRW*>(selectedIface),
                                           SUBOBJ_ID_NONE, -1);
    }
}

// ---------------------------------------------------------------------------
// Matching pointers return false. A different pointer with the same ID succeeds without a retarget.
// ---------------------------------------------------------------------------
// Retail: 0x062ee940
bool CTargetManager::RetargetOwner(IObjRW* target, unsigned short subTarget)
{
    // No null guard on the ship, as in retail.
    IObjRW* current = nullptr;
    IObjRW* const ship = m_Owner->OwnerObject();
    ship->GetTarget(current);

    if (current == target)
        return false;
    if (current != nullptr && target != nullptr &&
        current->GetID() == target->GetID())
        return true;

    // The ship is re-resolved, then its IObjAffect sub-object.
    IObjRW* const again = m_Owner->OwnerObject();
    static_cast<IObjAffect*>(again)->SetTarget(target, subTarget, -1);
    return true;
}
