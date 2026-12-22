// The AI's list of hostile candidate targets (building it from the scan list and finding the
// closest hostile or trailing ship in it) and AITarget, the AI's cached record of one target.
//
// The list functions are members of SystemManagerTimerTable; the class
// write-up is in AITargetList.h. AITarget is declared in Common/SystemManager.h; its init, position and flag refresh, cached
// attitude range and effective radius are defined here.
//
// Retail: Common.dll.

#include "AITargetList.h"

#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "AISteerInternal.h"

#include <cfloat>
#include <cstring>
#include <new>

// Sets the attitude reference and the target interface and clears the four cache guards.
// Retail: 0x062d09b0
void AITarget::Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface)
{
    AttitudeRefIface = const_cast<IObjInspect*>(newAttitudeRef);
    Iface = const_cast<IObjInspect*>(newIface);
    AttitudeValid = 0;
    FlagsValid = 0;
    PosValid = 0;
    CornersValid = 0;
}

// Raises PosValid before the call, unlike GetFlags, which raises FlagsValid after it: a
// re-entrant call would see a different guard state.
// Retail: 0x062c47c0
void AITarget::RefreshPos()
{
    if (PosValid != 0)
        return;
    PosValid = 1;
    Iface->GetPhysicalRadius(CachedRadius, CachedPos);
}

// Retail: 0x062ca1b0
unsigned AITarget::GetFlags()
{
    if (FlagsValid == 0)
    {
        Iface->GetType(CachedFlags);
        FlagsValid = 1;
    }
    return CachedFlags;
}

// The attitude pair towards the target (CachedAttitude, CachedReverseAttitude), queried on
// first use and cached.
// Retail: 0x062e6a80
void AITarget::GetCachedAttitudes(float* outAttitude, float* outReverseAttitude)
{
    if (AttitudeValid == 0)
    {
        IObjInspect* const refIface = AttitudeRefIface;
        IObjInspect* const otherIface = Iface;

        CachedAttitude = 0.0f;
        CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && otherIface != nullptr)
        {
            // 0 on success.
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                CachedAttitude, otherIface, CachedReverseAttitude);
            if (result != 0)
            {
                // Both are zeroed again on failure.
                CachedAttitude = 0.0f;
                CachedReverseAttitude = 0.0f;
            }
        }

        AttitudeValid = 1; // regardless of success/failure
    }

    *outAttitude = CachedAttitude;
    *outReverseAttitude = CachedReverseAttitude;
}

// The larger of the target's physical radius and its atmosphere range.
// Retail: 0x062e6070
float GetAITargetEffectiveRadius(AITarget* target)
{
    target->RefreshPos();

    // Read before the atmosphere range query.
    float const radius = target->CachedRadius;

    // Pre-zeroed, so a failing GetAtmosphereRange (result ignored) yields 0.0f.
    float atmosphereRange = 0.0f;
    target->Iface->GetAtmosphereRange(atmosphereRange);

    // Equal and unordered return the radius.
    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// Helpers local to this file.
namespace
{
    // A BaseWatcher stores its target's CWatchable sub-object; this is the object that holds it,
    // or null.
    IObjInspect* RecoverObjInspect(CWatchable const* watched)
    {
        return ObjRwFromWatchable(watched);
    }

    // The owner's own AITarget record (SystemManager::SelfTarget).
    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    float const HOSTILE_ATTITUDE_LOOSE = -0.2f;
    // The object-type mask SystemManagerTimerTable::BuildAITargetList scans and filters with
    // (0x7FFFFF minus bit 0x200).
    unsigned const SCAN_TYPE_MASK = OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK;
    // The narrower "ship-ish" mask both scan loops re-test each candidate against.
    unsigned const SHIP_TYPE_MASK = OBJ_SHIP_MASK;
    // SystemManagerTimerTable::FindClosestHostileTarget's seed distance.
    float const MAX_CONSIDERED_DISTANCE = 100000.0f;
} // namespace

AITargetList* GetAITargetList(SystemManager* sys)
{
    // AITargetList is the owner's SystemManagerTimerTable.
    return &sys->Timers;
}

// Retail: 0x062e77e0
void SystemManagerTimerTable::ResetAITargetList()
{
    m_Built = 0;
    m_Targets.clear();
}

// Builds the list of hostile candidates from the owner's scan list and returns it. A list
// kept between calls (m_KeepCache) is built once; any other list is rebuilt on every call.
// Retail: 0x062e7580
std::vector<AITarget>& SystemManagerTimerTable::BuildAITargetList()
{
    // A non-persistent list is thrown away before anything else.
    if (m_KeepCache == 0)
    {
        m_Targets.clear();
    }

    // A persistent list that has already been built stands.
    if (m_Built != 0 && m_KeepCache != 0)
    {
        return m_Targets;
    }

    SystemManager* const sys = m_Owner;
    m_Built = 1;

    // Zeroed, then filled by GetScanlist.
    ScanList const* list = nullptr;

    IObjInspect* const ownerObj = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObj == nullptr)
    {
        return m_Targets;
    }

    // Only the two flag fields are cleared. The only bit read here,
    // EQUIP_STATUS_FLAG_DESTROYED, is among them.
    EquipStatus status;
    status.Flags = 0;
    status.EquipFlags = 0;
    ownerObj->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
    {
        return m_Targets;
    }

    // The watcher is read again.
    IObjInspect* const ownerObjAgain = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObjAgain->GetScanlist(list, SCAN_TYPE_MASK, m_KeepCache != 0) != 0)
    {
        return m_Targets;
    }

    m_Targets.reserve((std::size_t)list->GetCount());

    // One pass over the scanner's result table; the count is re-read every iteration.
    for (int index = 0; index < list->GetCount(); ++index)
    {
        IObjInspect* const candidate = RecoverObjInspect(list->GetEntries()[index].Target());
        if (candidate == nullptr)
        {
            continue;
        }

        AITarget local = {};
        local.AttitudeRefIface = RecoverObjInspect(m_Owner->Watcher.Target());
        local.Iface = candidate;

        candidate->GetType(local.CachedFlags);
        local.FlagsValid = 1;   // set before the filter test
        if ((local.CachedFlags & SCAN_TYPE_MASK) == 0)
        {
            continue;
        }

        m_Targets.push_back(local);
    }

    return m_Targets;
}

// The body of IBehaviorManager::GetClosestTrailingShip.
// Retail: 0x062e7820
float SystemManagerTimerTable::GetClosestTrailingShipDistance()
{
    // Returned unchanged when nothing qualifies.
    float best = FLT_MAX;

    // The list is reached through the owner, not through `this`.
    std::vector<AITarget>& targets = m_Owner->Timers.BuildAITargetList();
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = OwnerElementOf(sys);

    for (AITarget& target : targets)
    {
        if ((target.GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        if (target.Iface->IsPlayer())
        {
            continue;
        }

        IObjRW* candidateTarget = nullptr;
        target.Iface->GetTarget(candidateTarget);
        if (candidateTarget == nullptr)
        {
            continue;
        }

        // Equal ids mean the candidate is currently targeting us.
        unsigned const ownerID = ownerElem->Iface->GetID();
        unsigned const candidateTargetID = candidateTarget->GetID();
        if (candidateTargetID != ownerID)
        {
            continue;
        }

        if (!IsTargetCoAlignedAndBehind(&target, ownerElem, 0.0f))
        {
            continue;
        }

        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        if (!(attitude <= HOSTILE_ATTITUDE_LOOSE))
        {
            continue;
        }

        ownerElem->RefreshPos();
        target.RefreshPos();

        // The fast inverse square root with one Newton step: everything
        // stays in x87 precision except the input to the bit trick.
        double const dx = (double)target.CachedPos.x - ownerElem->CachedPos.x;
        double const dy = (double)target.CachedPos.y - ownerElem->CachedPos.y;
        double const dz = (double)target.CachedPos.z - ownerElem->CachedPos.z;
        double const distanceSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = CmnAiSteer::InlineFastLength(distanceSq);

        // Only strictly less is taken.
        if (distance < best)
        {
            best = (float)distance;
        }
    }

    return best;
}

// Builds the list through `this`, unlike GetClosestTrailingShipDistance.
// Retail: 0x062e8280
IObjInspect* SystemManagerTimerTable::FindClosestHostileTarget(float maxClearance)
{
    IObjInspect* bestIface = nullptr;
    // Anything farther than 100000 is never returned.
    float bestDistance = MAX_CONSIDERED_DISTANCE;

    // The owner's own position is fetched before the list is (re)built.
    IObjInspect* const ownerObj = RecoverObjInspect(m_Owner->Watcher.Target());
    Vector ownerPosition;
    GetIfacePositionOrZero(&ownerPosition, ownerObj);

    std::vector<AITarget>& targets = BuildAITargetList();
    AITarget* const ownerElem = OwnerElementOf(m_Owner);

    for (AITarget& target : targets)
    {
        if ((target.GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        if (!(attitude <= HOSTILE_ATTITUDE))
        {
            continue;
        }

        // A negative maxClearance skips the clearance gate ("nearest hostile at any range").
        if (!(maxClearance < 0.0f))
        {
            if (!(GetInterceptClearance(ownerElem, &target) < maxClearance))
            {
                continue;
            }
        }

        target.RefreshPos();

        // The unrounded result of Distance3 is compared (strictly less) and
        // rounded to float only when taken.
        double const distance = Distance3(&ownerPosition, &target.CachedPos);
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            bestIface = target.Iface;
        }
    }

    return bestIface;
}
