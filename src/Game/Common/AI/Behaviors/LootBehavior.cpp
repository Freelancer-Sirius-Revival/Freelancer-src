// An NPC collects the nearest loot with its tractor beam.
//
// Declared in LootBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LootBehavior.

#include "LootBehavior.h"
#include "Common/Loot.h"

#include "Decomp/BitCast.h"
#include "Common/AISteer.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/SystemManager.h"
#include "Common/DecompExtended.h"

#include <cstring>

// Constants local to this file.
namespace
{
    // Of the hold.
    constexpr double MIN_FREE_HOLD_FRACTION = 0.2;

    // Of the range of the tractor beam.
    constexpr double TRACTOR_REACH_FRACTION = 0.75;
} // namespace

// Helpers local to this file.
namespace
{
    bool OwnHoldHasRoom(SystemManager const* sys)
    {
        CShip const* const ship = ObjectCast<CShip>(sys->OwnerObject()->Cobject(), CObject::CLASS_SHIP);
        // A mission script can give a solar a behavior manager. It has no hold.
        if (ship == nullptr)
            return false;
        Archetype::CShipArchetype const* const arch = static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
        double fraction = 0.0;
        if ((double)arch->HoldSize > 0.0)
            fraction = (double)ship->GetCargoHoldRemaining() / arch->HoldSize;
        return fraction > MIN_FREE_HOLD_FRACTION;
    }

    // An estimate, less than 0.2% too low.
    double FastDistance(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - b.x;
        double const dy = (double)a.y - b.y;
        double const dz = (double)a.z - b.z;
        double const distSq = (dz * dz + dx * dx) + dy * dy;
        float const distSqF = (float)distSq;
        int const bits = BitCast<int>(distSqF);
        int const seedBits = FAST_INV_SQRT_SEED - (bits >> 1);
        float const seed = BitCast<float>(seedBits);
        return ((1.5f - (((double)seed * seed) * distSq) * 0.5f) * seed) * distSq;
    }

    // Retail: 0x062ecd90
    bool TractorActivate(SystemManager* sys, IObjRW const* target)
    {
        if (target == nullptr)
            return false;
        unsigned short const* const id = &sys->TractorEquipID;
        if (*id == SUBOBJ_ID_NONE)
            return false;
        IObjRW const* const current = WatchedObject(sys->TractorTargetWatcher);
        if (current != nullptr && current->GetID() == target->GetID())
            return false;
        sys->TractorTargetWatcher.Set(target);
        IObjRW* const owner = sys->TractorOwner->OwnerObject();
        int const result = static_cast<IObjAffect*>(owner)->TractorSingle(id, WatchedObject(sys->TractorTargetWatcher), NO_SOURCE_CLIENT);
        return result == 0;
    }

    // Retail: 0x062ece40
    bool TractorRelease(SystemManager* sys)
    {
        if (WatchedObject(sys->TractorTargetWatcher) == nullptr)
            return false;
        unsigned short const* const id = &sys->TractorEquipID;
        if (*id == SUBOBJ_ID_NONE)
            return false;
        sys->TractorTargetWatcher.Set(nullptr);
        IObjRW* const owner = sys->TractorOwner->OwnerObject();
        return static_cast<IObjAffect*>(owner)->ToggleItem(id, false, NO_SOURCE_CLIENT) == 0;
    }

    // A larger ship takes only the loot within the range of its tractor beam.
    bool FliesToLoot(SystemManager* sys)
    {
        return (sys->SelfTarget.GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;
    }

    // [Fixes] npc_loot_scan_skips_unwanted.
    bool s_FixNpcLootScanSkipsUnwanted = true;
    // [Fixes] npc_loot_scan_skips_oversized.
    bool s_FixNpcLootScanSkipsOversized = true;

    const DecompExtended::Key LOOT_KEYS[] = {
        DecompExtended::Bool("Fixes", "npc_loot_scan_skips_unwanted",
                             &s_FixNpcLootScanSkipsUnwanted, true, DecompExtended::SIDE_SERVER,
                             "An NPC looking for loot skips crates it does not want or cannot "
                             "take, so it collects all wanted crates in range and the player "
                             "loses more loot. Off, as in the original, it stops at the first "
                             "such crate."),
        DecompExtended::Bool("Fixes", "npc_loot_scan_skips_oversized",
                             &s_FixNpcLootScanSkipsOversized, true, DecompExtended::SIDE_SERVER,
                             "An NPC looking for loot skips crates of which not a single unit "
                             "fits into its free hold. Off, as in the original, it can choose "
                             "such a crate, cannot pull it in and stays beside it."),
    };

    DecompExtended::Registration s_LootKeysRegistration(LOOT_KEYS);

    // The loot preference and the scan_for_cargo list of the personality decide.
    bool IsWantedLoot(IObjRW const* candidate, CLoot const* loot,
                      pub::AI::Personality::JobStruct const& job)
    {
        if (loot->CanAITractor() == 0)
            return false;

        int const kind = (int)loot->ContentsArch()->GetClassType();
        if (kind == Archetype::A_CLASS_COMMODITY)
        {
            if ((job.LootPreferenceMask & pub::AI::Personality::JobStruct::LOOT_PREF_COMMODITIES) == 0)
                return false;
            int const listCount = job.ScanForCargoCount;
            TradeGoodID goodID = NO_GOOD_ID;
            if (listCount > 0 && candidate->GetGoodID(goodID) == 0)
            {
                int goodIndex = 0;
                while (goodIndex < listCount && job.ScanForCargo[goodIndex] != (GameArchetypeID)goodID)
                    ++goodIndex;
                if (goodIndex >= listCount)
                    return false;
            }
        }
        else if (kind == Archetype::A_CLASS_REPAIR_KIT || kind == Archetype::A_CLASS_SHIELD_BATTERY)
        {
            if ((job.LootPreferenceMask & pub::AI::Personality::JobStruct::LOOT_PREF_POTIONS) == 0)
                return false;
        }
        else if ((job.LootPreferenceMask & pub::AI::Personality::JobStruct::LOOT_PREF_EQUIPMENT) == 0)
        {
            return false;
        }

        return loot->GetUnits() != 0;
    }

    // The tractor beam refuses a crate with the same test (CETractor::VerifyTarget).
    bool FitsIntoHold(CLoot const* loot, SystemManager const* sys)
    {
        CShip const* const ship = ObjectCast<CShip>(sys->OwnerObject()->Cobject(), CObject::CLASS_SHIP);
        return ship->GetCargoHoldRemaining() >= loot->ContentsArch()->Volume;
    }
} // namespace

// Retail: 0x062ce400
CLootBehavior::CLootBehavior()
    : CBehavior()
    , m_Move()
    , m_Face()
    , m_HasTractor(false)
    , m_TractorReach(0.0f)
    , m_TargetWatcher()
{
}

// Retail: 0x062ce550
bool CLootBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (ok)
    {
        m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
        m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    }

    m_TargetWatcher.Set(nullptr);
    m_HasTractor = false;
    m_TractorReach = 0.0f;

    EquipmentVal tractor;
    tractor.Value = 0.0f;
    tractor.EquipID = SUBOBJ_ID_NONE;
    IObjRW const* const ship = m_SysMgr->OwnerObject();
    if (ship->FindEquipment(&tractor.EquipID, 1, EQUIP_TYPE_TRACTOR) == 0)
    {
        m_HasTractor = true;
        if (m_SysMgr->OwnerObject()->GetEquipmentVal(tractor, tractor.EquipID,
                                                  EQUIP_VAL_RANGE, 0.0f) == 0)
        {
            m_TractorReach = (float)((double)tractor.Value * TRACTOR_REACH_FRACTION);
        }
    }
    return ok;
}

// Retail: 0x062ce660
void CLootBehavior::OnDisengage()
{
    m_TargetWatcher.Set(nullptr);
    m_Move.Commit();
    m_Face.Commit();
    (void)TractorRelease(m_SysMgr);
    CBehavior::OnDisengage();
}

// Not during a fight.
// Retail: 0x062ce6b0
int CLootBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    if (m_HasTractor && m_SysMgr->Targeting.GetAttackState() == TargetManager::ATTACK_STATE_COMBAT_OVER)
    {
        if (WatchedObject(m_TargetWatcher) == nullptr)
            (void)AcquireLootTarget();
        if (WatchedObject(m_TargetWatcher) != nullptr)
        {
            return BEHAVIOR_READINESS_SELECT;
        }
    }
    return BEHAVIOR_READINESS_NOT_READY;
}

// Retail: 0x062ce740
bool CLootBehavior::IsLootUnclaimed(IObjRW const* loot) const
{
    // loot must be a CLoot. Several NPCs can fly to loot with more than one unit.
    CLoot const* const lootObj = ObjectCast<CLoot>(loot->Cobject(), CObject::CLASS_LOOT);
    if (lootObj->GetUnits() > 1)
        return true;

    ScanList const* list = nullptr;
    (void)m_SysMgr->TargetList.GetOwnScanList(list, OBJ_SHIP_MASK);
    if (list == nullptr)
        return false;

    for (int index = 0; (unsigned)index < (unsigned)list->GetCount(); ++index)
    {
        IObjRW const* const other = WatchedObject(list->GetEntries()[index]);
        if (other == m_SysMgr->OwnerObject())
            continue;
        unsigned otherType = 0;
        other->GetType(otherType);
        if ((otherType & OBJ_SHIP_MASK) == 0)
            continue;
        CShip const* const otherShip = ObjectCast<CShip>(other->Cobject(), CObject::CLASS_SHIP);
        if (otherShip == nullptr)
            continue;
        IBehaviorManager const* const manager =
            const_cast<CShip*>(otherShip)->GetBehaviorInterface();
        if (manager == nullptr)
            continue;
        if (manager->GetCurrentBehaviorIndex() != BEHAVIOR_LOOT)
            continue;
        CLootBehavior const* const otherLoot =
            static_cast<CLootBehavior const*>(manager->GetBehaviorDispatchTable()[BEHAVIOR_LOOT]);
        if (WatchedObject(otherLoot->m_TargetWatcher) == loot)
            return false;
    }
    return true;
}

// Retail: 0x062ce870
bool CLootBehavior::AcquireLootTarget()
{
    SystemManager const* const sys = m_SysMgr;
    pub::AI::Personality::JobStruct const& job = sys->PersonalityData.JobParams;
    if (job.LootPreferenceMask == 0)
        return false;
    if (!OwnHoldHasRoom(sys))
        return false;

    Vector const& ownPos = sys->SelfTarget.Iface->GetTransform().translation;

    IObjRW const* best = nullptr;
    float bestDistance = FLT_MAX;
    ScanList const* list = nullptr;
    (void)sys->TargetList.GetOwnScanList(list, OBJ_LOOT);
    if (list == nullptr)
        return false;

    bool const skipUnwanted = s_FixNpcLootScanSkipsUnwanted;
    bool const fliesToLoot = FliesToLoot(m_SysMgr);
    for (int index = 0; (unsigned)index < (unsigned)list->GetCount(); ++index)
    {
        IObjRW const* const candidate = WatchedObject(list->GetEntries()[index]);
        unsigned candidateType = 0;
        candidate->GetType(candidateType);
        if ((candidateType & OBJ_LOOT) == 0)
            continue;

        CLoot const* const loot = ObjectCast<CLoot>(candidate->Cobject(), CObject::CLASS_LOOT);
        if (s_FixNpcLootScanSkipsOversized && !FitsIntoHold(loot, sys))
            continue;

        if (!IsWantedLoot(candidate, loot, job))
        {
            if (!skipUnwanted)
                break;
            continue;
        }
        if (!IsLootUnclaimed(candidate))
            continue;

        Vector const& lootPos = candidate->GetTransform().translation;
        double const distance = FastDistance(lootPos, ownPos);
        if (!fliesToLoot && distance >= m_TractorReach)
            continue;
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            best = candidate;
        }
    }

    m_TargetWatcher.Set(best);
    return best != nullptr;
}

// Retail: 0x062ceb50
int CLootBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
        return BEHAVIOR_UPDATE_ABORTED;
    IObjRW const* const loot = WatchedObject(m_TargetWatcher);
    if (loot == nullptr)
        return BEHAVIOR_UPDATE_FINISHED;

    SystemManager* const sys = m_SysMgr;
    if (!OwnHoldHasRoom(sys))
    {
        m_TargetWatcher.Set(nullptr);
        return BEHAVIOR_UPDATE_FINISHED;
    }

    if (!FliesToLoot(sys))
    {
        IObjRW const* const ship = sys->OwnerObject();
        double const distance = FastDistance(ship->GetPosition(), loot->GetPosition());
        if (distance < m_TractorReach)
        {
            m_Move.Commit();
            if (!TractorActivate(sys, loot))
                return BEHAVIOR_UPDATE_RUNNING;
        }
        m_TargetWatcher.Set(nullptr);
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // Flies into range, turns to the loot, then uses the tractor beam.
    m_Move.SetWatchObject(loot);
    m_Move.SetArrivalRange(m_TractorReach);
    if (m_Move.Update(m_DeltaTime) == IDEA_RESULT_DONE)
    {
        m_Move.Commit();
        m_Face.SetWatchObject(loot);
        // The result of the last update stays when the tractor beam starts.
        if (m_Face.Update(m_DeltaTime) == IDEA_RESULT_DONE && TractorActivate(sys, loot))
            return GetStatus();
    }
    else
    {
        m_Face.SetWatchObject(loot);
        m_Face.Update(m_DeltaTime);
    }
    return BEHAVIOR_UPDATE_RUNNING;
}

// Retail: 0x062cedd0
bool CLootBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    pub::AI::CDirectiveTractorBeamOp const* const op = static_cast<pub::AI::CDirectiveTractorBeamOp const*>(directiveOp);
    IObjRW const* const found = m_SysMgr->TargetList.FindVerifiedObject(op->TargetID);
    m_TargetWatcher.Set(found);
    if (WatchedObject(m_TargetWatcher) != nullptr)
    {
        m_DirectiveAccepted = true;
        return true;
    }
    m_DirectiveAccepted = false;
    return false;
}
