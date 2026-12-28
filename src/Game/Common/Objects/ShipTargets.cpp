// CShip: the target of a ship, the point to aim at, and the search for the next enemy or target.
//
// Retail: Common.dll, Common\CShip.cpp.

#include "Common/Object.h"
#include "Common/ELauncher.h"
#include "Common/Hierarchy.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"
#include "ObjectInternal.h"
#include "Common/IObjDB.h"
#include "Common/Spatial.h"

#include <cmath>

// Settings of this file.
namespace
{
    float s_HostileAttitude = -0.6f;

    const DecompExtended::Key SHIP_TARGET_KEYS[] = {
        DecompExtended::Float("Targeting", "hostile_attitude", &s_HostileAttitude, -0.6f,
                            DecompExtended::SIDE_CLIENT, "attitude (-1 to 1)",
                            "Highest attitude towards the player that the closest, next and "
                            "previous enemy target keys count as an enemy. Multiplayer "
                            "advantage: the keys also pick less hostile objects.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_ShipTargetKeysRegistration(SHIP_TARGET_KEYS);
} // namespace

// Constants local to this file.
namespace
{
    constexpr float ENEMY_SEARCH_FAR = 1.0e9f;
    constexpr float ENEMY_SEARCH_NEAR = -1.0f;
} // namespace

// Retail: 0x062b1480
bool CShip::GetTgtLeadFirePos(Vector& outPos) const
{
    IObjRW const* const targetObj = m_Target.Get();
    if (targetObj != nullptr)
    {
        IObjInspect const* const targetInspect = targetObj;
        return GetTgtLeadFirePos(targetInspect, outPos);
    }
    return GetTgtLeadFirePos(nullptr, outPos);
}

// Retail: 0x062b2300
unsigned short CShip::GetSubTarget() const
{
    return m_SubTargetIndex;
}

// Retail: 0x062b23c0
IObjRW* CShip::GetTarget() const
{
    return m_Target.Get();
}

// A ship keeps a list of the ships that target it.
// Retail: 0x062b23e0
void CShip::SetTarget(IObjRW* newTarget)
{
    if (m_Target.Get() == newTarget)
        return;

    IObjRW const* const oldTarget = m_Target.Get();
    if (oldTarget != nullptr)
    {
        CObject* const oldObj = const_cast<CObject*>(oldTarget->Cobject());
        if (oldObj != nullptr && IsObjectClass(oldObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(oldObj)->NotifySetTarget(this, false);
    }

    if (newTarget != nullptr)
    {
        CObject* const newObj = const_cast<CObject*>(newTarget->Cobject());
        if (newObj != nullptr && IsObjectClass(newObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(newObj)->NotifySetTarget(this, true);
    }

    m_Target.Watch(newTarget);
}

// The attitude of the other object counts.
// Retail: 0x062b1b70
bool CShip::IsEnemy(IObjInspect const* otherInspect) const
{
    CObject const* const delegate = otherInspect->Cobject();
    if (delegate == nullptr)
        return false;
    if (!IsObjectClass(delegate, CObject::CLASS_EQ_OBJ))
        return false;

    int const thisVibeID = GetVibe();
    int const otherVibeID = static_cast<CEqObj const*>(delegate)->GetVibe();
    float attitude;
    VibeResult const result = Reputation::Vibe::AttitudeTowards(otherVibeID, thisVibeID, attitude);
    if (result != VIBE_RESULT_OK)
        return false;

    return attitude <= s_HostileAttitude;
}

// All ships in the list count, hostile or not.
// Retail: 0x062b24a0
int CShip::GetTargetedEnemyCount() const
{
    int count = 0;
    for (SimpleWatcher const& watcher : m_Targeters)
    {
        if (watcher.Get() != nullptr)
            ++count;
    }
    return count;
}

// The subtarget must still be a part of the target.
// Retail: 0x062b1190
void CShip::VerifyTarget()
{
    IObjRW const* const targetObj = m_Target.Get();
    if (targetObj == nullptr)
    {
        m_SubTargetIndex = SUBOBJ_ID_NONE;
        return;
    }
    if (m_SubTargetIndex == SUBOBJ_ID_NONE)
        return;

    long subInst = INVALID_INSTANCE_INDEX;
    CObject const* const obj = targetObj->Cobject();
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        subInst = static_cast<CEqObj const*>(obj)->SubObjIDToInst(m_SubTargetIndex);

    if (!IsDescendant(targetObj->GetIndex(), subInst))
        m_SubTargetIndex = SUBOBJ_ID_NONE;
}

// Without a solution the position of the target. True if the point is in range.
// Retail: 0x062b1290
bool CShip::GetTgtLeadFirePos(IObjInspect const* targetInspect, Vector& outPos) const
{
    if (targetInspect == nullptr)
        return false;

    bool lead = false;
    ShipGunStats const& stats = GetGunStats();
    float rangeSq = 0.0f;

    if (stats.ActiveGunCount > 0)
    {
        Vector const targetVelocity = targetInspect->GetVelocity();
        Vector targetPos;
        if (targetInspect->GetSubObjCenterOfMass(m_SubTargetIndex, targetPos) != 0)
            targetPos = targetInspect->GetCenterOfMass();

        Vector relPos;
        relPos.x = (float)((double)targetPos.x - m_Transform.translation.x);
        relPos.y = (float)((double)targetPos.y - m_Transform.translation.y);
        relPos.z = (float)((double)targetPos.z - m_Transform.translation.z);
        Vector const shipVelocity = GetVelocity();
        Vector relVel;
        relVel.x = (float)((double)targetVelocity.x - shipVelocity.x);
        relVel.y = (float)((double)targetVelocity.y - shipVelocity.y);
        relVel.z = (float)((double)targetVelocity.z - shipVelocity.z);
        float time = 0.0f;

        if (CEGun::ComputeTimeToTgt(relPos, relVel, stats.AvgMuzzleVelocity, time))
        {
            float const leadZ = (float)((double)relVel.z * time);
            outPos.x = (float)((double)relVel.x * time + targetPos.x);
            outPos.y = (float)((double)relVel.y * time + targetPos.y);
            outPos.z = (float)((double)leadZ + targetPos.z);
            lead = true;
        }

        rangeSq = (float)((double)stats.MaxMunitionRange * stats.MaxMunitionRange);
    }
    else if (stats.ActiveMissileCount > 0)
    {
        rangeSq = (float)((double)stats.MaxActiveMissileRange * stats.MaxActiveMissileRange);
    }

    if (!lead)
        outPos = targetInspect->GetPosition();

    double const dx = (double)outPos.x - m_Transform.translation.x;
    double const dy = (double)outPos.y - m_Transform.translation.y;
    double const dz = (double)outPos.z - m_Transform.translation.z;
    double const distSq = dz * dz + dy * dy + dx * dx;
    return distSq < rangeSq;
}

// Only fighters and freighters count.
// Retail: 0x062b24d0
void CShip::NotifySetTarget(CShip* targetShip, bool isTarget)
{
    // targetShip is the ship that has or had this one as its target.
    if ((targetShip->m_TypeBits & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return;
    WorldObjectID const targeterID = targetShip->GetID();

    if (isTarget)
    {
        for (SimpleWatcher& watcher : m_Targeters)
        {
            if (watcher.Get() == nullptr)
            {
                watcher.Watch(targetShip);
                return;
            }
        }
        SimpleWatcher const temp(targetShip);
        m_Targeters.push_back(temp);
        return;
    }

    for (SimpleWatcher& watcher : m_Targeters)
    {
        CSimple const* const existing = watcher.Get();
        if (existing != nullptr && existing->GetID() == targeterID)
            watcher.Set(nullptr);
    }
}

// Retail: 0x062b22f0
void CShip::SetSubTarget(unsigned short subTargetID)
{
    m_SubTargetIndex = subTargetID;
}

// Helpers local to this file.
namespace
{
    double RoundedDistance(Vector const& to, Vector const& from)
    {
        float const x = (float)((double)to.x - from.x);
        float const y = (float)((double)to.y - from.y);
        float const z = (float)((double)to.z - from.z);
        double const sum = (double)y * y + (double)z * z + (double)x * x;
        return sqrt(sum);
    }

    double UnroundedDistance(Vector const& to, Vector const& from)
    {
        double const dx = (double)to.x - from.x;
        double const dy = (double)to.y - from.y;
        double const dz = (double)to.z - from.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }
} // namespace

IObjRW* CShip::HostileScanCandidate(BaseWatcher const& entry)
{
    IObjRW* const candidate = WatchedObject(entry);
    if (candidate == nullptr || !IsEnemy(candidate) || candidate->IsDying())
        return nullptr;
    return candidate;
}

// After the farthest enemy comes the nearest.
// Retail: 0x062b1bf0
IObjRW* CShip::NextEnemy()
{
    IObjRW* best = nullptr;
    float minAbove = ENEMY_SEARCH_FAR;
    float currentDist = ENEMY_SEARCH_NEAR;

    IObjRW const* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsEnemy(targetObj))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_Transform.translation));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
            if (candidate == nullptr)
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_Transform.translation);
            if (dist < minAbove && dist > currentDist)
            {
                minAbove = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    if (scanner == nullptr)
        return nullptr;
    float nearest = ENEMY_SEARCH_FAR;
    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
        if (candidate == nullptr)
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_Transform.translation);
        if (dist < nearest)
        {
            nearest = (float)dist;
            best = candidate;
        }
    }
    return best;
}

// After the nearest enemy comes the farthest.
// Retail: 0x062b1f70
IObjRW* CShip::PreviousEnemy()
{
    IObjRW* best = nullptr;
    float maxBelow = ENEMY_SEARCH_NEAR;
    float currentDist = ENEMY_SEARCH_FAR;

    IObjRW const* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsEnemy(targetObj))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_Transform.translation));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
            if (candidate == nullptr)
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_Transform.translation);
            if (dist > maxBelow && dist < currentDist)
            {
                maxBelow = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    if (scanner == nullptr)
        return nullptr;
    float farthest = ENEMY_SEARCH_NEAR;
    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
        if (candidate == nullptr)
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_Transform.translation);
        if (dist > farthest)
        {
            farthest = (float)dist;
            best = candidate;
        }
    }
    return best;
}

// Retail: 0x062b1a40
IObjRW* CShip::NextTarget(bool reverse)
{
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr)
        return nullptr;
    int const count = scanner->Scans.GetCount();
    if (count < 1)
        return nullptr;

    int current = -1;
    if (m_Target.Get() != nullptr)
    {
        for (int i = 0; i < count; ++i)
        {
            if (m_Target.Get() == WatchedObject(scanner->Scans.GetEntries()[i]))
            {
                current = i;
                break;
            }
        }
    }

    int const step = reverse ? -1 : 1;
    int index = current;
    for (int steps = 0; steps < count; ++steps)
    {
        index += step;
        if (index < 0)
            index = count - 1;
        else if (index >= count)
            index = 0;
        if (index < 0 || index >= count || index == current)
            continue;

        IObjRW const* const candidate = WatchedObject(scanner->Scans.GetEntries()[index]);
        if (candidate == nullptr)
            continue;
        // A dynamic asteroid or an equipment object has no type.
        CObject const* const obj = candidate->Cobject();
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE);
        if (simple == nullptr)
            continue;
        if (simple->GetType() == 0 || simple->GetType() == OBJ_ASTEROID)
            continue;
        return WatchedObject(scanner->Scans.GetEntries()[index]);
    }
    return nullptr;
}

// Retail: 0x062b2310
long CShip::GetRenderableSubtarget() const
{
    IObjRW const* const targetObj = m_Target.Get();
    if (targetObj == nullptr || m_SubTargetIndex == SUBOBJ_ID_NONE)
        return INVALID_INSTANCE_INDEX;
    CObject const* const obj = targetObj->Cobject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return INVALID_INSTANCE_INDEX;
    return static_cast<CEqObj const*>(obj)->SubObjIDToInst(m_SubTargetIndex);
}
