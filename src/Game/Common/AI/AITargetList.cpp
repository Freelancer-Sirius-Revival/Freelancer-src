// The objects near an AI ship, and the closest hostile one among them. AITarget keeps the values of
// one object.
//
// Declared in SystemManager.h.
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

// Retail: 0x062d09b0
void AITarget::Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface)
{
    AttitudeRefIface = const_cast<IObjInspect*>(newAttitudeRef);
    Iface = const_cast<IObjInspect*>(newIface);
    AttitudeValid = 0;
    FlagsValid = 0;
    m_PositionValid = false;
}

// Retail: 0x062c47c0
void AITarget::ReadPosition()
{
    if (m_PositionValid)
        return;
    m_PositionValid = true;
    Iface->GetPhysicalRadius(m_Radius, m_Position);
}

Vector const& AITarget::Position()
{
    ReadPosition();
    return m_Position;
}

float AITarget::Radius()
{
    ReadPosition();
    return m_Radius;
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
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                CachedAttitude, otherIface, CachedReverseAttitude);
            if (result != 0)
            {
                CachedAttitude = 0.0f;
                CachedReverseAttitude = 0.0f;
            }
        }

        AttitudeValid = 1;
    }

    *outAttitude = CachedAttitude;
    *outReverseAttitude = CachedReverseAttitude;
}

// Retail: 0x062e6070
float GetAITargetEffectiveRadius(AITarget* target)
{
    float const radius = target->Radius();

    float atmosphereRange = 0.0f;
    target->Iface->GetAtmosphereRange(atmosphereRange);

    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// Helpers local to this file.
namespace
{
    IObjInspect* RecoverObjInspect(CWatchable const* watched)
    {
        return ObjRwFromWatchable(watched);
    }

    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    float const HOSTILE_ATTITUDE_LOOSE = -0.2f;
    unsigned const SCAN_TYPE_MASK = OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK;
    unsigned const SHIP_TYPE_MASK = OBJ_SHIP_MASK;
    // In metres. An object further away is not found.
    float const MAX_CONSIDERED_DISTANCE = 100000.0f;
} // namespace

AITargetList* GetAITargetList(SystemManager* sys)
{
    return &sys->Timers;
}

// Retail: 0x062e77e0
void SystemManagerTimerTable::ResetAITargetList()
{
    m_Built = 0;
    m_Targets.clear();
}

// Fills the list from the scanner. With m_KeepCache a list that exists stays as it is.
// Retail: 0x062e7580
std::vector<AITarget>& SystemManagerTimerTable::BuildAITargetList()
{
    if (m_KeepCache == 0)
    {
        m_Targets.clear();
    }

    if (m_Built != 0 && m_KeepCache != 0)
    {
        return m_Targets;
    }

    SystemManager* const sys = m_Owner;
    m_Built = 1;

    ScanList const* list = nullptr;

    IObjInspect* const ownerObj = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObj == nullptr)
    {
        return m_Targets;
    }

    EquipStatus status;
    status.Flags = 0;
    status.EquipFlags = 0;
    ownerObj->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
    {
        return m_Targets;
    }

    IObjInspect* const ownerObjAgain = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObjAgain->GetScanlist(list, SCAN_TYPE_MASK, m_KeepCache != 0) != 0)
    {
        return m_Targets;
    }

    m_Targets.reserve((std::size_t)list->GetCount());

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
        local.FlagsValid = 1;
        if ((local.CachedFlags & SCAN_TYPE_MASK) == 0)
        {
            continue;
        }

        m_Targets.push_back(local);
    }

    return m_Targets;
}

// Retail: 0x062e7820
float SystemManagerTimerTable::GetClosestTrailingShipDistance()
{
    float best = FLT_MAX;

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

        // Only ships that target this one.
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

        Vector const& targetPos = target.Position();
        Vector const& ownPos = ownerElem->Position();
        double const dx = (double)targetPos.x - ownPos.x;
        double const dy = (double)targetPos.y - ownPos.y;
        double const dz = (double)targetPos.z - ownPos.z;
        double const distanceSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = CmnAiSteer::InlineFastLength(distanceSq);

        if (distance < best)
        {
            best = (float)distance;
        }
    }

    return best;
}

// A maxClearance below 0 is no limit.
// Retail: 0x062e8280
IObjInspect* SystemManagerTimerTable::FindClosestHostileTarget(float maxClearance)
{
    IObjInspect* bestIface = nullptr;
    float bestDistance = MAX_CONSIDERED_DISTANCE;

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

        if (!(maxClearance < 0.0f))
        {
            if (!(GetInterceptClearance(ownerElem, &target) < maxClearance))
            {
                continue;
            }
        }

        double const distance = Distance3(&ownerPosition, &target.Position());
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            bestIface = target.Iface;
        }
    }

    return bestIface;
}
