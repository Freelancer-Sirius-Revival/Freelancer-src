// ScanList and CEScanner.
//
// Retail: Common.dll, class CEScanner.

#include "Common/Equip.h"
#include "Common/Geometry.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Solar.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    const float SCANNER_ONE = 1.0f;

    // A scanner on a solar that does not move leaves out the solars and the asteroids.
    constexpr unsigned SCAN_TYPES = OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_GUIDED |
                                    OBJ_MINE | OBJ_LOOT | OBJ_ASTEROID;

    bool s_AlwaysScan = false;

    const DecompExtended::Key SCANNER_KEYS[] = {
        DecompExtended::Bool("Scanner", "always_scan", &s_AlwaysScan, false, DecompExtended::SIDE_BOTH,
                           "Every ship's scanner updates its contacts each tick, also on NPC "
                           "ships and ships updated in reduced form, so NPC countermeasure "
                           "droppers see missiles. Costs one range query per ship and tick."),
    };

    DecompExtended::Registration s_ScannerKeysRegistration(SCANNER_KEYS);

    const CWatchable* ScannerWatchableOf(const IObjRW* obj)
    {
        return obj;
    }
} // namespace

// Retail: 0x062c2610
ScanList::ScanList()
    : m_Count(0)
    , m_Capacity(ENTRY_CAPACITY)
{
}

// The entries keep watching their objects until they are overwritten.
// Retail: 0x062c2660
void ScanList::Reset()
{
    m_Count = 0;
    m_Capacity = ENTRY_CAPACITY;
}

// Retail: 0x062c2680
bool ScanList::Add(const IObjRW* obj)
{
    if (m_Count >= m_Capacity)
        return false;
    int index = m_Count;
    ++m_Count;
    m_Entries[index].Set(ScannerWatchableOf(obj));
    return true;
}

// Retail: 0x062c26c0
void ScanList::Remove(const IObjRW* obj)
{
    int writeIndex = 0;
    for (int readIndex = 0; readIndex < m_Count; ++readIndex)
    {
        const CWatchable* watched = m_Entries[readIndex].Target();
        const IObjRW* watchedOwner = (watched != nullptr)
            ? const_cast<IObjRW*>(static_cast<const IObjRW*>(watched))
            : nullptr;
        if (watchedOwner != obj)
        {
            m_Entries[writeIndex].Set(ScannerWatchableOf(watchedOwner));
            ++writeIndex;
        }
    }
    m_Count = writeIndex;
}

// Solars come from the spatial partition, the other types from a walk over all objects. The filter
// decides about each object. Returns the number of new entries.
// Retail: 0x062c2720
int ScanList::AddInRange(const Vector& pos, float range, IObjDB* db, unsigned typeMask,
                           CFilter* filt)
{
    float rangeSq = range * range;
    int added = 0;

    if (typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK)
    {
        ISpatialPartition* bucket = db->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere sphere;
            sphere.center = pos;
            sphere.radius = range;
            SpatialQueryResult query;

            if (bucket->QuerySphere(&sphere, &query) != 0)
            {
                for (unsigned index = 0; index < query.Count; ++index)
                {
                    if (m_Count >= m_Capacity)
                        break;
                    const IObjRW* candidate = static_cast<IObjRW*>(query.Items[index]);
                    if (!filt->AddObj(candidate))
                        continue;
                    Add(candidate);
                    ++added;
                }
            }
        }
    }

    ObjDBCursor iterState(typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK);

    const IObjRW* candidate = db->GetNext(&iterState);
    while (candidate != nullptr)
    {
        const Vector* candPos = &candidate->GetPosition();

        double dx = (double)candPos->x - pos.x;
        double dy = (double)candPos->y - pos.y;
        double dz = (double)candPos->z - pos.z;
        double distSq = (dx * dx + dy * dy) + dz * dz;
        if (distSq < rangeSq)
        {
            if (m_Count >= m_Capacity)
                return added;
            if (filt->AddObj(candidate))
            {
                Add(candidate);
                ++added;
            }
        }

        candidate = db->GetNext(&iterState);
    }

    return added;
}

// Helpers local to this file.
namespace
{
    bool OwnerIsStaticSolar(const CEqObj* owner)
    {
        if (owner == nullptr)
            return false;
        if (!IsObjectClass(owner, CObject::CLASS_SOLAR))
            return false;
        return !static_cast<const CSolar*>(owner)->IsDynamic();
    }
} // namespace

// Retail: 0x0629f4e0
CEScanner::CEScanner(CEqObj* ownerObj, unsigned short equipID, const Archetype::CScannerArchetype* archObj,
                     bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_SCANNER, ownerObj, equipID, archObj, missionFlag)
{
    CachedTypeMask = 0;
    CEquip::Activate(true);
}

// Retail: 0x0629f590
CEScanner::~CEScanner()
{
    CEquip::Destroy();
}

// A type without a hit counts as scanned, too.
// Retail: 0x0629f630
void CEScanner::ScanForTypes(unsigned typeMask)
{
    if (!IsFunctioning())
        return;
    if (m_Owner->GetObjectDatabase() == nullptr)
        return;

    unsigned effectiveMask = typeMask;
    if (OwnerIsStaticSolar(m_Owner))
        effectiveMask = typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK & ~OBJ_ASTEROID;

    const unsigned newTypes = effectiveMask & ~CachedTypeMask;

    Scans.AddInRange(m_Owner->GetPosition(), GetRadarRange(), m_Owner->GetObjectDatabase(), newTypes, this);
    CachedTypeMask |= newTypes;
}

// Retail: 0x0629f6d0
void CEScanner::ClearCache()
{
    Scans.Reset();
    CachedTypeMask = 0;
}

// The list is made new in every tick.
// Retail: 0x0629f6f0
bool CEScanner::Update(float dt, unsigned flags)
{
    ClearCache();
    if (s_AlwaysScan || (flags & CObject::NO_SCANNER) == 0)
        ScanForTypes(SCAN_TYPES);
    return CEquip::Update(dt, flags);
}

// The range of the owner has been tested already. Interference at the object can make it shorter.
// Retail: 0x0629f7c0
bool CEScanner::AddObj(const IObjRW* obj)
{
    if (obj->GetID() == m_Owner->GetID())
        return false;
    if (!obj->IsTargetable())
        return false;

    const float targetInterference = obj->GetScannerInterference();
    const double ownerInterference = m_Owner->GetScannerInterference();
    if (ownerInterference >= targetInterference)
        return true;

    const float range = (float)(((double)SCANNER_ONE - targetInterference) *
                                          ScannerArch()->RadarRange);
    const Vector& objPos = obj->GetPosition();
    const Vector& ownerPos = m_Owner->GetPosition();
    const double dx = (double)objPos.x - ownerPos.x;
    const double dy = (double)objPos.y - ownerPos.y;
    const double dz = (double)objPos.z - ownerPos.z;
    const double distSq = (dx * dx + dz * dz) + dy * dy;
    return (double)range * range >= distSq;
}

// Retail: 0x0629f880
float CEScanner::GetRadarRange() const
{
    const double interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);
}

// Retail: 0x0629f8a0
float CEScanner::GetCargoScanRange() const
{
    const double interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->CargoScanRange);
}

// Retail: 0x0629f8c0
CEScanner::ScanResult CEScanner::ScanCargo(const CEqObj* target)
{
    ScannedCargo.Clear();
    if (target == nullptr)
        return SCAN_NO_TARGET;

    // The stronger interference counts.
    const float targetInterference = target->GetScannerInterference();
    double interference = (double)(m_Owner->GetScannerInterference());
    if (targetInterference > interference)
        interference = targetInterference;

    const Archetype::CScannerArchetype* const scanner = ScannerArch();
    const double range = (SCANNER_ONE - interference) * scanner->CargoScanRange;
    const Vector& targetPos = target->GetPosition();
    const Vector& ownerPos = m_Owner->GetPosition();
    const double dx = (double)targetPos.x - ownerPos.x;
    const double dy = (double)targetPos.y - ownerPos.y;
    const double dz = (double)targetPos.z - ownerPos.z;
    const double distSq = (dy * dy + dz * dz) + dx * dx;
    if (range * range < distSq)
        return SCAN_TOO_FAR;

    const float threshold = scanner->PowerThreshold;
    if (threshold > m_Owner->GetPower())
        return SCAN_NOT_ENOUGH_POWER;
    m_Owner->SetPower((float)((double)(m_Owner->GetPower()) - threshold));

    EquipTraverser walk((int)ALL_EQUIP_TYPES);
    while (const CEquip* equip = target->GetEquipManager().Traverse(walk))
    {
        EquipDesc desc;
        if (equip->GetEquipDesc(desc))
            ScannedCargo.Add(desc);
    }

    return SCAN_COMPLETE;
}

const Archetype::CScannerArchetype* CEScanner::ScannerArch() const
{
    return static_cast<const Archetype::CScannerArchetype*>(m_Arch);
}

// Retail: 0x0629fba0
CEScanner* __cdecl CEScanner::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner*>(equip);
}

// Retail: 0x0629fba0
const CEScanner* __cdecl CEScanner::Cast(const CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<const CEScanner*>(equip);
}
