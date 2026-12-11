// The Loot behavior: picks the nearest collectable loot and flies to it to collect it.
//
// The class is declared in LootBehavior.h. It skips nearly empty containers already
// claimed by another ship's Loot behavior.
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

// Helpers local to this file.
namespace
{
    // Cobject() when its ObjectClass has all bits of mask, else null.
    CObject const* CObjectOfClass(IObjInspect const* obj, unsigned mask)
    {
        CObject const* const c = obj->Cobject();
        if (c != nullptr && ((unsigned)c->ObjectClass & mask) == mask)
            return c;
        return nullptr;
    }

    // The cargo-hold check the original inlines twice. True when the free fraction of the hold
    // exceeds 0.2.
    bool OwnHoldHasRoom(SystemManager* sys)
    {
        CShip const* const ship = static_cast<CShip const*>(CObjectOfClass(sys->OwnerObject(), CObject::CLASS_SHIP));
        // The owner is no ship when a mission script gives a solar a behavior manager; it has
        // no hold.
        if (ship == nullptr)
            return false;
        Archetype::CShipArchetype const* const arch = static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
        double fraction = 0.0;
        if ((double)arch->HoldSize > 0.0)
            fraction = (double)ship->GetCargoHoldRemaining() / arch->HoldSize;
        return fraction > 0.2;
    }

    // The fast inverse-square-root distance the original inlines twice: (dz*dz + dx*dx) + dy*dy
    // stays in double; only its float rounding seeds the estimate.
    double FastDistance(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - b.x;
        double const dy = (double)a.y - b.y;
        double const dz = (double)a.z - b.z;
        double const distSq = (dz * dz + dx * dx) + dy * dy;
        float const distSqF = (float)distSq;
        int const bits = BitCast<int>(distSqF);
        int const seedBits = 0x5f3759df - (bits >> 1);
        float const seed = BitCast<float>(seedBits);
        return ((1.5f - (((double)seed * seed) * distSq) * 0.5f) * seed) * distSq;
    }

    // Points the tractor at target through the owner ship's IObjAffect::TractorSingle, using
    // the system manager's tractor record (TractorOwner, TractorTargetWatcher, TractorEquipID).
    // Retail: 0x062ecd90
    bool TractorActivate(SystemManager* sys, IObjRW* target)
    {
        if (target == nullptr)
            return false;
        unsigned short const* const id = &sys->TractorEquipID;
        if (*id == SUBOBJ_ID_NONE)
            return false;
        IObjRW* const current = WatchedObject(sys->TractorTargetWatcher);
        if (current != nullptr && current->GetID() == target->GetID())
            return false;
        sys->TractorTargetWatcher.Set(target);
        IObjRW* const owner = sys->TractorOwner->OwnerObject();
        int const result = static_cast<IObjAffect*>(owner)->TractorSingle(id, WatchedObject(sys->TractorTargetWatcher), -1);
        return result == 0;
    }

    // Releases the tractor through IObjAffect::ToggleItem.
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
        return static_cast<IObjAffect*>(owner)->ToggleItem(id, false, -1) == 0;
    }

    // AcquireLootTarget skips a crate its pilot does not want and goes on with the scan
    // ([Fixes] npc_loot_scan_skips_unwanted); off, such a crate ends the scan.
    bool s_FixNpcLootScanSkipsUnwanted = false;

    const DecompExtended::CKey LOOT_KEYS[] = {
        DecompExtended::Bool("Fixes", "npc_loot_scan_skips_unwanted",
                             &s_FixNpcLootScanSkipsUnwanted, false, DecompExtended::SIDE_SERVER,
                             "The original ends an NPC's search for loot at the first crate its "
                             "pilot does not want or cannot take, so the wanted crates after it "
                             "in the scanner's list stay floating. On, only that crate is "
                             "skipped: NPCs with a tractor beam collect every wanted crate in "
                             "range, and the player loses more dropped loot to them."),
    };

    DecompExtended::CRegistration s_LootKeysRegistration(LOOT_KEYS);

    // Whether the pilot wants and can take the crate: it can be tractored, its kind is one the
    // loot preference names, a commodity is on the scan_for_cargo list when the personality has
    // one, and it holds something.
    bool IsWantedLoot(IObjRW* candidate, CLoot const* loot,
                      pub::AI::Personality::JobStruct const& job)
    {
        if (loot->CanAITractor() == 0)
            return false;

        int const kind = (int)loot->ContentsArch()->GetClassType();
        if (kind == Archetype::A_CLASS_COMMODITY)
        {
            // Commodities need LOOT_PREF_COMMODITIES and, when the personality lists goods
            // (ScanForCargoCount, ScanForCargo), the candidate's good among them.
            if ((job.LootPreferenceMask & pub::AI::Personality::JobStruct::LOOT_PREF_COMMODITIES) == 0)
                return false;
            int const listCount = job.ScanForCargoCount;
            unsigned goodID = 0;
            if (listCount > 0 && candidate->GetGoodID(goodID) == 0)
            {
                int goodIndex = 0;
                while (goodIndex < listCount && job.ScanForCargo[goodIndex] != goodID)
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

        return loot->GetUnits() != 0;
    }
} // namespace

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062ce400
CLootBehavior::CLootBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_HasTractor(0)             // the original leaves it unset until SetContext
    , m_TractorReach(0.0f)         // the original leaves it unset until SetContext
    , m_Flag16c(1)
    , m_Target{}
{
}

// Retail: 0x062ce4c0
CLootBehavior::~CLootBehavior()
{
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062ce550
bool CLootBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (ok)
    {
        m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
        m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    }

    // The rest runs whether or not the binder accepted the context.
    m_Target.Watcher.Set(nullptr);
    m_Target.Directed = 0;
    m_HasTractor = 0;
    m_TractorReach = 0.0f;

    // The equipment id starts as SUBOBJ_ID_NONE.
    EquipmentVal tractor;
    tractor.Value = 0.0f;
    tractor.EquipID = SUBOBJ_ID_NONE;
    IObjRW* const ship = m_SysMgr->OwnerObject();
    if (ship->FindEquipment(&tractor.EquipID, 1, EQUIP_TYPE_TRACTOR) == 0)  // tractor class
    {
        m_HasTractor = 1;
        if (m_SysMgr->OwnerObject()->GetEquipmentVal(tractor, tractor.EquipID,
                                                  EQUIP_VAL_RANGE, 0.0f) == 0)
        {
            // 0.75 as a double, rounded once.
            m_TractorReach = (float)((double)tractor.Value * 0.75);
        }
    }
    return ok;
}

// ----------------------------------------------------------------------------
// Only runs CBehavior::OnEngage; the original shares this body with CIdleBehavior.
// ----------------------------------------------------------------------------
// Retail: 0x062cd5d0
void CLootBehavior::OnEngage()
{
    CBehavior::OnEngage();
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062ce660
void CLootBehavior::OnDisengage()
{
    m_Target.Watcher.Set(nullptr);
    m_Target.Directed = 0;
    m_Move.Commit();
    m_Face.Commit();
    (void)TractorRelease(m_SysMgr);
    CBehavior::OnDisengage();
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062ce6b0
int CLootBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    // Only with a tractor and the target manager in ATTACK_STATE_COMBAT_OVER.
    if (m_HasTractor != 0 && m_SysMgr->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_COMBAT_OVER)
    {
        if (WatchedObject(m_Target.Watcher) == nullptr)
            (void)AcquireLootTarget(&m_Target);
        if (WatchedObject(m_Target.Watcher) != nullptr)
        {
            m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_SELECT;
            return m_Readiness;
        }
    }
    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_NOT_READY;
    return m_Readiness;
}

// ----------------------------------------------------------------------------
// False when another ship is currently looting this same loot.
// ----------------------------------------------------------------------------
// Retail: 0x062ce740
bool CLootBehavior::IsLootUnclaimed(IObjRW* loot)
{
    // No null test on the CLoot, as in the original: an object that is not loot faults. More
    // than one unit is never contested.
    CLoot const* const lootObj = static_cast<CLoot const*>(CObjectOfClass(loot, CObject::CLASS_LOOT));
    if (lootObj->GetUnits() > 1)
        return true;

    // Every ship-class object in the owner's scan list.
    ScanList const* list = nullptr;
    (void)m_SysMgr->Timers.GetOwnScanList(list, OBJ_SHIP_MASK);
    if (list == nullptr)
        return false;

    for (int index = 0; (unsigned)index < (unsigned)list->GetCount(); ++index)   // unsigned compare
    {
        IObjRW* const other = WatchedObject(list->GetEntries()[index]);
        if (other == m_SysMgr->OwnerObject())
            continue;
        unsigned otherType = 0;                                     // the original leaves it unset
        other->GetType(otherType);                                 // result unread
        if ((otherType & OBJ_SHIP_MASK) == 0)
            continue;
        CObject const* const otherShip = CObjectOfClass(other, CObject::CLASS_SHIP);
        if (otherShip == nullptr)
            continue;
        IBehaviorManager* const manager =
            const_cast<CEqObj*>(static_cast<CEqObj const*>(otherShip))->GetBehaviorInterface();
        if (manager == nullptr)
            continue;
        if (manager->GetCurrentBehaviorIndex() != BEHAVIOR_LOOT)                  // currently looting
            continue;
        // Its CLootBehavior (the dispatch table's BEHAVIOR_LOOT entry) chases this loot.
        CLootBehavior const* const otherLoot = static_cast<CLootBehavior const*>(manager->GetBehaviorDispatchTable()[16]);
        if (WatchedObject(otherLoot->m_Target.Watcher) == loot)
            return false;
    }
    return true;
}

// ----------------------------------------------------------------------------
// Pick the nearest unclaimed loot the personality wants.
// ----------------------------------------------------------------------------
// Retail: 0x062ce870
bool CLootBehavior::AcquireLootTarget(FLootTarget* slot)
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::JobStruct const& job = sys->PersonalityData.JobParams;
    if (job.LootPreferenceMask == 0)
        return false;
    if (!OwnHoldHasRoom(sys))
        return false;

    Vector const& ownPos = sys->SelfTarget.Iface->GetTransform().translation;

    IObjRW* best = nullptr;
    float bestDistance = 3.40282347e+38f;
    ScanList const* list = nullptr;
    (void)sys->Timers.GetOwnScanList(list, OBJ_LOOT);   // loot class
    if (list == nullptr)
        return false;

    bool const skipUnwanted = s_FixNpcLootScanSkipsUnwanted;
    for (int index = 0; (unsigned)index < (unsigned)list->GetCount(); ++index)
    {
        IObjRW* const candidate = WatchedObject(list->GetEntries()[index]);
        unsigned candidateType = 0;                                 // the original leaves it unset
        candidate->GetType(candidateType);
        if ((candidateType & OBJ_LOOT) == 0)
            continue;

        // A crate the pilot does not want ends the whole scan in the original, so every crate
        // after it is ignored; with [Fixes] npc_loot_scan_skips_unwanted only that crate is
        // skipped, as non-loot and claimed crates are.
        CLoot const* const loot = static_cast<CLoot const*>(CObjectOfClass(candidate, CObject::CLASS_LOOT));
        if (!IsWantedLoot(candidate, loot, job))
        {
            if (!skipUnwanted)
                break;
            continue;
        }
        if (!IsLootUnclaimed(candidate))
            continue;

        // The nearest wins; a tie keeps the earlier one.
        Vector const& lootPos = candidate->GetTransform().translation;
        double const distance = FastDistance(lootPos, ownPos);
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            best = candidate;
        }
    }

    // The slot watches the winner (or nothing), undirected.
    slot->Watcher.Set(best);
    slot->Directed = 0;
    return best != nullptr;
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062ceb50
int CLootBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    IObjRW* const loot = WatchedObject(m_Target.Watcher);
    if (loot == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    SystemManager* const sys = m_SysMgr;
    if (!OwnHoldHasRoom(sys))
    {
        m_Target.Watcher.Set(nullptr);
        m_Target.Directed = 0;
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // (x & OBJ_FIGHTER) | OBJ_FREIGHTER is never zero, so the block below (a distance gate on
    // m_TractorReach, then m_Move.Commit and TractorActivate, or the release exit) is
    // unreachable; as in the original, it is kept behind the same constant test.
    if ((((sys->SelfTarget.GetFlags() & OBJ_FIGHTER) | OBJ_FREIGHTER)) == 0)
    {
        IObjRW* const ship = sys->OwnerObject();
        double const distance = FastDistance(ship->GetPosition(), loot->GetPosition());
        if (distance < m_TractorReach)
        {
            m_Move.Commit();
            if (!TractorActivate(sys, loot))
            {
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return BEHAVIOR_UPDATE_RUNNING;
            }
        }
        m_Target.Watcher.Set(nullptr);
        m_Target.Directed = 0;
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // Fly within tractor reach, then face the loot and tractor it in.
    m_Move.SetWatchObject(loot);
    m_Move.SetArrivalRange(m_TractorReach);
    if (m_Move.Update(m_DeltaTime) == IDEA_RESULT_DONE)
    {
        m_Move.Commit();
        m_Face.SetWatchObject(loot);
        if (m_Face.Update(m_DeltaTime) == IDEA_RESULT_DONE && TractorActivate(sys, loot))
            return BEHAVIOR_UPDATE_FINISHED;                                               // m_UpdateResult not written
    }
    else
    {
        m_Face.SetWatchObject(loot);
        m_Face.Update(m_DeltaTime);
    }
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062cedd0
bool CLootBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    pub::AI::CDirectiveTractorBeamOp const* const op = static_cast<pub::AI::CDirectiveTractorBeamOp const*>(directiveOp);
    IObjRW* const found = m_SysMgr->Timers.FindVerifiedObject(&op->TargetID);
    m_Target.Watcher.Set(found);
    if (WatchedObject(m_Target.Watcher) != nullptr)
    {
        m_Target.Directed = 1;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_Flag16c = op->Field10;
    return false;
}
